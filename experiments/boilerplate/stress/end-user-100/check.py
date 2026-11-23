#!/usr/bin/env python3
"""Run a candidate in an isolated temporary filesystem; never run it on the host."""
import json
import os
import resource
import subprocess
import sys
from pathlib import Path
from fixtures import DOMAINS, expected, load_tasks, records, source

def limits():
    for name,value in [(resource.RLIMIT_CPU,6),(resource.RLIMIT_FSIZE,4*1024**2),(resource.RLIMIT_AS,768*1024**2),(resource.RLIMIT_CORE,0)]:
        resource.setrlimit(name,(value,value))

def assess(task, program, folder, fixtures):
    checks={}
    for label in fixtures:
        work=folder/label
        work.mkdir(parents=True)
        inputs=work/'input'; inputs.mkdir()
        outputs=work/'output'; outputs.mkdir()
        name=DOMAINS[task['domain']][0]
        rows=records(task['domain'],label)
        source(inputs/name,task['domain'],rows)
        wanted=expected(task,rows)
        destinations=[f'result-{i+1}.'+('json' if fmt=='JSON' else 'txt') for i,fmt in enumerate(task['formats'])]
        command=['bwrap','--die-with-parent','--unshare-all','--new-session','--ro-bind','/usr','/usr',
                 '--symlink','usr/lib','/lib','--symlink','usr/lib','/lib64','--dev','/dev','--tmpfs','/tmp',
                 '--ro-bind',str(program),'/prog','--ro-bind',str(inputs),'/input','--bind',str(outputs),'/output',
                 '--chdir','/output','/prog','/input/'+name,*destinations]
        observed=[]
        try:
            proc=subprocess.run(command,stdin=subprocess.DEVNULL,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,
                                timeout=10,preexec_fn=limits)
            for dest,fmt in zip(destinations,task['formats']):
                p=outputs/dest
                if p.is_symlink() or not p.is_file() or p.stat().st_size>256*1024:
                    observed.append(None)
                    continue
                raw=p.read_text(encoding='utf-8')
                observed.append(json.loads(raw) if fmt=='JSON' else raw.splitlines())
            ok=proc.returncode==0 and observed==wanted
            checks[label]={'pass_':ok,'exit':proc.returncode}
            if not ok: checks[label].update(expected=wanted,observed=observed)
        except (ValueError,subprocess.TimeoutExpired) as exc:
            checks[label]={'pass_':False,'error':type(exc).__name__}
    return {'checks':checks}

if __name__=='__main__':
    task=next(t for t in load_tasks() if t['id']==os.environ['HARD_CASE'])
    program,folder=map(lambda p:Path(p).resolve(),sys.argv[1:3])
    held=len(sys.argv)>3 and sys.argv[3]=='held'
    print(json.dumps(assess(task,program,folder,('transfer','sparse') if held else ('ordinary','boundary','empty')),ensure_ascii=False))
