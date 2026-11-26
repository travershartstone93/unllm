# Repeated ranking citations

This is the B63 Phase 2 test. A grouped report can name “the highest capacity” when it identifies the winning row and again when it explains what to do in a tie. The observable question is whether the native planner can use a single interpreter answer to build the requested program. Both the original source span and the tie reference are recorded when the new rule fires.

## Protocol

- Four implementer-authored English requests and five fixtures were frozen before the change. The requests vary column layout, rank direction, file-order tie rule, and whether the tie sentence comes first. Each task names a winner condition separately from the rank. These are four cases in one report family. [Requests and fixtures](cases.json)
- The configured hosted fallback chain and GPT-6 Luna at medium effort each received one submission per case and production version. Both arms use the same B61 report prompt, 127-card catalog, and normal editor policy. The hosted chain can try several providers within a submission.
- The paired arm replays each pre-change answer with the final planner, a byte-identical prompt and the network disabled. The historical comparison does the same for both backends' archived answers on all 29 B62 cases. A saved provider failure remains a failure. [Per-request results](results.tsv)
- A delivery requires runner acceptance on all three visible fixtures, followed by both withheld fixtures. One withheld check runs 120 permutations. SQLite supplies the expected rows. The audit compares executable SHA-256 on every previously passing replay and checks both recorded source offsets against the request. [Evaluator](check.py) · [Shared fixture runner](../transfer-check.py)
- The native controls exercise conflicting directions, extra conditions or entities, multiple ranking keys, a third occurrence, word-indexed evidence, byte positions after accented text, and a build invoked without a parser model. [Planner controls](../../../integrated/test-grounded-report.sh)

To run one case in a configured pilot, supply the normal runner environment and choose fresh, unused working directories. The example keeps the held fixtures out of assembly and editing.

```sh
repo=$(pwd)
suite="$repo/experiments/boilerplate/stress/grounded-reports/repeated-rank"
export TRANSFER_CASE=basin-min-last
trial=$(mktemp -d)
jq -rj --arg id "$TRANSFER_CASE" '.cases[$id].request' "$suite/cases.json" > "$trial/request"
"$repo/experiments/boilerplate/integrated/run.sh" "$trial/request" "$trial/run" "$suite/check.py" &&
  mkdir "$trial/held" &&
  BRICK_COMPONENT_CATALOG="${BRICK_COMPONENT_CATALOG:-$CORPUS_ROOT/boilerplate/active}" \
  "$suite/check.py" "$trial/run/project/converter" "$trial/held" held
```

## Result

On archived answers the planner recovered three programs and retained all 43 previously passing binaries. On the four new requests, the two backends delivered 5/8 when replaying the same pre-change answers and 4/8 on fresh submissions. The before score was 3/8. Two additional diagnostic builds for each of seven residual refusals used the primary and tie occurrence respectively. Each pair produced the same executable and passed both withheld fixtures. These supplied-citation controls are scored separately from English intake. [Experiment log](../../../../../docs/EXPERIMENT_LOG.md#b63--resolving-repeated-ranking-citations) · [Control results](occurrence-controls.tsv)
