# E1–E2 composition development checkpoint

Status: local execution receipts returned by the project owner; development evidence only. No production promotion or independent held-out acceptance is claimed.

## Pinned comparisons

- Initial construction source: `87e6bfe539b729ee71ea063dd121340a9eac07e7`.
- E1c runner revision: `7a2bec9811e064f00ed2e37b6320bbc9b7efb773`.
- E2 frozen development cohort revision: `d001272a7afbb139f2796bee14b7b7a745b0091f`.
- E2b factorization repair and controls: `e6a82ed185a15438b0894691a6e9e082bd9736b1`.
- Baseline manifest: `147f1c8f7c119efccdf3c72ffa53525358a251355ea4a5311bf0b7d1e15f6e1c`.
- Staged manifest: `68d8a2d181606bf962e18f19bf7e004da9d44d65cfa0a779c5a1a6ceba5b3b93`.
- E1c/E2 worker SHA-256: `550d70f9d5c5ed37de064c73113349cdbf10c24fdcce9890726546e02fe0a57e`.
- E2b worker SHA-256: `676fefaef2310ce09d84757a0b641722ba1018e46fbcd56ddda3db9a62648f36`.
- E2/E2b cohort SHA-256: `51aa778c99932c0e2726ebae607bfe78426df9c5639a4bedbdfe4a9aba66cafd`.
- Returned E2b receipt SHA-256: `f65d119991972cf3346a066e5f31542a7cebe5d580e925bc7b1ce2778006f743`.

## Measured scope

| Experiment | Baseline deliveries | Stage deliveries | Verified output rows | Refusal controls |
|---|---:|---:|---:|---:|
| E1c | 0/5 | 5/5 | 129 | 20 |
| E2 | 0/7 | 6/7 | 236 | 24 |
| E2b | 0/7 | 7/7 | 238 | 28 |

The original synthetic E1 planner run passed 20/20 tests. E1c and E2 used identical workers in both catalog arms, formal goals, and actual emitted programs. E2b changed the worker, kept both catalog pins and the cohort bytes fixed, and recovered the previously refused x^3-x^2 goal over integer x in [999,1000] through the general common-monomial fallback. All six previous E2 program hashes, runtime-link hashes and output hashes matched the E2b receipt. The recovered case checked both admissible integer inputs. All E2b invalid input tests preserved the prior destination. No arm errors or execution failures were recorded in E2b.

Across E1c and E2b, 12 development case deliveries, 367 checked rows and 48 refusal controls succeeded; do not add E2 again or interpret these as 12 distinct mined capabilities.

The experiment is bounded to formal integer-polynomial file goals and ordinary semantic-worker builds. The staged catalog supplied the qualified PostgreSQL add/subtract/multiply bindings. The repair uses the same native planner, domain checks and emitter rather than new provider code. It is not a complete algebraic search; no general search-completeness, English intake, independent acceptance, exact-removal attribution for the composite goals, full integration or 200-distinct-capability claim follows. Synthetic repair CTest results were not separately returned. Raw receipts and emitted artifacts stay in their original local run directories.

## Next action

Stop the polynomial-specific optimization loop. Reconcile the prior 208-goal consumer run with the actual public checkpoint and frozen policies; verify the original worker/source pins and remaining denominator. Prefer continuing the existing evaluator-owned protocol and preserving completed evidence. A changed builder or new test cohort must be reported as a separate comparison, not silently combined with the previous acceptance run.
