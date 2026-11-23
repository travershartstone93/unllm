#!/usr/bin/env python3
"""Run inside the network namespace created by reproduce.sh. Implementation is experiment-only."""
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

from check import check

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[3]
PILOT = REPO / "experiments/boilerplate"
WORK = Path(sys.argv[1]).resolve()
ROOT = Path(os.environ["REAL_CORPUS"])
BUNDLE = ROOT / "boilerplate/active"
SCHEMA = BUNDLE / "providers/contracts.json"
B19 = ROOT / "experiments/boilerplate-B19"
CASES = json.loads((HERE/"cases.json").read_text())
FIXTURES = json.loads((HERE/"fixtures.json").read_text())
def get(path):
    return json.loads(path.read_text())
def put(path, obj):
    path.write_text(json.dumps(obj,ensure_ascii=False,indent=2)+"\n")
def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
def call(args, **kw):
    return subprocess.run([str(x) for x in args],capture_output=True,text=True,**kw)
def logged(args,path,**kw):
    p=call(args,**kw)
    path.write_text(p.stdout+p.stderr)
    return p
def env_for(root):
    return dict(os.environ,CORPUS_ROOT=str(root),BRICK_COMPONENT_CATALOG=str(BUNDLE),
                BRICK_EDITOR="off",ARCH_PROGRAM_CATALOG="off",PATH=str(HERE)+":"+os.environ["PATH"])
def fixture_kind(c):
    return {"directory":"directory","database":"database","keys":"keys"}.get(c["id"],"text")
def fixture_data(c):
    return FIXTURES[c.get("variant",{"directory":"dir","database":"database","keys":"keys"}.get(c["id"],"text"))]
def graph(plan, input_format):
    return {"roles":[dict(id=f"r{i+1}",accepts=input_format,**r) for i,r in enumerate(plan)]}
def spec_for(text, input_format, roles):
    responsibilities=[]; contract=[]
    for i,role in enumerate(roles):
        phrase=text.split(";")[i].strip() if i < len(text.split(";")) else text
        identifier=f"r{i+1}"
        responsibilities.append({"id":identifier,"text":phrase})
        contract.append({"id":identifier,"text":phrase,"output_type":role["format"],"multiple":False,"content":"whole",
            "requirement":{"operations":[{"outcome":name,"parameters":params} for name,params in role["operations"]],
                           "runtime":[],"uncovered":[]}})
    return {"input_type":input_format,"roles":contract,"responsibilities":responsibilities}
def interpret(text, directory):
    request=directory/"request.txt"
    request.write_text(text+"\n")
    vocab=call([PILOT/"integrated/vocabulary.sh",SCHEMA,request],check=True)
    (directory/"vocabulary.json").write_text(vocab.stdout)
    output=call([WORK/"interpret",directory/"vocabulary.json",SCHEMA,text],check=True,timeout=145)
    (directory/"candidates.json").write_text(output.stdout+"\n")
    return json.loads(output.stdout)
def compile_project(base, library, project):
    emitted=logged([B19/"emit",library,base/"contract.txt",project],project.parent/"emitter.log")
    if emitted.returncode: return False
    packages=(project/"packages.txt").read_text().split()
    flags=shlex.split(call(["pkg-config","--cflags","--libs",*packages],check=True).stdout) if packages else []
    p=logged(["c++","-std=c++17","-fPIC","-O2","-I"+str(base/"bricks"),project/"converter.cpp","-o",project/"converter",*flags],project.parent/"build.log")
    return p.returncode==0
def assemble(directory, text, plan, input_format, devfile, suite=None, extra=None):
    directory.mkdir()
    put(directory/"graph.json",graph(plan,input_format))
    spec=directory/"spec.json"
    put(spec,spec_for(text,input_format,plan))
    base=directory/"initial"
    env=dict(env_for(WORK/"corpus"),OFFLINE_SPEC=str(spec),DEV_EXAMPLE=str(devfile),**(extra or {}))
    p=logged([PILOT/"integrated/run.sh",directory.parent/"request.txt",base,suite or HERE/"check.py"],directory/"run.log",env=env,timeout=240)
    if not (base/"result.json").exists():
        raise RuntimeError(f"runner infrastructure failure {directory} (exit {p.returncode})")
    result=get(base/"result.json")
    if not (base/"calls/interpret/transport.log").read_text().splitlines()==["offline-spec-replay"]:
        raise RuntimeError("unexpected transport")
    if (base/"calls/edit").exists() or (base/"calls/responsibilities/attempts").exists(): raise RuntimeError("unexpected model stage")
    if (base/"fixit-build.log").exists(): raise RuntimeError("uncontrolled repair")
    off={"delivered":result["passed"],"stage":result["completed_at"],"kind":"initial","action":"none"}
    if (base/"project/converter.cpp").exists(): off["source_sha256"]=sha(base/"project/converter.cpp")
    on={**off,"action":"ineligible"}
    if not (base/"route.json").exists() or not (base/"project/converter").exists(): return off,on
    repair=directory/"repair";repair.mkdir()
    p=logged([WORK/"rewire",directory/"graph.json",base/"route.json",base/"library.txt",repair/"library.txt"],repair/"rewire.log")
    if p.returncode: return off,dict(on,delivered=False,action="rejected",stage="invalid_dependency")
    if p.stdout.strip()=="unchanged": return off,dict(on,action="no_change")
    on.update(delivered=False,action="rewired",kind="repair",stage="repair_failed")
    if not compile_project(base,repair/"library.txt",repair/"project"): return off,on
    on["source_sha256"]=sha(repair/"project/converter.cpp")
    if not (base/"components/emission.json").exists(): return off,on
    emission=get(base/"components/emission.json")
    if emission.get("interpretation_errors") or any(e.get("typed_gaps") or e.get("uncovered") for e in emission["providers"]): return off,on
    if any(not row["bound"] for row in get(base/"route.json")["rows"]): return off,on
    place=repair/"dev";place.mkdir()
    p=logged([suite or HERE/"check.py",repair/"project/converter",place],repair/"dev.json",env=env)
    if p.returncode or not all(c["pass_"] for c in json.loads(p.stdout)["checks"].values()): return off,on
    on.update(delivered=True,stage="planner_rewired")
    return off,on
def decisions(c):
    name=c["id"]; directory=WORK/name;directory.mkdir()
    data=fixture_data(c)
    formats=[r["format"] for r in c["roles"]] or ["text/plain"]
    expected=c["dev"] if c["roles"] else [["a"] if name=="ambiguous" else ["kissa"]]
    items=data["dev"] if c["roles"] else (["a"] if name=="ambiguous" else ["cat"])
    put(directory/"dev.json",{"formats":formats,"fixture":[fixture_kind(c),items],"expected":expected})
    trace=interpret(c["request"],directory)
    result={}
    for arm in ("fresh","verified"):
        status=trace["status"] if arm=="fresh" else c.get("status","ok")
        if status!="ok":
            obj={"delivered":False,"kind":"stop","action":"none","stage":status,
                 "question":trace["question"] if arm=="fresh" else ("How many lines?" if status=="clarify" else "")}
            result[arm]=[obj,obj]
            continue
        roles=trace["ranked"][0]["roles"] if arm=="fresh" else c["roles"]
        input_format=trace["input"] if arm=="fresh" else c["input"]
        result[arm]=assemble(directory/arm,c["request"],roles,input_format,directory/"dev.json")
    put(directory/"decisions.json",result)
    print(name,"decisions frozen",flush=True)

def score(c):
    name=c["id"];directory=WORK/name;trace=get(directory/"candidates.json")
    decisions=get(directory/"decisions.json");possible=[c["roles"],*c.get("equivalents",[])]
    covered=c.get("status","ok")=="ok"
    opts=trace["shortlist"]
    retrieved=any(all(o in opts for role in plan for o,p in role["operations"]) for plan in possible) if covered else None
    ranks=[i for i,plan in enumerate(trace["ranked"],1) if trace["input"]==c["input"] and plan["roles"] in possible] if covered else []
    rank=min(ranks,default=None)
    loss=("control" if not covered else "retrieval" if not retrieved else "construction" if rank is None else
          "rank_below_three" if rank>3 else "ranking" if rank>1 else "decision" if trace["status"]!="ok" else "none")
    summary={"id":name,"expected":c.get("status","ok"),"fresh_status":trace["status"],"shortlist_complete":retrieved,
             "pool_size":len(trace["ranked"]),"first_equivalent_rank":rank,"first_interpretation_loss":loss,
             "selected":trace["ranked"][0]["roles"] if trace["status"]=="ok" else None,"question":trace["question"],"arms":{}}
    for arm,values in decisions.items():
        for label,decision in zip(["off","on"],values):
            result=dict(decision); observation=[]
            if result["delivered"]:
                if covered:
                    executable=directory/arm/result["kind"]/"project/converter"
                    formats=[r["format"] for r in c["roles"]]
                    for ix,(items,expected) in enumerate(zip(fixture_data(c)["held"],c["held"])):
                        loc=directory/f"held-{arm}-{label}-{ix}"
                        observation.append(check(executable,loc,(fixture_kind(c),items),formats,expected))
                good=covered and all(x["pass_"] for x in observation)
                outcome=("recovered" if result["action"]=="rewired" else "correct_first") if good else "wrong"
            elif result["stage"]=="clarify": outcome="clarification"
            elif result["stage"]=="unsupported": outcome="unsupported"
            else: outcome="unresolved"
            result["outcome"]=outcome
            result["held_passes"]=sum(x["pass_"] for x in observation) if observation else None
            if observation:put(directory/f"held-{arm}-{label}.json",observation)
            summary["arms"][arm+"_"+label]=result
    return summary
if __name__=="__main__":
    if sys.argv[2]=="decide":
        with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
            list(pool.map(decisions,CASES))
    elif sys.argv[2]=="score":
        # Assert every row was sealed before opening any held input.
        manifest={c["id"]:sha(WORK/c["id"]/"decisions.json") for c in CASES}
        put(WORK/"decisions.sha256.json",manifest)
        put(WORK/"results.json",[score(c) for c in CASES])
