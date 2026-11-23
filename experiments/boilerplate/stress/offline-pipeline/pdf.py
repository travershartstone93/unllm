#!/usr/bin/env python3
"""Conditional repair challenge using B24's real PDF extractor and word counter."""
from run import B19, ROOT, WORK, call, compile_project, get, logged, put, sha
import os

base=ROOT/"experiments/boilerplate-B24/wiring-context/textstats"
suite=ROOT/"experiments/boilerplate-B23/frozen/check.py"
out=WORK/"pdf-challenge"
out.mkdir()
def checks(tag,exe):
    work=out/tag;work.mkdir()
    result=call([suite,exe,work],env=dict(os.environ,STRESS_CASE="textstats",CORPUS_ROOT=str(ROOT)))
    (work/"suite.stderr").write_text(result.stderr)
    outcome=__import__("json").loads(result.stdout)["checks"]
    return {k:v["pass_"] for k,v in outcome.items()}
reference=checks("known-working",base/"project/converter")
broken=out/"broken";broken.mkdir()
assert compile_project(base,base/"library.txt",broken/"project")
# The archived pre-edit library binds missing_1 to the PDF. The C++ function body is held fixed.
fault=checks("bad-wire",broken/"project/converter")
initial_source=sha(broken/"project/converter.cpp")
body=sha(base/"bricks/gaps.hpp")
results={"reference":reference,"broken":fault,"counter_header_sha256":body,"seed_source_sha256":initial_source,"controls":{}}
for name,source,expected in [("typed_edge","r1","text/plain"),("already_correct","r1","text/plain"),
                             ("independent","input","application/pdf"),("missing","","text/plain"),
                             ("ambiguous","r1 or input","text/plain"),("incompatible","r1","image/jpeg")]:
    branch=out/name;branch.mkdir()
    ports={"roles":[{"id":"r1","from":"input","format":"text/plain","accepts":"application/pdf"},
                    {"id":"r2","from":source,"format":"application/json","accepts":expected}]}
    put(branch/"graph.json",ports)
    library=out/"typed_edge/library.txt" if name=="already_correct" else base/"library.txt"
    p=logged([WORK/"rewire",branch/"graph.json",base/"route.json",library,branch/"library.txt"],branch/"rewire.log")
    result={"status":p.stdout.strip() or "rejected","reason":p.stderr.strip()}
    if p.returncode==0:
        assert compile_project(base,branch/"library.txt",branch/"project")
        result["source_sha256"]=sha(branch/"project/converter.cpp")
        result["checks"]=checks("checks-"+name,branch/"project/converter")
    else:
        assert not (branch/"library.txt").exists()
    results["controls"][name]=result
assert sha(base/"bricks/gaps.hpp")==body
put(WORK/"pdf.json",results)
