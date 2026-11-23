"""Compare real staged executables to a small row-by-row oracle on unseen inputs."""
import argparse
import json
import os
from pathlib import Path
import random
import subprocess
import tempfile
from trial import HERE, NEW, write

def make(rng, req, n):
    keys=['Oak','South','North','2','10','Å','west side','W,1']
    names=['Bo','A"B','a,b','i','Jules','X Y','René','b']
    tallies={}; winners={}; seen={}; lines=[]
    for _ in range(n):
        key=rng.choice(keys)
        name=rng.choice(names)
        number=rng.choice([0,-5,2,10,-13,2,3,111,0])
        if req=='T01':
            seen.setdefault(key,set()).add(name)
            line=(key,name,'title')
        elif req=='T02':
            if key not in winners or winners[key][0]<number: winners[key]=(number,name)
            line=(key,name,str(number))
        else:
            tallies[key]=tallies.get(key,0)+number
            line=(key,str(number))
        lines.append('\t'.join(line))
    if req=='T01': wanted=[str(len(seen[k])) for k in sorted(seen)]
    elif req=='T02': wanted=[winners[k][1] for k in sorted(winners)]
    else: wanted=sorted(tallies,key=lambda k:(-tallies[k],k))
    sep=rng.choice(['\n','\r\n'])
    return sep.join(lines)+(sep if lines and rng.randrange(2) else ''),wanted

def main(work, arm='reference-staged'):
    rng=random.Random(291311)
    results=[]
    for req in ('T01','T02','T03'):
        prog=work/arm/req/'run/project/converter'
        checks=[]
        with tempfile.TemporaryDirectory() as td:
            wd=Path(td)
            for i in range(36):
                data,wanted=make(rng,req,i if i<5 else rng.randrange(8,40))
                (wd/'source').write_bytes(data.encode())
                (wd/'out').unlink(missing_ok=True)
                p=subprocess.run([HERE/'transport/bwrap','--die-with-parent','--unshare-all','--ro-bind','/usr','/usr',
                    '--symlink','usr/lib','/lib','--symlink','usr/lib','/lib64','--dev','/dev','--tmpfs','/tmp',
                    '--ro-bind',prog,'/prog','--bind',wd,'/work','--chdir','/work','/prog','source','out'],
                    env={**os.environ,'B42_RUNTIME':str(NEW/'runtime/duckdb/lib')},capture_output=True,timeout=10)
                observed=(wd/'out').read_text().splitlines() if (wd/'out').is_file() else None
                checks.append(dict(passed=p.returncode==0 and observed==wanted,input=data,expected=wanted,observed=observed))
        results.append(dict(request=req,checks=checks))
    output = 'independent.json' if arm == 'reference-staged' else 'independent-fresh.json'
    write(work/output,results)
    print([(r['request'],sum(c['passed'] for c in r['checks'])) for r in results])
if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('work', type=Path)
    parser.add_argument('--arm', choices=('reference-staged', 'fresh-staged'), default='reference-staged')
    args = parser.parse_args()
    main(args.work.resolve(), args.arm)
