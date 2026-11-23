"""Replay first builds that failed to include the dependency of a mined row header."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
from trial import B41, HERE, NEW, get, write, historical

def rebuild(case):
    req=case.name; run=case/'run'
    root=case.parents[1]/'header-controls-replay'; dest=root/req
    if (dest/'result.json').exists(): return get(dest/'result.json')
    if not (run/'initial-build.log').is_file() or 'fatal error: miner_group_rows.hpp: No such file' not in (run/'initial-build.log').read_text(): return
    dest.mkdir(parents=True,exist_ok=True)
    shutil.copytree(run/'bricks',dest/'bricks')
    emit=historical.ROOT/'experiments/boilerplate-B19/emit'
    subprocess.run([emit,run/'library.txt',run/'contract.txt',dest/'project'],cwd=dest,check=True,capture_output=True)
    for name,lines in get(run/'edit-files.json',{}).items(): (dest/name).write_text('\n'.join(lines)+'\n')
    env=dict(os.environ,PKG_CONFIG_PATH=str(NEW/'runtime/duckdb/lib/pkgconfig'),B42_RUNTIME=str(NEW/'runtime/duckdb/lib'),
             HARD_CASE=req,PATH=str(HERE/'transport')+os.pathsep+os.environ['PATH'],PYTHONDONTWRITEBYTECODE='1')
    packages=(dest/'project/packages.txt').read_text().split()
    flags=shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs',*packages],env=env,text=True))
    result={'id':req}
    for variant in ('original','add_dependency'):
        if variant=='add_dependency': shutil.copyfile(NEW/'headers/miner_group_rows.hpp',dest/'bricks/miner_group_rows.hpp')
        cmd=['c++','-std=c++17','-fPIC','-O2','-Ibricks','project/converter.cpp','-o',variant,*flags]
        p=subprocess.run(cmd,cwd=dest,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
        (dest/(variant+'.log')).write_text(p.stdout)
        result[variant]=dict(build=p.returncode==0,first_error=next((line for line in p.stdout.splitlines() if 'error:' in line),None))
        if p.returncode==0:
            checks={}
            for label in ('development','held'):
                wd=dest/(variant+'-'+label);wd.mkdir()
                suite=B41/'check.py' if req.startswith('H') else HERE/'transfer_check.py'
                out=subprocess.check_output([suite,dest/variant,wd,label],env=env,text=True,timeout=45)
                checks.update({k:v['pass_'] for k,v in json.loads(out)['checks'].items()})
            result[variant]['checks']=checks
    write(dest/'result.json',result)
    return result

if __name__=='__main__':
    path=Path(sys.argv[1]).resolve()
    with ThreadPoolExecutor(max_workers=2) as pool:
        rows=[r for r in pool.map(rebuild,[f.parent for f in (path/'fresh-staged').glob('*/receipt.json')]) if r]
    write(path/'header-controls.json',rows)
    print('missing header',len(rows),'builds restored',sum(r['add_dependency']['build'] for r in rows))
