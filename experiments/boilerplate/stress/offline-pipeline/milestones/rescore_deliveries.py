#!/usr/bin/env python3
"""Read-only scorecard for the autonomous B38 deliveries. Prints portable JSON."""
import argparse
import hashlib
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
# Retrospective reference annotations. None were available for interpretation or selection.
COUNT_SPANS = {
    "order-a": ["take the first 2"],
    "order-b": ["take the first 2 lines"],
    "counts-a": ["take the first 3 lines", "take the last 1"],
    "counts-b": ["take the first 1 line", "take the last 3"],
    "dependent": ["take the first 1 line"],
    "independent": ["take the first 1 line"],
}

def read(path):
    return json.loads(path.read_bytes())

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def plan_match(actual, reference, alternatives):
    if actual == reference:
        return "exact"
    if actual in alternatives:
        return "declared_equivalent"
    # A structural mismatch needs an explicit obligation or an equivalence review.
    return "needs_review"

def audit_fields(case, actual):
    fields = []
    spans = iter(COUNT_SPANS.get(case["id"], []))
    for slot, role in enumerate(case["roles"]):
        for pos, (op, params) in enumerate(role["operations"]):
            for key, value in params.items():
                span = next(spans, None) if key == "count" else None
                if span is not None:
                    assert span in case["request"] and str(value) in span
                selected = actual[slot]["operations"] if slot < len(actual) else []
                observed = None
                if pos < len(selected) and op == selected[pos][0]:
                    observed = selected[pos][1].get(key)
                fields.append(dict(output=slot+1, step=pos+1, operation=op, parameter=key,
                                   source_phrase=span, reference=value, observed=observed))
    assert next(spans, None) is None
    return fields

def fresh_row(case, archive, score, suffix):
    arm = score["arms"]["fresh_"+suffix]
    row = dict(id=case["id"], delivered=arm["delivered"], outcome=arm["outcome"])
    if not arm["delivered"]:
        return dict(row, role_verdict="no_delivery")
    base = archive/case["id"]
    trace = read(base/"candidates.json")
    assert trace["status"] == "ok"
    actual = trace["ranked"][0]["roles"]
    graph = read(base/"fresh/graph.json")["roles"]
    assert actual == [{k:r[k] for k in ("format","from","operations")} for r in graph]
    reference = {"input":case["input"], "roles":case["roles"]}
    alternatives = [{"input":case["input"],"roles":r} for r in case.get("equivalents",[])]
    plan = {"input":trace["input"], "roles":actual}
    held = read(base/f"held-fresh-{suffix}.json")
    other = score["arms"]["verified_"+suffix]
    same_binary = None
    if other["delivered"]:
        same_binary = digest(base/"fresh"/arm["kind"]/"project/converter") == digest(
            base/"verified"/other["kind"]/"project/converter")
    return dict(row, role_verdict=plan_match(plan,reference,alternatives), selected_plan=plan,
                held_checks=[test["pass_"] for test in held], fields=audit_fields(case,actual),
                has_multifield_reference_operation=any(len(params)>1 for r in case["roles"] for _,params in r["operations"]),
                executable_identical_to_verified=same_binary)

def historical(archive):
    rows=[]
    for case in read(archive/"history.json"):
        row=dict(id=case["id"],delivered=case["fresh"]["delivered"],outcome=case["fresh"]["stage"])
        rows.append(row)
        if not row["delivered"]:
            row["role_verdict"]="no_delivery"
            continue
        base=archive/"history"/case["id"]
        assert digest(base/"saved-spec.json")==case["reference_sha256"]
        spec, reference = (read(base/file) for file in ("fresh-spec.json","saved-spec.json"))
        if "roles" not in spec or "roles" not in reference:
            row["role_verdict"]="needs_review"
            continue
        def role_contract(s):
            # Free-text paraphrases and internal ids do not enter the CLI contract.
            return {"input":s["input_type"],"roles":[{k:r[k] for k in ("output_type","multiple","content","requirement")}
                                                      for r in s["roles"]]}
        chosen=role_contract(spec)
        row.update(role_verdict=plan_match(chosen,role_contract(reference),[]), selected_plan=chosen,
                   original_checks={k:v["pass_"] for k,v in read(base/"fresh/initial-checks.json")["checks"].items()},
                   executable_identical_to_verified=digest(base/"fresh/project/converter")==digest(base/"saved/project/converter"))
    return rows

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive",type=Path)
    archive=parser.parse_args().archive
    frozen=read(HERE/"evidence.json")
    assert digest(HERE/"cases.json")==frozen["cohort_sha256"]["cases.json"]
    assert read(archive/"results.json")==frozen["requests"]
    cases={c["id"]:c for c in read(HERE/"cases.json")}
    data={suffix:[fresh_row(cases[s["id"]],archive,s,suffix) for s in frozen["requests"]] for suffix in ("off","on")}
    data["historical"]=historical(archive)
    print(json.dumps(data,ensure_ascii=False,indent=2))

if __name__=="__main__":
    main()
