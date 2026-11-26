"""Freeze operation visibility in the production prompt before a from-English benchmark."""
import argparse
import csv
import hashlib
import json
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
PROMPT_BUILDER = HERE.parents[1] / "integrated" / "provider-prompt.sh"
FROZEN = HERE.parent / "end-user-100"
CHECKS = {"ordinary", "boundary", "empty", "transfer", "sparse"}


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def load_json(path):
    return json.loads(path.read_bytes())


def profile(review, row_map, output):
    release = load_json(review / "review.json")
    bundle = Path(release["bundle"])
    if sha256((bundle / "SHA256SUMS").read_bytes()) != release["manifest_sha256"]:
        raise ValueError("Bundle does not match the reviewed release")

    subprocess.run(["sha256sum", "--check", "--status", "freeze.sha256"], cwd=FROZEN, check=True)
    requests = load_json(FROZEN / "gold.json")
    plans = load_json(review / "transfer/transfer.json")
    mapped = {row["id"]: bool(row["needed"]) for row in load_json(row_map)}
    ids = [task["id"] for task in requests]
    if ids != [f"H{i:03d}" for i in range(1, 101)] or set(ids) != plans.keys() or set(ids) != mapped.keys():
        raise ValueError("The English requests, plans and row mapping must cover H001 through H100")

    catalog = load_json(bundle / "providers/contracts.json")["outcomes"]
    output.mkdir()
    rows = []
    for task in requests:
        key = task["id"]
        plan = plans[key]
        checks = plan["checks"]
        roles = plan["roles"]
        if (plan["passed"] is not True or checks.keys() != CHECKS
                or not all(c["pass_"] is True for c in checks.values())
                or len(roles) != len(task["expected"]["ordinary"])):
            raise ValueError(f"{key} lacks a passing plan for all requested outputs")
        sequences = [[op for op, _ in role] for role in roles]
        required = {op for role in sequences for op in role}
        if not required.issubset(catalog):
            raise ValueError(f"{key} uses unknown operations: {required.difference(catalog)}")

        directory = output / key
        directory.mkdir()
        english = (task["prompt"] + "\n").encode()
        (directory / "request.txt").write_bytes(english)
        instructions = subprocess.check_output([PROMPT_BUILDER, bundle], cwd=directory)
        prompt = instructions + b"\nUser request:\n" + english
        (directory / "prompt.txt").write_bytes(prompt)

        # Score exposed dictionary entries, including all output roles. A word in
        # the user's request or in the header instructions does not advertise a CLI operation.
        vocabulary = load_json(directory / "vocabulary.json")
        objects = (json.loads(line) for line in instructions.splitlines() if line.startswith(b"{"))
        dictionaries = [obj["outcomes"] for obj in objects if "outcomes" in obj]
        if dictionaries != [vocabulary["outcomes"]]:
            raise ValueError(f"{key} prompt and vocabulary disagree")
        shown = set(vocabulary["outcomes"])
        missing = required - shown
        rows.append(dict(request=key, family=task["family"], row_mapped=mapped[key],
                         all_plan_operations_shown=not missing,
                         missing_operations=",".join(sorted(missing)),
                         plan_operations_by_output=" | ".join(" > ".join(role) for role in sequences),
                         shown_operations=",".join(sorted(shown)), prompt_sha256=sha256(prompt)))

    with (output / "visibility-127.tsv").open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]), delimiter="\t", lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("review", type=Path, help="review with the bundle pin and transfer/transfer.json")
    parser.add_argument("row_map", type=Path, help="B43 vocabulary-final.json")
    parser.add_argument("output", type=Path, help="new directory for the prompts and profile")
    args = parser.parse_args()
    profile(args.review, args.row_map, args.output)
