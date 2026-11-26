#!/usr/bin/env python3
"""Known-suite replay. Historic acceptance fixtures are reused, never counted as fresh holdouts."""
from run import PILOT, ROOT, WORK, call, env_for, get, interpret, logged, put, sha, spec_for
from concurrent.futures import ThreadPoolExecutor

suite32=ROOT/"experiments/boilerplate-B32-FObAiR"
suite37=ROOT/"experiments/boilerplate-B37-hFhfaC"
archive=WORK/"history";archive.mkdir()
tasks="transfer groups build finance gzip inventory lines queue sensors create".split()
def test(name):
    d=archive/name;d.mkdir()
    orig=suite32/(("final-" if name in ("transfer","create") else "release-live-")+name)
    text=(orig/"request.txt").read_text().strip()
    evaluator=(PILOT.parents[1]/"build/native/brick-learning-check" if name in ("transfer","create") else
               ROOT/"experiments/boilerplate-B30/tools/held-check" if name in ("lines","groups") else
               PILOT/"stress/cross-domain/check.py")
    options=[suite37/("suite-"+provider+"-"+name) for provider in ("ovh","horde")]
    options.append(ROOT/"experiments/boilerplate-B37-repair-diagnosis-EHrzQB"/name)
    reference=next(p for p in options if (p/"result.json").is_file() and get(p/"result.json")["passed"])
    spec=reference/"calls/interpret/response.json"
    trace=interpret(text,d)
    result={"id":name,"historical_spec":str(spec.relative_to(ROOT)),"reference_sha256":sha(spec),"request_sha256":sha(orig/"request.txt"),
            "fresh_status":trace["status"],"fresh_question":trace["question"]}
    for arm in ("fresh","saved"):
        if arm=="fresh" and trace["status"]!="ok":
            result[arm]={"delivered":False,"stage":trace["status"]};continue
        artifact=d/(arm+"-spec.json")
        if arm=="saved": artifact.write_bytes(spec.read_bytes())
        else: put(artifact,spec_for(text,trace["input"],trace["ranked"][0]["roles"]))
        env=dict(env_for(WORK/"corpus"),OFFLINE_SPEC=str(artifact),DOMAIN_CASE=name,LEARNING_CASE=name)
        base=d/arm
        proc=logged([PILOT/"integrated/run.sh",d/"request.txt",base,evaluator],d/(arm+".log"),env=env,timeout=240)
        if not (base/"result.json").exists():
            # A legacy evaluator may throw when a candidate has the wrong interface. Never accept.
            stage="evaluator_error" if (base/"initial-checks.json").exists() else "runner_error"
            result[arm]={"delivered":False,"stage":stage,"exit":proc.returncode}
        else:
            outcome=get(base/"result.json");result[arm]={"delivered":outcome["passed"],"stage":outcome["completed_at"]}
        assert (base/"calls/interpret/transport.log").read_text().splitlines()==["offline-spec-replay"]
    print(name,result["fresh"]["stage"],result["saved"]["stage"],flush=True)
    return result
with ThreadPoolExecutor(max_workers=2) as workers: put(WORK/"history.json",list(workers.map(test,tasks)))
