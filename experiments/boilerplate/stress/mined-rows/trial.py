"""B42: staged/active comparisons with archived and fresh English interpretations."""
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import time

HERE=Path(__file__).resolve().parent
B41=HERE.parent/'end-user-100'
sys.path.insert(0,str(B41))
import run as historical
from fixtures import load_tasks

RAW=historical.ROOT/'experiments/end-user-100-20261123'
OLD=historical.CATALOG
NEW=historical.ROOT/'experiments/brick-miner/mined-rows-3ej65t4_/run-1/bundle'
OPS={'group_rows','aggregate_groups','select_group_row'}
TASKS={t['id']:t for t in [*load_tasks(),*json.loads((HERE/'transfer.json').read_text())]}

def get(p, fallback=None):
    return json.loads(p.read_text()) if p.is_file() and p.stat().st_size else fallback

def write(p, obj):
    tmp=p.with_suffix('.tmp'); tmp.write_text(json.dumps(obj,indent=2,ensure_ascii=False)+'\n'); tmp.replace(p)

def execute(req, arm, work, supplied=None):
    dest=work/arm/req
    if (dest/'receipt.json').is_file(): return
    dest.mkdir(parents=True,exist_ok=False)
    out=dest/'run'
    task=TASKS[req]
    staged=arm.endswith('staged')
    bundle=NEW if staged else OLD
    live=arm.startswith('fresh')
    edit_pair=arm=='matched-edit-active'
    archive=RAW/req/'run/calls/interpret/response.json'
    if supplied is not None: archive=supplied
    if arm in ('matched-active','matched-edit-active'):
        archive=work/'fresh-staged'/req/'run/calls/interpret/response.json'
    receipt=dict(request=req,arm=arm)
    if not live and not archive.is_file():
        write(dest/'receipt.json',{**receipt,'status':'no_saved_interpretation'}); return
    env=historical.environment()
    env['BRICK_COMPONENT_CATALOG']=str(bundle)
    env['HARD_CASE']=req
    env['PKG_CONFIG_PATH']=str(NEW/'runtime/duckdb/lib/pkgconfig') + (os.pathsep+env['PKG_CONFIG_PATH'] if env.get('PKG_CONFIG_PATH') else '')
    env['B42_RUNTIME']=str(NEW/'runtime/duckdb/lib')
    env['PATH']=str(HERE/'transport')+os.pathsep+env['PATH']
    if live or edit_pair:
        env.update(HARD_QUOTA_CACHE=str(work/'cooldowns'),HARD_OPENCODE_BIN=shutil.which('opencode'))
        env['PATH']=str(B41/'transport')+os.pathsep+env['PATH']
        if edit_pair:
            env.update(OFFLINE_SPEC=str(archive),B42_REPLAY_TRANSPORT=str(HERE.parent/'offline-pipeline/opencode'),
                       B42_LIVE_TRANSPORT=str(B41/'transport/opencode'))
            env['PATH']=str(HERE/'routed')+os.pathsep+env['PATH']
    else:
        env.update(OFFLINE_SPEC=str(archive),BRICK_EDITOR='off',XDG_STATE_HOME=str(dest/'isolated-state'))
        env['PATH']=str(HERE.parent/'offline-pipeline')+os.pathsep+env['PATH']
    reqfile=dest/'request.txt'; reqfile.write_text(task['prompt']+'\n')
    suite=B41/'check.py' if req.startswith('H') else HERE/'transfer_check.py'
    run_command=[historical.RUNNER,reqfile,out,suite]
    if not live and not edit_pair:
        run_command=['/usr/bin/bwrap','--die-with-parent','--unshare-net','--bind','/','/','--dev','/dev','--proc','/proc','--',*run_command]
    start=time.monotonic()
    timed=False
    with (dest/'runner.log').open('w') as log:
        p=subprocess.Popen(run_command,env=env,stdin=subprocess.DEVNULL,stdout=log,stderr=log,start_new_session=True)
        try: rc=p.wait(timeout=420 if live or edit_pair else 120)
        except subprocess.TimeoutExpired:
            timed=True; os.killpg(p.pid,signal.SIGTERM)
            try: p.wait(timeout=5)
            except subprocess.TimeoutExpired: os.killpg(p.pid,signal.SIGKILL); p.wait()
            rc=p.returncode
    result=get(out/'result.json',{})
    resp=get(out/'calls/interpret/response.json',{})
    if not live and resp!=get(archive): raise ValueError('saved interpretation changed '+str(dest))
    steps=[json.loads(x) for x in (out/'steps.jsonl').read_text().splitlines()] if (out/'steps.jsonl').is_file() else []
    def scores(report): return {k:v['pass_'] for k,v in report.get('checks',{}).items()}
    checks={f.name.split('-checks')[0]:scores(get(f,{})) for f in out.glob('*-checks.json')}
    held={}
    prog=out/'project/converter'
    if prog.is_file() and os.access(prog,os.X_OK):
        h=dest/'held'; h.mkdir()
        check=subprocess.run([suite,prog,h,'held'],env=env,capture_output=True,text=True,timeout=45,check=True)
        obj=json.loads(check.stdout); write(dest/'held.json',obj); held=scores(obj)
    checks_final=historical.final_development_checks(checks,result)
    if held and not checks_final:
        checks_final=next((v for k,v in checks.items() if k.startswith('arch-') and all(v.values())),{})
    five=bool(held and checks_final and all(held.values()) and all(checks_final.values()))
    em=get(out/'components/emission.json',{})
    calls=historical.observed_calls(out) if live or edit_pair else []
    def opnames(v):
        if isinstance(v,dict):
            if v.get('outcome') in OPS: yield v['outcome']
            for x in v.values(): yield from opnames(x)
        if isinstance(v,list):
            for x in v: yield from opnames(x)
    vocab=get(out/'vocabulary.json',{}).get('outcomes',{})
    used=sorted({x for pr in em.get('providers',[]) for x in pr.get('bricks',[]) if isinstance(x,str) and x.startswith('miner_')})
    editor=(out/'calls/edit/prompt.txt').is_file()
    status=result.get('completed_at') or (steps[-1]['stage'] if steps else 'runner_error')
    saved=dict(receipt,status='time_budget' if timed else status,rc=rc,seconds=round(time.monotonic()-start,2),
        accepted=bool(result.get('passed')),five=five,verified=bool(result.get('passed') and five),
        initial=checks.get('initial',{}),held=held,editor=editor,interpreted=bool(resp),
        advertised=sorted(OPS.intersection(vocab)),requested=sorted(set(opnames(resp))),emitted=used,
        gaps=em.get('gaps'),uncovered=[p.get('uncovered') for p in em.get('providers',[]) if p.get('uncovered')],
        edit_reply=get(out/'calls/edit/response.json',{}).get('functions',[]) if isinstance(get(out/'calls/edit/response.json',{}),dict) else [],
        interpreter=(out/'calls/interpret/response.json').resolve().parent.name if resp else None)
    if 'projection' in checks:
        saved['projection']=checks['projection']
    # Keep individual traces on disk; summarize model identity and repair volume in the receipt.
    for stage in ('interpret','edit'):
        f=out/'calls'/stage/'response.json'
        saved[stage+'_model']=(f.resolve().parent/'model.txt').read_text().strip() if (live or (edit_pair and stage=='edit')) and f.is_file() else None
    saved['whole_function']=any(isinstance(x,dict) and str(x.get('name','')).startswith('missing_') for x in saved.pop('edit_reply') or [])
    if live or edit_pair:
        saved['edit_attempts']=sum(c['stage']=='edit' and not (out/'calls/edit/attempts'/str(c['attempt'])/'cooldown.json').is_file() for c in calls)
    write(dest/'receipt.json',saved)
    print(arm,req,status,'verified',saved['verified'],'bricks',used,flush=True)

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('out',type=Path);ap.add_argument('mode',choices=('archived','fresh','matched','edits'))
    ap.add_argument('--jobs',type=int,default=3)
    args=ap.parse_args();work=args.out.resolve()
    if not work.is_relative_to(historical.ROOT/'experiments') or not work.is_dir(): raise ValueError(work)
    tasks=sorted([k for k in TASKS if k.startswith('H')],key=lambda k:((int(k[1:])-1)%10,int(k[1:])))
    if args.mode=='archived':
        jobs=[(k,a) for k in tasks for a in ('archived-active','archived-staged')]
    elif args.mode=='edits':
        # Predeclared conditional comparison: all partial candidates on which the
        # staged composer emitted a mined brick and requested repair.
        processed=set()
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            futures=[]
            while len(processed)<len(TASKS):
                for k in TASKS:
                    raw=work/'fresh-staged'/k/'receipt.json'
                    if k in processed or not raw.is_file(): continue
                    processed.add(k)
                    r=get(raw)
                    if r.get('emitted') and r['editor']:
                        futures.append(pool.submit(execute,k,'matched-edit-active',work))
                if len(processed)<len(TASKS): time.sleep(2)
            for f in as_completed(futures): f.result()
        return
    elif args.mode=='matched':
        processed=set()
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            futures=[]
            while len(processed)<len(TASKS):
                for k in TASKS:
                    if k not in processed and (work/'fresh-staged'/k/'receipt.json').exists():
                        processed.add(k)
                        futures.append(pool.submit(execute,k,'matched-active',work))
                if len(processed)<len(TASKS): time.sleep(2)
            for f in as_completed(futures): f.result()
        return
    else:
        (work/'cooldowns').mkdir(exist_ok=True)
        for f in (RAW/'cooldowns').iterdir():
            p=work/'cooldowns'/f.name
            if not p.exists(): shutil.copyfile(f,p)
        jobs=[(k,a) for k in ('T01','T02','T03') for a in ('fresh-staged','fresh-active')]
        jobs += [(k,'fresh-staged') for k in tasks]
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures=[pool.submit(execute,k,a,work) for k,a in jobs]
        for f in as_completed(futures): f.result()
if __name__=='__main__': main()
