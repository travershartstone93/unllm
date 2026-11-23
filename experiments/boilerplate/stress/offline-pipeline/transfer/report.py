"""Summarize sealed B40 decisions and preserve evidence for field and order diagnostics."""
import json
from pathlib import Path
import sys
from collections import Counter

root=Path(sys.argv[1])
def read(path): return json.loads(path.read_text())
def store(path,obj): path.write_text(json.dumps(obj,indent=2,ensure_ascii=False)+'\n')
cases=read(root/'cohort.json')
arms=['reference','baseline','grouping','ports','candidate']
data={a:{r['id']:r for r in read(root/a/'results.json')} for a in arms}
per_case=[]
def loss(r,c):
    if c.get('status','ok')!='ok': return 'clarification or unsupported control'
    if not c['roles']: return 'header outside candidate representation'
    if not r['retrieved']: return 'retrieval'
    if r['rank'] is None: return 'no equivalent plan in retained beam'
    if r['rank']>1: return 'ranking'
    if r['status']!='ok': return r['status']
    return 'delivered' if r['verdict']=='correct' else r['stage']

for c in cases:
    key=c['id']
    row=dict(id=key,group=c['group'],arms={})
    for a in arms:
        r=data[a][key]
        rec=dict(verdict=r['verdict'],stage=r['stage'])
        for field in ['rank','role_match','behavior_ok','relevant_question','artifact_identity']:
            if field in r: rec[field]=r[field]
        if a!='reference': rec['first_loss']=loss(r,c)
        row['arms'][a]=rec
    per_case.append(row)

def samples(group,arm):
    rows=[data[arm][c['id']] for c in cases if c['group']==group or group=='all']
    delivered=sum(r['delivered'] for r in rows)
    return dict(requests=len(rows),delivered=delivered,**dict(Counter(r['verdict'] for r in rows)))

groups=sorted(set(c['group'] for c in cases))
counts={g:{a:samples(g,a) for a in arms} for g in ['all',*groups]}
def ids(arm,verdict): return {key for key,r in data[arm].items() if r['verdict']==verdict}
gains=ids('candidate','correct')-ids('baseline','correct')
regressions=ids('baseline','correct')-ids('candidate','correct')
new_wrong=ids('candidate','wrong')-ids('baseline','wrong')
families=sorted(gains & {c['id'] for c in cases if c['group']=='reserved-composition'})
review=sorted(ids('candidate','review')|ids('baseline','review'))
gate=dict(composition_gains=families,correct_gains=sorted(gains),lost_correct=sorted(regressions),
          newly_wrong=sorted(new_wrong),pending_review=review,
          advance=len(families)>=2 and not regressions and not new_wrong and not review)
diagnostics={}
for case in cases:
    key=case['id']
    if key not in ['history-inventory','history-sensors','history-finance','history-create'] and case['group']!='known-order':continue
    target=case['roles'][0]
    records={}
    for a in ['baseline','grouping','ports','candidate']:
        r=data[a][key]
        trace=read(root/a/key/'candidates.json')
        winner=trace.get('selected_evidence',[[]])
        evidence=[o for role in winner for o in role]
        if a=='baseline':
            # Baseline exposes each clause's top option even when it asks a question.
            evidence=[dict(operation=x['options'][0]['operation'],phrase=x['clause'],values=x['options'][0]['parameters'])
                      for x in trace['clauses'] if x['options']]
        top=r['selected'][0] if r['selected'] else None
        records[a]=dict(decision=r['status'],clauses=[x['clause'] for x in trace['clauses']],
                        top_operation_hypothesis=evidence,submitted=top,
                        candidate_output_span=trace.get('ports',{}).get('output'),
                        correct_plan_rank=r['rank'],stage=r['stage'])
    diagnostics[key]=dict(expected=target,arms=records)
store(root/'summary.json',dict(counts=counts,gate=gate,cases=per_case))
store(root/'diagnostics.json',diagnostics)
print(json.dumps(gate))
