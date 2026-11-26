"""Replay saved executables on the five frozen fixtures; no generation calls."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
from fixtures import HERE, load_tasks
from run import final_development_checks

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('raw',type=Path); ap.add_argument('--partial',action='store_true')
    args=ap.parse_args()
    raw=args.raw.resolve(); scores=[]
    tasks=load_tasks(); rows=json.loads((HERE/'receipts.json').read_text())
    if not args.partial: assert len(rows)==len(tasks)==len({r['id'] for r in rows})==100
    with tempfile.TemporaryDirectory(prefix='b41-candidate-audit-') as temp:
        for r in rows:
            case=raw/r['id']; binary=case/'run/project/converter'
            assert (case/'english.txt').read_text().rstrip('\n')==next(t['prompt'] for t in tasks if t['id']==r['id'])
            if not binary.is_file():
                assert not r['held'],r['id']
                continue
            if not os.access(binary,os.X_OK): continue
            wd=Path(temp)/r['id']; wd.mkdir()
            checks={}
            env=dict(os.environ,HARD_CASE=r['id'],PYTHONDONTWRITEBYTECODE='1')
            for phase in ('development','held'):
                got=json.loads(subprocess.check_output([HERE/'check.py',binary,wd,phase],env=env,timeout=55))
                checks[phase]={k:v['pass_'] for k,v in got['checks'].items()}
            # Some invalid interpretations have a built project that was subsequently
            # rejected. The retained program still has an independent replay verdict.
            assert r['held']==checks['held'],r['id']
            actual=final_development_checks(r['checks'],r.get('pipeline_verdict') or {})
            if actual: assert actual==checks['development'],r['id']
            scores.append(dict(id=r['id'],sha256=hashlib.sha256(binary.read_bytes()).hexdigest(),**checks))
    result=dict(finished=len(rows),replayed_binaries=len(scores),
                passed_all_five=sum(all(b['development'].values()) and all(b['held'].values()) for b in scores),binaries=scores)
    if not args.partial: (HERE/'replay.json').write_text(json.dumps(result,indent=2)+'\n')
    print({k:v for k,v in result.items() if k!='binaries'})
if __name__=='__main__':main()
