#!/usr/bin/env python3
import json
import os
import subprocess
import sys
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parent/'end-user-100'))
from check import limits

task = next(t for t in json.loads((here/'transfer.json').read_text()) if t['id']==os.environ['HARD_CASE'])
program, folder = (Path(p).resolve() for p in sys.argv[1:3])
labels=('ordinary','boundary','empty','transfer','sparse')
checks={}
for index,(data,wanted) in enumerate(task['examples']):
    if (index>=3)!=('held' in sys.argv[3:]): continue
    label=labels[index]
    work=folder/label; work.mkdir(parents=True)
    (work/'source.tsv').write_text(data)
    command=['bwrap','--die-with-parent','--unshare-all','--new-session','--ro-bind','/usr','/usr',
             '--symlink','usr/lib','/lib','--symlink','usr/lib','/lib64','--dev','/dev','--tmpfs','/tmp',
             '--ro-bind',str(program),'/prog','--bind',str(work),'/work','--chdir','/work','/prog','source.tsv','result.txt']
    try:
        proc=subprocess.run(command,stdin=subprocess.DEVNULL,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,
                            timeout=10,preexec_fn=limits)
        dest=work/'result.txt'
        got=dest.read_text() if dest.is_file() and not dest.is_symlink() and dest.stat().st_size<65536 else None
        # A final line terminator is optional, as in the original B41 checks.
        checks[label]={'pass_':proc.returncode==0 and got is not None and got.splitlines()==wanted.splitlines()}
        if not checks[label]['pass_']: checks[label].update(expected=wanted,observed=got,exit=proc.returncode)
    except (ValueError,subprocess.TimeoutExpired) as exc: checks[label]={'pass_':False,'error':type(exc).__name__}
print(json.dumps({'checks':checks}))
