"""Build shareable summaries from individual run receipts without touching the runs."""
import csv
import json
import statistics
import sys
from collections import Counter
from pathlib import Path
from trial import B41, HERE, OPS, RAW, get, write

def classify(r):
    if r.get('verified'): return 'verified_edit' if r.get('editor') else 'verified_no_edit'
    if r.get('accepted'): return 'wrong_delivery'
    if r.get('five'): return 'passed_withheld'
    return r['status']

def usage(run):
    stage=run/'calls/edit'
    packets=[];unknown=0
    for mf in stage.glob('attempts/*/model.txt'):
        a=mf.parent
        if (a/'cooldown.json').exists(): continue
        model=mf.read_text().strip(); known=[]
        ev=a/'events.jsonl'
        if ev.is_file():
            for line in ev.read_text(errors='replace').splitlines():
                try:e=json.loads(line)
                except ValueError: continue
                if e.get('type')=='step_finish':
                    t=e.get('part',{}).get('tokens',{})
                    if isinstance(t.get('output'),int): known.append(t)
        if not known and model.startswith('aihorde/'):
            try: g=(get(a/'status.json',{}).get('generations') or [{}])[0]
            except ValueError:g={}
            if isinstance(g.get('completion_tokens'),int):
                known=[{'output':g['completion_tokens'],'input':g.get('prompt_tokens',0),'reasoning':g.get('reasoning_tokens',0)}]
        if not known and model.startswith('ovhcloud/'):
            try:g=get(a/'reply.json',{}).get('usage',{})
            except ValueError:g={}
            if isinstance(g.get('completion_tokens'),int):
                known=[{'output':g['completion_tokens'],'input':g.get('prompt_tokens',0),'reasoning':g.get('completion_tokens_details',{}).get('reasoning_tokens',0)}]
        packets+=known
        if not known:unknown+=1
    return {**{k:sum(t.get(k,0) or 0 for t in packets) if packets else None for k in ('output','input','reasoning')},'unreported_attempts':unknown}

def patch_lines(run):
    response=get(run/'calls/edit/response.json',{})
    if not isinstance(response,dict) or not response: return None
    parts=[]
    for entries,keys in [(response.get('functions'),('body','support')),(response.get('edits'),('lines',))]:
        for f in entries or []:
            if isinstance(f,dict):
                for k in keys:
                    if isinstance(f.get(k),list):parts.extend(f[k])
    return sum(len(line.splitlines()) for line in parts if isinstance(line,str))

def main(path):
    arms=['archived-active','archived-staged','fresh-staged','matched-active','fresh-active','matched-edit-active','reference-active','reference-staged']
    data={}; table=[]
    ab={ (r['arm'],r['request']):r['used'] for r in get(path/'execution-controls/summary.json',[]) }
    prefix=lambda r:r['request'].startswith('H')
    for arm in arms:
        data[arm]={}
        for f in sorted((path/arm).glob('*/receipt.json')):
            r=get(f); key=r['request']; run=f.parent/'run'; r['verdict']=classify(r)
            r['patch_lines']=patch_lines(run) if r.get('editor') else None
            r['usage']=usage(run) if r.get('editor') else {}
            r['native_executed']=ab.get((arm,key))
            r['missing_header']=any('fatal error: miner_group_rows.hpp: No such file' in b.read_text(errors='replace') for b in (run/'initial-build.log',run/'edit-build.log') if b.exists())
            data[arm][key]=r
            table.append(dict(arm=arm,request=key,verdict=r['verdict'],stage=r['status'],editor=r.get('editor'),whole_function=r.get('whole_function'),
                advertised=','.join(r.get('advertised',[])),requested=','.join(r.get('requested',[])),emitted=','.join(r.get('emitted',[])),
                native_executed=r['native_executed'],missing_header=r['missing_header'],patch_lines=r['patch_lines'],
                editor_input_tokens=r['usage'].get('input'),editor_output_tokens=r['usage'].get('output'),
                editor_reasoning_tokens=r['usage'].get('reasoning'),attempts_without_usage=r['usage'].get('unreported_attempts'),
                interpreter=r.get('interpret_model'),editor_model=r.get('edit_model')))
    gold={r['id']:r for r in get(B41/'receipts.json')}
    metrics={}
    for arm,records in data.items():
        rows=[r for r in records.values() if prefix(r)]; metrics[arm]=dict(total=len(rows),verdicts=dict(Counter(r['verdict'] for r in rows)))
    def h(arm): return {k:r for k,r in data[arm].items() if prefix(r)}
    fresh=h('fresh-staged')
    old=h('matched-active')
    stage=h('archived-staged'); active=h('archived-active')
    common=sorted(set(stage)&set(active))
    stable=[k for k in common if stage[k]['status']!='no_saved_interpretation']
    paired=[k for k in sorted(set(fresh)&set(old)) if old[k]['status']!='no_saved_interpretation']
    av=set(OPS)
    mapfile=path/'request-map.tsv'
    mapped={}
    if mapfile.exists():
        with mapfile.open() as f:
            for x in csv.DictReader(f,delimiter='\t'):
                mapped[x['request']]={op for c,op in [('G','group_rows'),('A','aggregate_groups'),('P','select_group_row')] if c in x['bricks']}
    targets=[(k,v) for k,v in mapped.items() if v and k in fresh]
    before=lambda r:bool(r.get('verified') and not r.get('editor'))
    summaries=dict(
        old_new={k:metrics[k] for k in arms}, historical_saved=len(stable),
        archive_stage_changes=[k for k in stable if stage[k]['status']!=active[k]['status']],
        archive_check_changes=[k for k in stable if stage[k]['initial']!=active[k]['initial'] or stage[k]['held']!=active[k]['held']],
        comparable_new_interpretations=len(paired),
        old_first_correct=sum(before(old[k]) for k in paired),new_first_correct=sum(before(fresh[k]) for k in paired),
        first_build_check_improved=[k for k in paired if sum(fresh[k].get('initial',{}).values())>sum(old[k].get('initial',{}).values())],
        first_build_check_worsened=[k for k in paired if sum(fresh[k].get('initial',{}).values())<sum(old[k].get('initial',{}).values())],
        mapped_cases=len(targets), advertised_one_mapped=sum(bool(v&set(fresh[k]['advertised'])) for k,v in targets),
        advertised_all_mapped=sum(v.issubset(fresh[k]['advertised']) for k,v in targets),
        requested_any=[k for k,r in fresh.items() if r.get('requested')],emitted_any=[k for k,r in fresh.items() if r.get('emitted')],
        header_fail=[k for k,r in fresh.items() if r['missing_header']],
        execution_controls=[{k:v for k,v in r.items() if k!='checks'} for r in get(path/'execution-controls/summary.json',[])],
        gained=[k for k,r in fresh.items() if r.get('verified') and not gold[k]['result'].startswith('passed_')],
        lost=[k for k,r in fresh.items() if not r.get('verified') and gold[k]['result'].startswith('passed_')])
    write(HERE/'summary.json',summaries)
    with (HERE/'results.tsv').open('w') as f:
        w=csv.DictWriter(f,fieldnames=list(table[0]),delimiter='\t',lineterminator='\n');w.writeheader();w.writerows(table)
    counts=Counter(r['verdict'] for r in fresh.values())
    print(len(fresh),'fresh historical requests;',dict(counts),'real plans',len(summaries['emitted_any']),'archived pairs',len(common),'new paired',len(paired))
    return data,summaries

if __name__=='__main__':main(Path(sys.argv[1]).resolve())
