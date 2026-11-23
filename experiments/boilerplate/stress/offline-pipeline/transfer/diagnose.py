"""Post-score controls. Correct one decision using the reference, then rebuild and test."""
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent.parent))
import run as pilot

work=pilot.WORK
root=work.parent
cases=[c for c in pilot.get(root/'cohort.json') if c['group']=='reserved-composition']
report=[]
for c in cases:
    key=c['id']
    trace=pilot.get(root/'candidate'/key/'candidates.json')
    decision=pilot.get(root/'candidate'/key/'decision.json')
    plans=[plan['roles'] for plan in trace['ranked']]
    target=c['roles']
    recorded=dict(id=key,missing_operations=[op for r in target for op,_ in r['operations'] if op not in trace['shortlist']])
    def graph_without_formats(roles): return [(r['from'],r['operations']) for r in roles]
    correction=None
    if decision['role_match']:
        recorded['status']='selected plan already exact'
    elif decision['status']=='ok' and graph_without_formats(decision['selected'])==graph_without_formats(target):
        correction='replace only input/output formats'
    elif trace['input']==c['input'] and target in plans:
        correction='select existing exact plan at rank '+str(plans.index(target)+1)
    else: recorded['status']='neither correction eligible'
    if correction:
        d=work/key;d.mkdir()
        (d/'request.txt').write_text(c['request']+'\n')
        kind,items,out=c['samples'][0];fmts=[r['format'] for r in target]
        pilot.put(d/'dev.json',dict(fixture=[kind,items],formats=fmts,expected=out))
        _,result=pilot.assemble(d/'program',c['request'],target,c['input'],d/'dev.json')
        tests=[]
        if result['delivered']:
            exe=d/'program'/result['kind']/'project/converter'
            tests=[pilot.check(exe,d/f'held-{i}',(k,x),fmts,y) for i,(k,x,y) in enumerate(c['samples'][1:])]
        recorded.update(status=correction,delivered=result['delivered'],held=[t['pass_'] for t in tests])
    report.append(recorded)
pilot.put(work/'results.json',report)
print(report)
