#!/usr/bin/env python3
"""Post-score sensitivity checks, kept outside the preregistered totals."""
from run import CASES, WORK, check, get, put

out=WORK/"sensitivity";out.mkdir()
result={}
for name, expected in [("counts-a","b"),("counts-b","z")]:
    program=WORK/name/"fresh/initial/project/converter"
    result[name]=check(program,out/name,("text",["z","a","b","c"]),["text/plain"],[[expected]])
# Positive scoring control: score a known wrong, but compiled, sibling on the other request.
sibling=WORK/"order-b/fresh/initial/project/converter"
case=next(c for c in CASES if c["id"]=="order-a")
dev=get(WORK/"order-a/dev.json")
result["wrong_sibling_dev"]=check(sibling,out/"dev",dev["fixture"],dev["formats"],dev["expected"])
result["wrong_sibling_held"]=check(sibling,out/"held",("text",["z","a","z","b","a"]),dev["formats"],case["held"][0])
put(WORK/"sensitivity.json",result)
