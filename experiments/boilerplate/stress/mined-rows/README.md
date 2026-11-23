# B42 · Do mined DuckDB row operations improve C++ generation?

The staged 104-card library adds grouping rows, aggregating a group and selecting the first or last row per group to the live 101-card release. The earlier three hand-written implementations are reference code. This trial uses the DuckDB-source bundle with manifest `79dcd99668d0cec01d192d81e01ae1c7bb18222a4581013c937c5eea4ea07a91`. Both copies rebuilt from the signed offline cache must match that manifest.

The historical benchmark retains its three development and two withheld fixtures per request. A **verified delivery** requires the normal runner to accept the candidate and the final binary to pass all five. Each arm gets a new directory. Raw inputs, prompts, interpretations, emitted providers, compilers, checks, and model replies stay with that run. Packages are resolved from the existing installation and the staged bundle. An experiment-local Bubblewrap wrapper exposes its native libraries read-only to the executable inside the original fixture sandbox. The H010 sandbox control checks all five fixtures. No installer or catalog promotion is part of this trial.

| Comparison | What it measures |
|---|---|
| Archived interpretations under both catalogs, with editing disabled | Effect of adding the three providers to the original interpretations. Two of the 100 original requests had no saved interpretation. |
| Fresh interpretation and normal optional edit, using the staged library on all 100 requests | End-to-end delivery, withheld failures and editing burden. Historical full-run comparisons include provider variation. |
| Fresh staged interpretations replayed on the live catalog, editor disabled | Compare the old and new first builds on exactly the same proposed operations. An old catalog may reject a new operation explicitly named in a shared interpretation. |
| Repair comparison on an emitted partial plan | If a fresh staged run included a new brick and requested an edit, give the active library the same saved interpretation and allow a fresh hosted edit. Record correctness, editor output size, and provider. |
| Three new English requests (museum donations, radio auditions and prop inventory) | Run normal generation under both catalogs. Independently run both with the same supplied correct operations and the editor disabled. Fixture expectations are fixed in transfer.json. |
| Native execution control and additional inputs | Trap entry into the new native kernels in every five-fixture-passing staged executable. The three supplied-plan transfer programs also run on 108 new seeded inputs against an independent Python oracle. |

The 100 prompts informed brick selection. The three additional tasks were written for this experiment and deliberately exercise the target operations. Neither cohort estimates general end-user success. Cold or rate-limited providers use the configured fallback order and previously reported cooldowns. Unavailable interpretations and edits are recorded. Editor usage counters have provider-specific semantics. A shorter patch alone is insufficient evidence of lower token cost.

[Per-request results](results.tsv) · [Summary](RESULTS.md) · [Original benchmark](../end-user-100/README.md) · [Miner qualification](</home/whisper/repo-work/brick miner/row-ops/mined/RESULTS.md>)
