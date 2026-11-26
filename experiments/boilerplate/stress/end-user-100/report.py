"""Regenerate the 100-row shareable ledger from durable per-task receipts."""
import argparse
import collections
import csv
import json
import statistics
from pathlib import Path
from fixtures import HERE
from run import final_development_checks

def fraction(bits):
    return f"{sum(bits.values())}/{len(bits)}" if bits else '—'

def diagnosis(case, r):
    result=r['result']
    if result=='withheld':
        return 'unverified_requirements'
    if result=='wrong_delivery':
        return 'withheld_fixture_failed'
    stage=r['pipeline_stage']
    if stage=='after_edit':
        if 'edit' in r['checks']: return 'edited_program_failed_development_checks'
        if (case/'run/edit-build.log').exists(): return 'edited_source_failed_to_build'
    if result=='no_usable_hosted_response':
        if 'Unexpected OpenCode tool action' in (case/'runner.log').read_text(errors='replace'):
            return 'hosted_tool_action_rejected'
        if any(any(t in str(e).lower() for t in ('quota','free-limit')) for c in r['calls'] for e in c['errors']):
            return 'no_usable_response_after_quota'
        return 'no_usable_hosted_response'
    return stage

def text_results(raw):
    gold=json.loads((HERE/'gold.json').read_text())
    rows=[]; detail=[]
    for task in gold:
        case=raw/task['id']; receipt=case/'receipt.json'
        if not receipt.exists():
            rows.append(dict(id=task['id'],family=task['family'],result='in_progress' if (case/'run').is_dir() else 'queued'))
            continue
        r=json.loads(receipt.read_text())
        result_path=case/'run/result.json'
        r['pipeline_verdict']=json.loads(result_path.read_text()) if result_path.exists() else None
        helpers=case/'run/components/helpers.json'; pick=case/'run/selection.json'
        r['component_picks']=([h['id'] for h in json.loads(helpers.read_text())] if helpers.exists() else None)
        r['adapter_picks']=(json.loads(pick.read_text()).get('selected',[]) if pick.exists() else None)
        selected={}
        for stage in ('interpret','edit'):
            link=case/'run/calls'/stage/'response.json'
            if link.is_symlink() and link.is_file():
                selected[stage]=(link.resolve().parent/'model.txt').read_text().strip()
        r['selected_models']=selected
        r['interpretation_received']='interpret' in selected
        for c in r['calls']:
            attempt=case/'run/calls'/c['stage']/'attempts'/str(c['attempt'])
            c['cooldown_skip']=(attempt/'cooldown.json').exists()
            c['network_attempt']=not c['cooldown_skip']
            if c['model'].startswith('ovhcloud/'):
                f=attempt/'reply.json'
                try: usage=json.loads(f.read_text()).get('usage') if f.exists() else None
                except ValueError: usage=None
                if usage: c['provider_usage']=usage
            elif c['model'].startswith('aihorde/'):
                f=attempt/'status.json'
                try: g=(json.loads(f.read_text()).get('generations') or [{}])[0] if f.exists() else {}
                except ValueError: g={}
                usage={k:g[k] for k in ('prompt_tokens','completion_tokens','reasoning_tokens') if isinstance(g.get(k),int)}
                if usage: c['provider_usage']=usage
            u=c.get('provider_usage',{})
            if not c['tokens'] and isinstance(u.get('prompt_tokens'),int) and isinstance(u.get('completion_tokens'),int):
                c['tokens']=[dict(input=u['prompt_tokens'],output=u['completion_tokens'],
                                  reasoning=u.get('reasoning_tokens',u.get('completion_tokens_details',{}).get('reasoning_tokens')),
                                  cache={})]
        edit_file=case/'run/calls/edit/response.json'
        r['edit_operations']=None
        if edit_file.is_file() and edit_file.stat().st_size:
            payload=json.loads(edit_file.read_text())
            if isinstance(payload,dict):
                functions=payload.get('functions',[])
                edits=payload.get('edits',[])
                if isinstance(functions,list) and isinstance(edits,list):
                    r['edit_operations']={'functions':[f.get('name') for f in functions if isinstance(f,dict)],
                                          'files':[e.get('file') for e in edits if isinstance(e,dict)]}
        r['diagnosis']=diagnosis(case,r)
        detail.append(r)
        edits=r['checks'].get('edit',{})
        totals=collections.Counter()
        known=0; observed_fields=set()
        for c in r['calls']:
            if c['tokens']: known+=1
            for x in c['tokens']:
                for k in ('input','output','reasoning'):
                    if isinstance(x.get(k),int): totals[k]+=x[k]; observed_fields.add(k)
                for k in ('read','write'):
                    if isinstance(x.get('cache',{}).get(k),int): totals['cache_'+k]+=x['cache'][k]; observed_fields.add('cache_'+k)
        rows.append(dict(id=r['id'],family=r['family'],result=r['result'],pipeline_stage=r['pipeline_stage'],diagnosis=r['diagnosis'],interpreter=selected.get('interpret',''),editor_model=selected.get('edit',''),
                         initial=fraction(r['initial']),component_picks=(len(r['component_picks']) if r['component_picks'] is not None else ''),edit_requested='yes' if r['editor'] else 'no',
                         edited=fraction(edits),held=fraction(r['held']),seconds=r['seconds'],
                         hosted_attempts=sum(c['network_attempt'] for c in r['calls']),cooldown_skips=sum(c['cooldown_skip'] for c in r['calls']),attempts_with_token_data=known,
                         **{k:totals[k] if k in observed_fields else '' for k in ('input','output','reasoning','cache_read','cache_write')}))
    keys=('id','family','result','pipeline_stage','diagnosis','interpreter','editor_model','initial','component_picks','edit_requested','edited','held','seconds','hosted_attempts','cooldown_skips','attempts_with_token_data','input','output','reasoning','cache_read','cache_write')
    with (HERE/'results.tsv').open('w') as f:
        w=csv.DictWriter(f,fieldnames=keys,delimiter='\t',lineterminator='\n');w.writeheader(); w.writerows(rows)
    (HERE/'receipts.json').write_text(json.dumps(detail,indent=2)+'\n')
    counts=collections.Counter(r['result'] for r in rows)
    done=len(detail)
    deliveries=[r for r in detail if r['result'].startswith('passed_') or r['result'] in ('wrong_delivery','unverified_delivery')]
    held_correct=sum(r['result'].startswith('passed_') for r in detail)
    held_wrong=sum(r['result']=='wrong_delivery' for r in detail)
    invoked=sum(r['editor'] for r in detail)
    clean=sum(r['result']=='passed_first_build' for r in detail)
    first_checks=sum(bool(r['initial']) and all(r['initial'].values()) for r in detail)
    behavioral=[]
    for r in detail:
        # Only associate a final-stage development verdict with the same final binary.
        # A failed edit build deletes the binary and yields no held checks.
        if r['held'] and all(r['held'].values()):
            checks=final_development_checks(r['checks'],r['pipeline_verdict'] or {})
            if checks and all(checks.values()): behavioral.append(r)
    msg=['# Hard end-user benchmark results','',f'{done}/100 production attempts finished. {held_correct} verified deliveries, of which {clean} passed on the first build. {invoked} attempts requested a hosted edit.','',
         f'Of {len(deliveries)} accepted programs, {held_wrong} failed a withheld check. First builds passing all three development fixtures: {first_checks}. Final candidates passing all five fixtures: {len(behavioral)}, including candidates the pipeline withheld.','',
         '| Outcome | Requests |','|---|---:|']
    msg+=['| '+k+' | '+str(v)+' |' for k,v in sorted(counts.items())]
    msg+=['','| Workflow | Finished | Verified first build | Verified after edit | Other verified | Withheld by pipeline | Wrong deliveries |','|---|---:|---:|---:|---:|---:|---:|']
    for fam in dict.fromkeys(t['family'] for t in gold):
        f=[r for r in detail if r['family']==fam]; c=collections.Counter(r['result'] for r in f)
        msg+=[f"| {fam} | {len(f)} | {c['passed_first_build']} | {c['passed_after_edit']} | {c['passed_package']+c['passed_compiler_fix']+c['passed_projection_repair']} | {c['withheld']} | {c['wrong_delivery']} |"]
    withheld=[r for r in behavioral if r['result']=='withheld']
    initial_passes=sum(bool(r['initial']) and all(r['initial'].values()) for r in withheld)
    msg+=['',f"Of the candidates that passed all five fixtures, {len(withheld)} were withheld because the runner still recorded unverified requirements. {initial_passes} of those had already passed on the first build. The hosted interpretation stage returned a JSON object on {sum(r['interpretation_received'] for r in detail)}/{done} finished attempts."]
    if detail:
        msg+=['',f"Median end-to-end time for a finished attempt was {statistics.median(r['seconds'] for r in detail):.1f} seconds. Token fields and the fraction of attempts reporting usage are recorded in the ledger."]
    verified_edits=[r for r in detail if r['result']=='passed_after_edit']
    if verified_edits:
        all_output=sum(any(isinstance(f,str) and f.startswith('missing_') for f in (r['edit_operations'] or {}).get('functions',[])) for r in verified_edits)
        typed=sum(any(isinstance(f,str) and f.startswith('gap_') for f in (r['edit_operations'] or {}).get('functions',[])) for r in verified_edits)
        files=sum(bool((r['edit_operations'] or {}).get('files')) for r in verified_edits)
        msg+=['',f"Among the {len(verified_edits)} verified deliveries after a hosted edit, {all_output} edits supplied at least one whole-output function, {typed} supplied at least one typed intermediate function, and {files} edited source ranges. A response can do more than one."]
    models=collections.defaultdict(collections.Counter)
    for r in detail:
        for c in r['calls']:
            m=models[c['model']]
            m['skips' if c['cooldown_skip'] else 'attempts']+=1
            if c['response']: m[c['stage']]+=1
    msg+=['','| Hosted model | Submitted attempts | Cooldown skips | Usable interpretations | Usable edits |','|---|---:|---:|---:|---:|']
    for name,m in sorted(models.items(), key=lambda item:-sum(item[1][s] for s in ('interpret','edit','attempts'))):
        msg+=[f"| {name} | {m['attempts']} | {m['skips']} | {m['interpret']} | {m['edit']} |"]
    stages=collections.Counter(r['diagnosis'] for r in detail)
    msg+=['','| Observed outcome at exit | Count |','|---|---:|']+[f'| {s} | {n} |' for s,n in stages.most_common()]
    wrong=[r for r in detail if r['result']=='wrong_delivery']
    if wrong:
        msg+=['','### Accepted programs that failed on withheld input','']
        for r in wrong:
            report=json.loads((raw/r['id']/'held-checks.json').read_text())
            label,v=next((k,v) for k,v in report['checks'].items() if not v['pass_'])
            prompt=next(t['prompt'].splitlines()[0] for t in gold if t['id']==r['id'])
            msg+=['- **'+r['id']+'** '+prompt+' On the '+label+' fixture, expected '+chr(96)+json.dumps(v.get('expected'),ensure_ascii=False)[:260]+chr(96)+' and observed '+chr(96)+json.dumps(v.get('observed'),ensure_ascii=False)[:260]+chr(96)+'.']
    replay_path=HERE/'replay.json'
    if done==100 and replay_path.is_file():
        replay=json.loads(replay_path.read_text())
        if replay.get('finished')==100:
            msg+=['',f"A fresh replay of all {replay['replayed_binaries']} retained executables reproduced the fixture verdicts. {replay['passed_all_five']} passed all five. [Executable hashes and replay results](replay.json)"]
    msg+=['','[Exact requests](REQUESTS.md) · [Per-request results](results.tsv) · [Stage checks and attempts](receipts.json) · [Protocol](README.md)','',
          'Task and fixture author: Codex. This is a stress suite of C++ data-processing programs. These rates describe this suite. A withheld pass tests a different fixture without showing it to the editor. An em dash means that executable was never tested at that stage.','']
    (HERE/'RESULTS.md').write_text('\n'.join(msg))
    print(msg[2])
if __name__=='__main__':
    ap=argparse.ArgumentParser(); ap.add_argument('raw',type=Path)
    text_results(ap.parse_args().raw)
