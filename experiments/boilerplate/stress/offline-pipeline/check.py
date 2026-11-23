#!/usr/bin/env python3
"""External behavioral oracle, used first on one dev example and later on held fixtures."""
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys

def check(program, work, fixture, formats, expected):
    work.mkdir(exist_ok=True)
    source = work / "input file"
    kind, items = fixture
    if kind == "directory":
        source.mkdir()
        for name in items:
            (source / name).touch()
        (source / "nested").mkdir()
        (source / "nested" / "ignore").touch()
        (source / "link").symlink_to("nested/ignore")
    elif kind == "database":
        with sqlite3.connect(source) as db:
            db.execute("create table ordinary(x)")
            for name in items:
                db.execute(f'create view "{name}" as select x from ordinary')
    elif kind == "keys":
        source.write_text(json.dumps(dict.fromkeys(items, 3)))
    else:
        source.write_text("".join(line+"\n" for line in items))
    files = [work / f"output {i}" for i in range(len(formats))]
    proc = subprocess.run([program, source, *files], capture_output=True, timeout=10)
    observed = []
    for path, fmt in zip(files, formats):
        if not path.is_file():
            observed.append(None)
        elif fmt == "application/json":
            try:
                observed.append(json.loads(path.read_bytes()))
            except (ValueError, UnicodeError):
                observed.append(None)
        else:
            observed.append(path.read_text().splitlines())
    return {"pass_": proc.returncode == 0 and observed == expected, "exit":proc.returncode,
            "observed":observed, "expected":expected}

if __name__ == "__main__":
    job = json.loads(Path(os.environ["DEV_EXAMPLE"]).read_text())
    result = check(Path(sys.argv[1]), Path(sys.argv[2]), job["fixture"], job["formats"], job["expected"])
    print(json.dumps({"checks":{"dev":result}}))
