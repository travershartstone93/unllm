# Ranking fields and eligibility in the integrated runner

B62 reuses the nine B60 development requests and eight B61 eligibility requests. Four relay and seed requests, four platform and gallery requests, and four reserved email-style requests exercise the same choice in unfamiliar domains. The final four also change both input column layouts. A local Qwen writer paraphrased experimenter-specified behavior. The experimenter supplied file contracts, reviewed the English before submission and clarified one ambiguous reserved request before freezing it. These are synthetic within-family checks.

Each generated program receives three visible fixtures. After the runner exits, its executable faces two further fixtures, including all 120 permutations of a five-record input. A delivery requires runner acceptance and both withheld passes. Diagnostic runs with recorded answers or supplied operations are labeled separately. [Experiment log](../../../../../docs/EXPERIMENT_LOG.md#b62--binding-ranking-fields-and-checking-predicate-populations) · [Per-request results](results.tsv)

With the corpus and tools configured as in the local setup, run a reserved request from the repository root:

```sh
export TRANSFER_CASE=vault-eligible-last
suite="$PWD/experiments/boilerplate/stress/grounded-reports/field-population"
work=$(mktemp -d)
jq -ej --arg id "$TRANSFER_CASE" '.cases[$id].request' "$suite/reserved.json" > "$work/request.txt"
experiments/boilerplate/integrated/run.sh "$work/request.txt" "$work/run" "$suite/transfer-check.py"
cat "$work/run/result.json"
if [ -x "$work/run/project/converter" ]; then
  mkdir "$work/held"
  BRICK_COMPONENT_CATALOG="$CORPUS_ROOT/boilerplate/active" \
    "$suite/transfer-check.py" "$work/run/project/converter" "$work/held" held
fi
```
