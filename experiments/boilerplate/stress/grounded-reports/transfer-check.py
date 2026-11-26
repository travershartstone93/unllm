#!/usr/bin/env python3
"""Score the frozen eligibility and tie cases in a read-only executable sandbox."""
import itertools
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "end-user-100"))
from check import limits


def records(case, fixture):
    rows = fixture["rows"]
    if fixture.get("permutations"):
        rows = [(f"group-{i:03}", item, value, eligible)
                for i, order in enumerate(itertools.permutations(rows))
                for _, item, value, eligible in order]
    # The same order of merit exercises numeric maximum and minimum.
    return [(group, item, value if case["extreme"] == "max" else -value,
             case["accepted"] if eligible else case["rejected"])
            for group, item, value, eligible in rows]


def expected(case, rows):
    # Filter placement and the second ordering term are independent variables.
    before = case["scope"] == "eligible"
    direction = "DESC" if case["extreme"] == "max" else "ASC"
    ties = "ASC" if case["tie"] == "first" else "DESC"
    query = f"""WITH ranked AS (
        SELECT *, row_number() OVER (PARTITION BY grp ORDER BY value {direction}, pos {ties}) AS place
        FROM records {'WHERE state = ?' if before else ''}
    ) SELECT grp, item FROM ranked WHERE place = 1 {'' if before else 'AND state = ?'} ORDER BY grp"""
    with sqlite3.connect(":memory:") as db:
        db.execute("CREATE TABLE records(pos INTEGER, grp TEXT, item TEXT, value INTEGER, state TEXT)")
        db.executemany("INSERT INTO records VALUES (?,?,?,?,?)",[(i,*row) for i,row in enumerate(rows)])
        return ["\t".join(record) for record in db.execute(query, (case["accepted"],))]


def check(program, root, lib, case, fixture):
    rows = records(case, fixture)
    wanted = expected(case, rows)
    work = root / fixture["name"]
    work.mkdir(parents=True)
    src, out = work / "in.tsv", work / "out"
    layout = case.get("layout", [0, 1, 2, 3])
    src.write_text("".join("\t".join(str(row[col]) for col in layout) + "\n" for row in rows))
    out.mkdir()
    command = ["bwrap", "--die-with-parent", "--unshare-all", "--new-session",
               "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib", "/lib64",
               "--dev", "/dev", "--tmpfs", "/tmp", "--ro-bind", str(lib), "/libs", "--setenv", "LD_LIBRARY_PATH", "/libs",
               "--ro-bind", str(program), "/prog", "--ro-bind", str(src), "/input", "--bind", str(out), "/out",
               "/prog", "/input", "/out/report"]
    try:
        proc = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL, timeout=10, preexec_fn=limits)
        f = out / "report"
        got = f.read_text().splitlines() if f.is_file() and not f.is_symlink() and f.stat().st_size <= 262144 else None
        result = {"pass_":proc.returncode == 0 and got == wanted,"exit":proc.returncode}
        if not result["pass_"]:
            result.update(expected_rows=len(wanted), observed_rows=None if got is None else len(got),
                          expected_sample=wanted[:4], observed_sample=None if got is None else got[:4])
        return result
    except (UnicodeError, subprocess.TimeoutExpired) as error:
        return {"pass_":False, "error":type(error).__name__}


def run_suite(manifest):
    data = json.loads(manifest.read_text())
    case = data["cases"][os.environ["TRANSFER_CASE"]]
    program, root = (Path(p).resolve() for p in sys.argv[1:3])
    lib = Path(os.environ["BRICK_COMPONENT_CATALOG"]) / "runtime/duckdb/lib"
    split = "held" if sys.argv[3:] == ["held"] else "visible"
    print(json.dumps({"checks":{f["name"]:check(program,root,lib,case,f)
                                for f in data["fixtures"] if f["split"] == split}}))


if __name__ == "__main__":
    run_suite(Path(__file__).with_name("eligibility-transfer.json"))
