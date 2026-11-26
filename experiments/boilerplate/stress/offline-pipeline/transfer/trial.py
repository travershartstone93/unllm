"""Run one frozen arm using the B38 compiler, picker, repair, and acceptance harness."""
import sys
from pathlib import Path
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0,str(Path(__file__).resolve().parent.parent))
import run as pilot

work=pilot.WORK
root=work.parent
old=pilot.ROOT/'experiments/boilerplate-B38-CEpRMO'
arm=work.name
cases=pilot.get(root/'cohort.json')

def historic(c,d,spec):
    task=c['history']
    suite=(pilot.PILOT.parents[1]/'build/native/brick-learning-check' if task in ('create','transfer') else
           pilot.ROOT/'experiments/boilerplate-B30/tools/held-check' if task in ('lines','groups') else
           pilot.PILOT/'stress/cross-domain/check.py')
    pilot.put(d/'spec.json',spec)
    env=dict(pilot.env_for(work/'corpus'),OFFLINE_SPEC=str(d/'spec.json'),DOMAIN_CASE=task,LEARNING_CASE=task)
    rc=pilot.logged([pilot.PILOT/'integrated/run.sh',d/'request.txt',d/'initial',suite],d/'runner.log',env=env,timeout=240)
    base=d/'initial'
    assert (base/'calls/interpret/transport.log').read_text().splitlines()==['offline-spec-replay']
    assert not (base/'calls/edit').exists()
    checks=base/'initial-checks.json'
    if not (base/'result.json').exists():
        if not checks.exists(): raise RuntimeError(f'runner infrastructure {d}: {rc.returncode}')
        return dict(delivered=False,stage='evaluator_error')
    result=pilot.get(base/'result.json')
    return dict(delivered=result['passed'],stage=result['completed_at'])

def equivalent(c,mime,roles):
    if mime!=c['input']: return False
    if c.get('history')=='finance':
        import copy
        roles=copy.deepcopy(roles)
        for r in roles:
            for name,params in r['operations']:
                if name=='unmatched_opposites' and params.get('first_side')=='bank': params['first_side']='book'
    return roles in [c['roles'],*c.get('equivalents',[])]

def decide(c):
    d=work/c['id'];d.mkdir()
    (d/'request.txt').write_text(c['request']+'\n')
    target=c.get('status','ok')
    status=target;question='';rank=None
    mime,roles=c['input'],c['roles']
    trace=None
    if arm!='reference':
        trace=pilot.interpret(c['request'],d)
        status,question=trace['status'],trace['question']
        rank=next((i for i,plan in enumerate(trace['ranked'],1) if equivalent(c,trace['input'],plan['roles'])),None)
        roles=trace['ranked'][0]['roles'] if status=='ok' else []
        mime=trace['input']
    row=dict(id=c['id'],group=c['group'],status=status,question=question,rank=rank,selected=roles,input=mime,
             role_match=equivalent(c,mime,roles) if status=='ok' and target=='ok' else None)
    if trace:
        row['retrieved']=all(name in trace['shortlist'] for r in c['roles'] for name,_ in r['operations'])
    if status!='ok':
        row.update(delivered=False,stage=status)
    elif 'history' in c:
        spec=(pilot.get(old/'history'/c['history']/'saved-spec.json') if arm=='reference' else pilot.spec_for(c['request'],mime,roles))
        row.update(historic(c,d,spec))
        if arm=='reference': row['role_match']=True
    else:
        kind,data,outputs=(c['samples'][0] if c['samples'] else ['text',['a'],[['a']]])
        fmts=[r['format'] for r in c['roles']] or ['text/plain']
        pilot.put(d/'dev.json',{'fixture':[kind,data],'formats':fmts,'expected':outputs})
        initial,repaired=pilot.assemble(d/'program',c['request'],roles,mime,d/'dev.json')
        row.update(repaired)
        row['first_build']=initial['delivered']
    pilot.put(d/'decision.json',row)
    return row

def score(c):
    d=work/c['id']; row=pilot.get(d/'decision.json'); target=c.get('status','ok')
    if row['delivered']:
        checks=[]
        if c['samples']:
            exe=d/'program'/row['kind']/'project/converter'
            for i,(kind,items,outputs) in enumerate(c['samples'][1:]):
                checks.append(pilot.check(exe,d/f'held-{i}',(kind,items),[r['format'] for r in c['roles']],outputs))
            pilot.put(d/'held.json',checks)
        row['behavior_ok']=target=='ok' and all(test['pass_'] for test in checks)
        row['verdict']=('wrong' if not row['behavior_ok'] else 'correct' if row['role_match'] else 'review')
        if row['verdict']=='review' and c.get('history') and arm!='reference':
            expected=old/'history'/c['history']/'saved/project/converter'
            actual=d/'initial/project/converter'
            if actual.exists() and expected.exists() and pilot.sha(actual)==pilot.sha(expected):
                row['verdict']='correct'
                row['artifact_identity']=True
    elif row['stage']=='clarify':
        row['verdict']='clarification'
        if target=='clarify':
            row['relevant_question']=any(word in row['question'].lower() for word in c.get('missing',['count','many','number']))
    else: row['verdict']='unresolved'
    return row

with ThreadPoolExecutor(max_workers=3) as pool:
    list(pool.map(decide,cases))
pilot.put(work/'sealed-decisions.json',{c['id']:pilot.sha(work/c['id']/'decision.json') for c in cases})
rows=[score(c) for c in cases]
pilot.put(work/'results.json',rows)
print(arm,dict(Counter(r['verdict'] for r in rows)),flush=True)
if arm=='reference':
    failed=[r['id'] for c,r in zip(cases,rows) if c.get('status','ok')=='ok' and r['verdict']!='correct']
    if failed: raise SystemExit('Reference failures: '+str(failed))
