#!/usr/bin/env python3
"""Collect compact, portable evidence without the executables and full compiler traces."""
from collections import Counter
import json
from run import BUNDLE, CASES, HERE, ROOT, WORK, get, put, sha

rows=get(WORK/"results.json")
history=get(WORK/"history.json")
for row in history:
    base=WORK/"history"/row["id"]
    spec=get(base/"saved-spec.json")
    trace=get(base/"candidates.json")
    roles=[]
    for output in spec.get("roles",[]):
        req=output["requirement"]
        ops=req.get("operations",[req])
        roles.append({"format":output["output_type"],"from":"input",
                      "operations":[[o["outcome"],o["parameters"]] for o in ops]})
    row["artifact_kind"]="cli" if roles else "header"
    row["operations_retrieved"]=(all(name in trace["shortlist"] for r in roles for name,_ in r["operations"])
                                 if roles else None)
    row["reference_plan_rank"]=next((i for i,p in enumerate(trace["ranked"],1)
                                     if trace["input"]==spec.get("input_type") and p["roles"]==roles),None)
counts={arm:dict(Counter(row["arms"][arm]["outcome"] for row in rows)) for arm in rows[0]["arms"]}
evidence={"release":BUNDLE.resolve().name,"catalog_cards":len(get(BUNDLE/"catalog.json")),
          "outcomes":len(get(BUNDLE/"providers/contracts.json")["outcomes"]),
          "cohort_sha256":{name:sha(HERE/name) for name in ("cases.json","fixtures.json","PROTOCOL.md")},
          "scored_implementation_sha256":{p:sha(HERE/p) for p in ("interpret.cpp","rewire.cpp","check.py","run.py","opencode")},
          "totals":counts,"requests":rows,"historical_replay":history,"pdf":get(WORK/"pdf.json"),
          "postscore_sensitivity":get(WORK/"sensitivity.json")}
put(WORK/"evidence.json",evidence)
print(json.dumps(counts,indent=2))
