# Hard end-user benchmark results

100/100 production attempts finished. 39 verified deliveries, of which 0 passed on the first build. 90 attempts requested a hosted edit.

Of 43 accepted programs, 4 failed a withheld check. First builds passing all three development fixtures: 1. Final candidates passing all five fixtures: 52, including candidates the pipeline withheld.

| Outcome | Requests |
|---|---:|
| no_usable_hosted_response | 6 |
| passed_after_edit | 39 |
| unsolved | 38 |
| withheld | 13 |
| wrong_delivery | 4 |

| Workflow | Finished | Verified first build | Verified after edit | Other verified | Withheld by pipeline | Wrong deliveries |
|---|---:|---:|---:|---:|---:|---:|
| Inventory desk | 10 | 0 | 4 | 0 | 1 | 0 |
| Finance reconciliation | 10 | 0 | 4 | 0 | 0 | 4 |
| Parcel dispatch | 10 | 0 | 7 | 0 | 0 | 0 |
| Cold-room telemetry | 10 | 0 | 5 | 0 | 0 | 0 |
| Publishing desk | 10 | 0 | 4 | 0 | 2 | 0 |
| Archive inspection | 10 | 0 | 1 | 0 | 4 | 0 |
| Project file audit | 10 | 0 | 1 | 0 | 4 | 0 |
| Bookmark export | 10 | 0 | 2 | 0 | 2 | 0 |
| Build scheduling | 10 | 0 | 5 | 0 | 0 | 0 |
| Room bookings | 10 | 0 | 6 | 0 | 0 | 0 |

Of the candidates that passed all five fixtures, 13 were withheld because the runner still recorded unverified requirements. 1 of those had already passed on the first build. The hosted interpretation stage returned a JSON object on 98/100 finished attempts.

Median end-to-end time for a finished attempt was 76.6 seconds. Token fields and the fraction of attempts reporting usage are recorded in the ledger.

Among the 39 verified deliveries after a hosted edit, 38 edits supplied at least one whole-output function, 1 supplied at least one typed intermediate function, and 0 edited source ranges. A response can do more than one.

| Hosted model | Submitted attempts | Cooldown skips | Usable interpretations | Usable edits |
|---|---:|---:|---:|---:|
| aihorde/Qwen/Qwen3.8-Flash-Next | 155 | 0 | 80 | 71 |
| ovhcloud/gpt-oss-120b | 156 | 0 | 0 | 1 |
| opencode/big-pickle | 51 | 144 | 18 | 14 |
| opencode/qwen4-max-free | 12 | 144 | 0 | 0 |
| opencode/tidepool-alpha-free | 12 | 144 | 0 | 0 |
| opencode/iceman-free | 12 | 144 | 0 | 0 |
| opencode/beam-free | 12 | 144 | 0 | 0 |
| opencode/deepseek-v4.1-flash-free | 12 | 144 | 0 | 0 |
| opencode/flint-40b-free | 12 | 144 | 0 | 0 |
| opencode/hy4-flash-free | 12 | 144 | 0 | 0 |
| opencode/mimo-v2.6-flash-free | 12 | 144 | 0 | 0 |
| opencode/nemotron-3.5-lightning-free | 12 | 144 | 0 | 0 |
| opencode/nemotron-3.5-super-vl-free | 12 | 144 | 0 | 0 |

| Observed outcome at exit | Count |
|---|---:|
| model_edit | 39 |
| unverified_requirements | 13 |
| edited_source_failed_to_build | 12 |
| edited_program_failed_development_checks | 12 |
| invalid_interpretation | 7 |
| invalid_edit | 7 |
| withheld_fixture_failed | 4 |
| no_usable_response_after_quota | 4 |
| hosted_tool_action_rejected | 2 |

### Accepted programs that failed on withheld input

- **H015** Write every book line number alongside its running signed book balance. Bank entries must never affect the balance. Keep file order. On the transfer fixture, expected `[["2\t-7", "4\t-1", "7\t-1"]]` and observed `[["2\t7", "4\t13", "7\t13"]]`.
- **H017** For each side find its largest absolute transaction. Break ties using the earliest row. Output side, reference and original signed cents, in side-name order. On the transfer fixture, expected `[["bank\tE,7\t-7", "book\tE,7\t-7"]]` and observed `[["bank\t\"E\t7", "book\t\"E\t7"]]`.
- **H019** Which references have equal bank and book totals but different transaction counts? Require both sides. Print just the references alphabetically. On the transfer fixture, expected `[["Z"]]` and observed `[["T", "Z"]]`.
- **H020** List every exact signed amount appearing on both sides under the same reference, once per reference and amount. Sort by reference then numeric amount. On the transfer fixture, expected `[["E,7\t-7"]]` and observed `[["\"E\t7"]]`.

A fresh replay of all 86 retained executables reproduced the fixture verdicts. 52 passed all five. [Executable hashes and replay results](replay.json)

[Exact requests](REQUESTS.md) · [Per-request results](results.tsv) · [Stage checks and attempts](receipts.json) · [Protocol](README.md)

Task and fixture author: Codex. This is a stress suite of C++ data-processing programs. These rates describe this suite. A withheld pass tests a different fixture without showing it to the editor. An em dash means that executable was never tested at that stage.
