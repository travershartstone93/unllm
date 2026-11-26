#!/usr/bin/env python3
"""Run selected frozen requests with a pinned brick bundle and the real hosted transport."""
import argparse
from hashlib import sha256
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "end-user-100"))
import run as benchmark


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("--catalog", type=Path, required=True)
    parser.add_argument("--digest", required=True, help="expected SHA-256 of the catalog SHA256SUMS")
    parser.add_argument("--mode", choices=["production", "legacy", "grounded"], help="default: production, or grounded when replay flags are supplied")
    parser.add_argument("--row-choice", action="store_true", help="offer the source-backed row selection contract")
    parser.add_argument("--predicate-scope", action="store_true", help="test source-backed row predicates with row choice")
    parser.add_argument("--source-words", action="store_true", help="offer numbered evidence for row predicates")
    parser.add_argument("--report-values", action="store_true", help="allow compact aggregate projections alongside chosen-row reports")
    parser.add_argument("--rank-ties", action="store_true", help="offer separate primary ranking and encounter-order tie rules")
    parser.add_argument("cases", nargs="+", help="frozen case IDs")
    args = parser.parse_args()
    if args.source_words or args.report_values:
        args.predicate_scope = True
    if args.predicate_scope or args.rank_ties:
        args.row_choice = True
    mode = args.mode or ("grounded" if args.row_choice else "production")
    if args.row_choice and mode != "grounded":
        parser.error("individual replay flags require grounded mode")
    bundle = args.catalog.resolve(strict=True)
    manifest = sha256((bundle / "SHA256SUMS").read_bytes()).hexdigest()
    if manifest != args.digest:
        parser.error("bundle digest differs from the pinned manifest")
    subprocess.run(["sha256sum", "--quiet", "--check", "SHA256SUMS"], cwd=bundle, check=True)
    subprocess.run(["sha256sum", "--quiet", "--check", "freeze.sha256"], cwd=benchmark.HERE, check=True)
    tasks = {task["id"]: task for task in benchmark.read(benchmark.HERE / "gold.json")}
    if set(args.cases) - tasks.keys() or len(set(args.cases)) != len(args.cases):
        parser.error("supply distinct case IDs from the frozen benchmark")
    out = args.out.resolve()
    out.mkdir()
    env = benchmark.environment()
    env.update(BRICK_COMPONENT_CATALOG=str(bundle), BRICK_EDITOR="off")
    grounded = "0" if mode == "legacy" else "1"
    effective = dict(grounded_reports=grounded, catalog=str(bundle), manifest=manifest, editor="off")
    features = {
        "row_choice": "BRICK_ROW_CHOICE", "predicate_scope": "BRICK_PREDICATE_SCOPE",
        "source_words": "BRICK_SOURCE_WORDS", "report_values": "BRICK_REPORT_VALUES",
        "rank_ties": "BRICK_RANK_TIES",
    }
    if mode != "production":
        # Historical trials explicitly pin their whole feature set.
        env["BRICK_GROUNDED_REPORT"] = grounded
    for name, variable in features.items():
        enabled = mode == "production" or getattr(args, name)
        if mode != "production":
            env[variable] = "1" if enabled else "0"
        if enabled:
            effective[name] = True
    repo = benchmark.REPO
    planner = repo / "build/native/brick-provider-plan"
    benchmark.dump(out / "protocol.json", dict(effective=effective, cases=args.cases,
        cohort="historical development", planner_hash=sha256(planner.read_bytes()).hexdigest(),
        pipeline_hashes={p.name:sha256(p.read_bytes()).hexdigest() for p in benchmark.RUNNER.parent.iterdir() if p.is_file()},
        test_hash=sha256((HERE / "check.sh").read_bytes()).hexdigest(),
        suite_hash=sha256((benchmark.HERE / "freeze.sha256").read_bytes()).hexdigest(),
        head=subprocess.check_output(["git","rev-parse","HEAD"],cwd=repo,text=True).strip()))
    rows = []
    for case in args.cases:
        result = benchmark.execute(tasks[case],out,env,HERE / "check.sh")
        if benchmark.read(out / case / "run/planning-config.json") != effective:
            raise RuntimeError(f"{case}: runner configuration did not match the pinned protocol")
        rows.append(result)
    benchmark.dump(out / "results.json", rows)


if __name__ == "__main__":
    main()
