#!/usr/bin/env python3
"""Run the frozen texts through the unchanged pipeline. Resume only finished receipts."""
import argparse
import concurrent.futures
import datetime
import hashlib
import json
import os
from pathlib import Path
import signal
import shutil
import subprocess
import sys
import time
from fixtures import HERE

REPO=HERE.parents[3]
ROOT=Path(os.environ.get('CORPUS_ROOT','/run/media/whisper/UNLLM_CORPUS/unllm'))
CATALOG=ROOT/'experiments/boilerplate-B32-FObAiR/release-101'
RUNNER=REPO/'experiments/boilerplate/integrated/run.sh'
BUDGET=420

def stamp():
    return datetime.datetime.now(datetime.timezone.utc).isoformat(timespec='seconds')

def read(path, default=None):
    return json.loads(path.read_text()) if path.is_file() and path.stat().st_size else default

def dump(path,data):
    tmp=path.with_suffix('.tmp')
    tmp.write_text(json.dumps(data,indent=2)+'\n'); tmp.replace(path)

def final_development_checks(checks, verdict):
    """Return the checks for the retained binary. Rejected repair attempts stay separate."""
    stage = verdict.get('candidate_stage') or verdict.get('completed_at')
    if stage == 'projection_repair':
        return checks.get('projection', {})
    return next((checks[k] for k in ('edit', 'fixit', 'initial') if k in checks), {})

def environment():
    env=os.environ.copy()
    for k in list(env):
        if k.startswith(('BRICK_','ARCH_INSTALL_','ARCH_PROGRAM_')): del env[k]
    env.update(CORPUS_ROOT=str(ROOT),PICKER=str(ROOT/'experiments/boilerplate-B27/replay-tools/brick-picker'),
        UDPIPE_MODEL=str(REPO/'.state/n16-bridge-8zw8jB/tools/ewt.udpipe'),BGE_DIR=str(Path.home()/'.local/share/unllm-models/bge-small-en-v1.5'),
        EMBEDDER=str(REPO/'build/unllm_meaning'),BRICK_COMPONENT_CATALOG=str(CATALOG),
        OMP_NUM_THREADS='1',OPENBLAS_NUM_THREADS='1',PYTHONDONTWRITEBYTECODE='1')
    return env

def observed_calls(run):
    calls=[]
    files=run.glob('calls/*/attempts/*/model.txt')
    for model_file in sorted(files,key=lambda p:(p.parents[2].name,int(p.parent.name))):
        attempt=model_file.parent
        events=attempt/'events.jsonl'
        tokens=[]
        errors=[]
        if events.is_file():
            for line in events.read_text(errors='replace').splitlines():
                try: e=json.loads(line)
                except ValueError: continue
                if e.get('type')=='error':
                    err=e.get('error',{}); errors.append(err.get('type') or err.get('name') or 'error')
                if e.get('type')=='step_finish' and isinstance(e.get('part',{}).get('tokens'),dict):
                    tokens.append(e['part']['tokens'])
        calls.append(dict(stage=attempt.parents[1].name,attempt=int(attempt.name),model=model_file.read_text().strip(),
                          response=(attempt/'response.json').is_file() and (attempt/'response.json').stat().st_size>0,
                          errors=errors,tokens=tokens))
    return calls

def execute(t,out,env,suite=HERE/'check.py'):
    case=out/t['id']; receipt=case/'receipt.json'
    if receipt.exists(): return read(receipt)
    run=case/'run'
    env=dict(env,HARD_CASE=t['id'])
    timed=False
    if case.exists():
        # A previous supervisor can exit while its isolated pipeline process finishes.
        if (case/'english.txt').read_text()!=t['prompt']+'\n': raise ValueError(case)
        start=(case/'english.txt').stat().st_mtime
        begin=datetime.datetime.fromtimestamp(start,datetime.timezone.utc).isoformat(timespec='seconds')
        pid=None
        for proc in Path('/proc').glob('[0-9]*/cmdline'):
            try: argv=proc.read_bytes().split(b'\0')
            except (FileNotFoundError,PermissionError,ProcessLookupError): continue
            if len(argv)>3 and argv[1]==os.fsencode(RUNNER) and argv[3]==os.fsencode(run): pid=int(proc.parent.name); break
        while pid and Path(f'/proc/{pid}').exists():
            if time.time()-start>BUDGET:
                timed=True; os.killpg(pid,signal.SIGTERM); break
            time.sleep(1)
        final_files=[x for x in [run/'result.json',run/'steps.jsonl'] if x.exists()]
        elapsed=round(max((x.stat().st_mtime for x in final_files),default=start)-start,1)
        rc=None
    else:
        case.mkdir()
        (case/'english.txt').write_text(t['prompt']+'\n')
        begin=stamp(); start=time.monotonic()
        with (case/'runner.log').open('w') as log:
            p=subprocess.Popen([RUNNER,case/'english.txt',run,suite],env=env,stdin=subprocess.DEVNULL,
                               stdout=log,stderr=log,start_new_session=True)
            try: rc=p.wait(timeout=BUDGET)
            except subprocess.TimeoutExpired:
                timed=True
                os.killpg(p.pid,signal.SIGTERM)
                try: p.wait(timeout=5)
                except subprocess.TimeoutExpired: os.killpg(p.pid,signal.SIGKILL); p.wait()
                rc=p.returncode
        elapsed=round(time.monotonic()-start,1)
    steps=[json.loads(s) for s in (run/'steps.jsonl').read_text().splitlines()] if (run/'steps.jsonl').is_file() else []
    result=read(run/'result.json',{})
    phases={f.name.removesuffix('-checks.json'):read(f,{}) for f in run.glob('*-checks.json')}
    def scores(report): return {k:v['pass_'] for k,v in report.get('checks',{}).items()}
    initial=scores(phases.get('initial',{}))
    stage=result.get('completed_at') or (steps[-1]['stage'] if steps else 'no_stage')
    editor=(run/'calls/edit/prompt.txt').exists()
    calls=observed_calls(run)
    candidate=run/'project/converter'
    held={}
    if candidate.is_file() and os.access(candidate,os.X_OK):
        h=case/'held'; h.mkdir(exist_ok=True)
        hs=read(case/'held-checks.json')
        if hs is None:
            chk=subprocess.run([suite,candidate,h,'held'],env=env,capture_output=True,text=True,timeout=40)
            if chk.returncode: raise RuntimeError(chk.stderr)
            hs=json.loads(chk.stdout); dump(case/'held-checks.json',hs)
        held=scores(hs)
    if timed: category='time_budget'
    elif result.get('passed'):
        if not held: category='unverified_delivery'
        elif not all(held.values()): category='wrong_delivery'
        elif editor: category='passed_after_edit'
        elif stage=='official_arch': category='passed_package'
        elif stage=='compiler_fixit': category='passed_compiler_fix'
        elif stage=='projection_repair': category='passed_projection_repair'
        else: category='passed_first_build'
    elif stage=='requires_verification': category='withheld'
    elif stage=='clarify': category='clarification'
    elif stage in ('edit_response_failed','interpret_response_failed'): category='no_usable_hosted_response'
    elif 'completed_at' not in result: category='runner_error'
    else: category='unsolved'
    row=dict(id=t['id'],family=t['family'],start=begin,seconds=elapsed,exit_code=rc,result=category,
             pipeline_stage=stage,editor=editor,initial=initial,checks={k:scores(v) for k,v in phases.items()},
             held=held, calls=calls)
    dump(receipt,row)
    print(t['id'],category,stage,elapsed,flush=True)
    return row

def main():
    ap=argparse.ArgumentParser(); ap.add_argument('out',type=Path); ap.add_argument('--jobs',type=int,default=3)
    args=ap.parse_args(); out=args.out.resolve()
    subprocess.run(['sha256sum','--check','freeze.sha256'],cwd=HERE,check=True)
    if not (ROOT/'boilerplate/active').samefile(CATALOG): raise ValueError('active catalog differs from release-101')
    if not out.is_relative_to(ROOT.resolve()/'experiments'): raise ValueError('choose a directory on the corpus drive')
    env=environment()
    for key in ('PICKER','UDPIPE_MODEL','EMBEDDER'): assert Path(env[key]).is_file(),key
    tasks=read(HERE/'gold.json')
    out.mkdir(exist_ok=True)
    if not (out/'config.json').exists():
        dump(out/'config.json',dict(start=stamp(),catalog=str(CATALOG),jobs=args.jobs,request_budget_seconds=BUDGET,
             production_head=subprocess.check_output(['git','rev-parse','HEAD'],cwd=REPO,text=True).strip(),
             working_pipeline_sha256={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in RUNNER.parent.glob('*') if p.is_file()},
             freeze_sha256=hashlib.sha256((HERE/'freeze.sha256').read_bytes()).hexdigest()))
    cache=out/'cooldowns'; cache.mkdir(exist_ok=True)
    env.update(HARD_QUOTA_CACHE=str(cache),HARD_OPENCODE_BIN=shutil.which('opencode'),
               PATH=str(HERE/'transport')+os.pathsep+env['PATH'])
    subprocess.run([HERE/'transport/opencode','--seed',out],env=env,check=True)
    order=sorted(tasks,key=lambda t:((int(t['id'][1:])-1)%10,int(t['id'][1:])))
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for future in concurrent.futures.as_completed([pool.submit(execute,t,out,env) for t in order]): future.result()
if __name__=='__main__': main()
