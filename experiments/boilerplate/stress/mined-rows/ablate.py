"""Check whether the delivered binaries actually execute the mined native kernels."""
import argparse
import json
import os
from pathlib import Path
import subprocess
from trial import B41, HERE, NEW, get, write

def ablate(work):
    root=work/'execution-controls';root.mkdir(exist_ok=True)
    so=root/'trap.so'
    if not so.is_file():
        src=root/'trap.cpp'
        src.write_text('#include <unistd.h>\nextern "C" void brick_register_row_kernels(void*) { _exit(86); }\n')
        subprocess.run(['c++','-shared','-fPIC',src,'-o',so],check=True)
    controls=[]
    for arm in ('reference-staged','fresh-staged','fresh-active'):
        for receipt in sorted((work/arm).glob('*/receipt.json')):
            r=get(receipt)
            if not r.get('five'): continue
            case=receipt.parent
            prog=case/'run/project/converter'
            dest=root/arm/r['request']
            if (dest/'result.json').exists():
                controls.append(get(dest/'result.json')); continue
            dest.mkdir(parents=True)
            env=dict(os.environ,HARD_CASE=r['request'],B42_RUNTIME=str(NEW/'runtime/duckdb/lib'),
                     B42_ABLATION=str(so),PATH=str(HERE/'transport')+os.pathsep+os.environ['PATH'],
                     PYTHONDONTWRITEBYTECODE='1')
            suite=B41/'check.py' if r['request'].startswith('H') else HERE/'transfer_check.py'
            checks={}
            for label in ('development','held'):
                wd=dest/label;wd.mkdir()
                p=subprocess.run([suite,prog,wd,label],env=env,text=True,capture_output=True,check=True,timeout=50)
                checks.update(json.loads(p.stdout)['checks'])
            exits=[v.get('exit') for v in checks.values()]
            if not all(v['pass_'] for v in checks.values()) and 86 not in exits:
                raise ValueError(('Unexpected behavior under ablation',arm,r['request'],checks))
            obj=dict(arm=arm,request=r['request'],verified=r['verified'],used=86 in exits,checks=checks)
            write(dest/'result.json',obj);controls.append(obj)
    write(root/'summary.json',controls)
    for arm in ('reference-staged','fresh-staged','fresh-active'):
        rows=[r for r in controls if r['arm']==arm]
        print(arm,'executed kernel',sum(r['used'] for r in rows),'of',len(rows))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('out',type=Path);ablate(p.parse_args().out.resolve())
