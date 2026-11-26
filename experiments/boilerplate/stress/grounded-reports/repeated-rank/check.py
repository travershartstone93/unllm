#!/usr/bin/env python3
from pathlib import Path
from runpy import run_path

here = Path(__file__).resolve().parent
run_path(str(here.parent / "transfer-check.py"))["run_suite"](here / "cases.json")
