"""Pass the interpreter's actual parameter strings into the staged C++ API with empty data."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
from trial import HERE, NEW, get, write

PARAMS={'group_rows':('keys','group_order'),'aggregate_groups':('measure','value_column','result_order'),
        'select_group_row':('which','order_by','result_order')}
def operations(obj):
    if not isinstance(obj,dict): return
    vals=obj.get('operations',[])
    if isinstance(vals,list):
        for x in vals:
            if isinstance(x,dict) and x.get('outcome') in PARAMS:
                yield x['outcome'],x.get('parameters',{})

def main(work):
    work=work.resolve();binary=work/'argument-check'
    if not binary.exists():
        flags=shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs','brick-row-kernels'],
            env={**os.environ,'PKG_CONFIG_PATH':str(NEW/'runtime/duckdb/lib/pkgconfig')},text=True))
        subprocess.run(['c++','-O1','-std=c++17','-I'+str(NEW/'headers'),'-I'+str(NEW/'providers'),
                        HERE/'args_check.cpp','-o',binary,*flags],check=True)
    rows=[]
    for receipt in sorted((work/'fresh-staged').glob('*/receipt.json')):
        r=get(receipt);case=receipt.parent; spec=get(case/'run/calls/interpret/response.json',{})
        for role in spec.get('roles',[]):
            requirement=(spec.get('requirements') or {}).get(role.get('id'),role.get('requirement',{}))
            for op,parameters in operations(requirement):
                row=dict(id=r['request'],role=role['id'],operation=op,parameters=parameters,proposed_in_emission=('miner_'+op) in r['emitted'])
                if not isinstance(parameters,dict) or not all(k in parameters for k in PARAMS[op]):
                    row.update(valid=False,error='missing required parameters')
                else:
                    cmd=['/usr/bin/bwrap','--die-with-parent','--unshare-all','--ro-bind','/usr','/usr',
                         '--symlink','usr/lib','/lib','--symlink','usr/lib','/lib64','--dev','/dev','--tmpfs','/tmp',
                         '--ro-bind',str(NEW/'runtime/duckdb/lib'),str(NEW/'runtime/duckdb/lib'),'--ro-bind',binary,'/probe','/probe',op,
                         *[str(parameters[k]) for k in PARAMS[op]]]
                    p=subprocess.run(cmd,capture_output=True,text=True,timeout=10)
                    if p.returncode not in (0,1) or p.stderr: raise ValueError((p.returncode,p.stderr))
                    row.update(valid=p.returncode==0,error=p.stdout.strip())
                rows.append(row)
    write(work/'argument-checks.json',rows)
    for subset in ('H','T'):
        series=[r for r in rows if r['id'].startswith(subset)]
        print(subset,len({r['id'] for r in series if not r['valid']}),'requests with rejected parameters of',len({r['id'] for r in series}))
if __name__=='__main__': main(Path(sys.argv[1]))
