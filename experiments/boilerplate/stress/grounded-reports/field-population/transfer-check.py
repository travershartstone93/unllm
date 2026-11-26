#!/usr/bin/env python3
import os
from pathlib import Path
from runpy import run_path

here = Path(__file__).resolve().parent
name = os.environ["TRANSFER_CASE"]
manifest = "confirmation.json" if name.startswith(("platform-", "gallery-")) else "eligibility-transfer.json"
if name.startswith(("vault-", "orchard-")):
    manifest = "reserved.json"
run_path(str(here.parent / "transfer-check.py"))["run_suite"](here / manifest)
