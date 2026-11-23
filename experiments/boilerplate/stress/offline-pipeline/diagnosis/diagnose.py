#!/usr/bin/env python3
"""Offline scoring on frozen B38 traces and isolated operation probes."""
from collections import Counter
import hashlib
from itertools import permutations
import json
import os
from pathlib import Path
import subprocess
import sys

here = Path(__file__).resolve().parent
old, work, schema = (Path(arg).resolve() for arg in sys.argv[1:])
repo = here.parents[4]
catalog = json.loads(schema.read_text())["outcomes"]

def read(path):
    return json.loads(path.read_text())

def save(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2)+"\n")

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def names(ops):
    return [name for name, _ in ops]

def historical():
    rows=[]
    for case in read(old/"history.json"):
        name=case["id"]
        directory=old/"history"/name
        trace=read(directory/"candidates.json")
        spec=read(directory/"saved-spec.json")
        assert digest(directory/"saved-spec.json")==case["reference_sha256"]
        assert digest(directory/"request.txt")==case["request_sha256"]
        row={"id":name,"artifact":spec.get("artifact",{}).get("kind","cli"),
             "trace_sha256":digest(directory/"candidates.json"),"delivered":case["fresh"]["delivered"]}
        rows.append(row)
        if row["artifact"]=="header":
            continue
        assert len(spec["roles"])==1
        role=spec["roles"][0]
        req=role["requirement"]
        ops=[[o["outcome"],o["parameters"]] for o in req.get("operations",[req])]
        reference_names=names(ops)
        ranked=trace["ranked"]
        assert ranked and all(len(p["roles"])==1 for p in ranked)
        # All B38 candidates for these CLIs share the same inferred ports.
        ports={(p["roles"][0]["format"],p["roles"][0]["from"]) for p in ranked}
        assert len(ports)==1
        out,source=ports.pop()
        ports_match=(trace["input"]==spec["input_type"] and out==role["output_type"] and source=="input")
        clauses=trace["clauses"]
        options=[{o["operation"]:o for o in c["options"]} for c in clauses]
        def eligible(planned, repair_args):
            if len(planned)!=len(options):
                return False
            return all(name in available and (repair_args or available[name]["parameters"]==values)
                       for (name,values),available in zip(planned,options))
        # Reversal of a two-clause sequence is already present in the B38 constructor.
        natural_orders=[ops, ops[::-1]] if len(ops)==2 else [ops]
        ranks=[]
        same_bag=[]
        for i,plan in enumerate(ranked,1):
            proposal=plan["roles"][0]["operations"]
            if ports_match and proposal==ops:
                ranks.append(i)
            if ports_match and sorted(proposal,key=lambda x:json.dumps(x,sort_keys=True))==sorted(ops,key=lambda x:json.dumps(x,sort_keys=True)):
                same_bag.append({"rank":i,"operations":names(proposal)})
        values_present=all(any(name in avail and avail[name]["parameters"]==values for avail in options)
                           for name,values in ops)
        row.update(reference=ops, inferred_output=out, reference_output=role["output_type"],
                   ports_correct=ports_match, clauses=len(clauses), reference_length=len(ops),
                   all_names_in_shortlist=all(n in trace["shortlist"] for n in reference_names),
                   all_names_in_clause_options=all(any(n in avail for avail in options) for n in reference_names),
                   required_fields=sum(len(v) for _,v in ops), complete_bindings_available=values_present,
                   exact_rank=ranks[0] if ranks else None, same_bag=same_bag,
                   recoverable={"original":bool(ranks),
                               "binding":ports_match and any(eligible(plan, True) for plan in natural_orders),
                               "order":bool(same_bag),
                               "both":ports_match and any(eligible(plan,True) for plan in permutations(ops))})
    return rows

def probes():
    results=[]
    for probe in read(here/"probes.json"):
        directory=work/probe["id"]
        directory.mkdir()
        required=probe["operations"]
        vocab={k:catalog[k] for k in sorted(names(required))}
        save(directory/"vocabulary.json",{"outcomes":vocab})
        data=subprocess.check_output([old/"interpret",directory/"vocabulary.json",schema,probe["request"]],timeout=120)
        (directory/"trace.json").write_bytes(data)
        trace=json.loads(data)
        result={"id":probe["id"],"axis":probe["axis"],"clauses":len(trace["clauses"]),"status":trace["status"]}
        if probe["axis"]=="binding":
            name,values=required[0]
            proposals=[o["parameters"] for c in trace["clauses"] for o in c["options"] if o["operation"]==name]
            result.update(correct=values in proposals,bindings=proposals)
        else:
            matching=[]
            for p in trace["ranked"]:
                roles=p["roles"]
                if len(roles)==1 and Counter(names(roles[0]["operations"]))==Counter(names(required)):
                    matching.append(names(roles[0]["operations"]))
            result.update(correct=bool(matching) and matching[0]==names(required),
                          first_eligible=matching[0] if matching else None, correct_in_pool=names(required) in matching)
        results.append(result)
    return results

def replay_lines(row):
    directory=old/"history/lines"
    archived=read(directory/"saved-spec.json")
    evaluator=Path(os.environ["REAL_CORPUS"])/"experiments/boilerplate-B30/tools/held-check"
    scratch=work/"lines-behavior"
    scratch.mkdir()
    traces=read(directory/"candidates.json")["ranked"]
    reference=names(row["reference"])
    results=[]
    for candidate in [{"rank":None,"operations":reference}]+row["same_bag"]:
        rank=candidate["rank"]
        entry=scratch/(f"rank-{rank}" if rank else "reference")
        entry.mkdir()
        if rank:
            # Replay the complete fresh candidate, using B38's original CLI wrapper.
            sys.path.insert(0,str(here.parent))
            from run import spec_for
            spec=spec_for((directory/"request.txt").read_text().strip(),archived["input_type"],traces[rank-1]["roles"])
        else:
            spec=archived
        save(entry/"spec.json",spec)
        run=entry/"pipeline"
        env=dict(os.environ,DOMAIN_CASE="lines",BRICK_EDITOR="off",ARCH_PROGRAM_CATALOG="off",
                 BRICK_COMPONENT_CATALOG=str(schema.parents[1]),CORPUS_ROOT=str(old/"corpus"),
                 OFFLINE_SPEC=str(entry/"spec.json"),PATH=str(here.parent)+":"+os.environ["PATH"])
        with (entry/"run.log").open("w") as log:
            ret=subprocess.run([repo/"experiments/boilerplate/integrated/run.sh",directory/"request.txt",run,evaluator],
                               env=env,stdout=log,stderr=subprocess.STDOUT,timeout=240)
        delivery=read(run/"result.json")
        checks=read(run/"initial-checks.json")["checks"]
        assert (run/"calls/interpret/transport.log").read_text().splitlines()==["offline-spec-replay"]
        binary=run/"project/converter"
        assert binary.is_file()
        extras=[]
        for i,(content,want) in enumerate([("  \nz\n a\na\n\n","a\na\nz\n"),("z\n b\na\n \n","a\nb\nz\n")]):
            src=entry/f"input-{i}.txt";dst=entry/f"output-{i}.txt"
            src.write_text(content)
            process=subprocess.run([binary,src,dst],capture_output=True,timeout=10)
            actual=dst.read_bytes() if dst.exists() else None
            extras.append({"ok":process.returncode==0 and actual==want.encode(),
                           "expected":want,"actual":actual.decode() if actual is not None else None})
        results.append(dict(candidate,stage=delivery["completed_at"],accepted_by_old_suite=delivery["passed"],
                            archived_checks={k:v["pass_"] for k,v in checks.items()},extra=extras))
    return results

def main():
    history=historical()
    probe_rows=probes()
    behavior=replay_lines(next(row for row in history if row["id"]=="lines"))
    assert all(v for v in behavior[0]["archived_checks"].values()) and all(e["ok"] for e in behavior[0]["extra"])
    save(work/"evidence.json",{"b38_evidence_sha256":digest(old/"evidence.json"),"interpreter_sha256":digest(old/"interpret"),
                              "probe_sha256":digest(here/"probes.json"),"historical":history,"probes":probe_rows,
                              "lines_behavior":behavior})

if __name__=="__main__":
    main()
