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

## E3 — Reconciled bulk consumer completion

The returned public completion and aggregate receipts supersede the December 10 README's 125/208 checkpoint. The comparison was produced on the existing bulk-consumer revision `24c878dcffd26367064470e4946ae0c3c2c43786` with the frozen recovery builder SHA-256 `2dfa40d1b4c6b4c45fc6b8721bfcac7c34ba69ac1bb6b49be97d37853f77d048`. Aggregate receipt SHA-256 (as recorded in the public completion report): `6d88f0ce93005918907d8f04043e5c02d3864db42d854cd953577dea23172503`. The original parent is `38122b786a86bd2a3455af4dea5affbdddebe41df3b46d2cb857d431b4fccc8d`, not the live baseline used in E1–E2; the successor is `68d8a2d181606bf962e18f19bf7e004da9d44d65cfa0a779c5a1a6ceba5b3b93`.

| Measure | Reported result |
|---|---:|
| Parent checked misses | 208/208 |
| Staged cohort evaluated | 208/208 |
| Delivered programs | 202 |
| Execution failures | 1 |
| Not in successor | 5 |
| Positive rows | 4597 |
| File launches | 612 |
| Exact removals | 203 |
| Supplemental frozen rows | 540/540 (54 selected jobs) |

Checkpoint 125 and resumed 83 account for the entire denominator. The 540 supplemental rows comprise 80 independently modeled Gregorian/Euclidean rows and 460 signed PostgreSQL differential rows. The point workflow reports 63 frozen rows and an exact-removal refusal; a later guided ordinary point translation reports six fresh rows and sixteen refusal checks on the same binding. Do not count these as new mined capabilities.

Wire holds are retained: to_oct, to_hex, to_bin and width_bucket require domain evidence; parse_filename requires explicit nullable/defaulted roles and is the published execution failure. The receipt also reports a fifth not-in-successor disposition; do not infer its identity from the five wire holds. No production activation occurred. Independent novelty scoring was not performed. The earlier ceiling of 190 new non-null behaviors remains a ceiling, not a verified count or the 200-distinct target.

E3 is reconciled with recorded holds, not an unconditional acceptance pass. No resume implementation or repeat of the 208 cases is required merely to finish the already executed cohort. Raw receipts remain on the corpus volume. The report is a readback of the user's supplied public evidence, not an independent replay.

## Next action

E4 starts from the retained source-witness worker revision `01d06bbe06f9e16ef12b0c653bc78c3515d90f4e` in the isolated Brick-miner branch `chatgpt/v5-acquisition-e4`. Rebuild and audit it, then measure preflight eligibility under unchanged pinned plans, including any authority or provenance rejection. Do not launch qualification or alter approval records, active catalogs, frozen goals or wire contracts. Reconcile the newer source-witness receipts before changing acquisition logic. Report discovery, eligibility, qualification and distinct ordinary deliveries as separate denominators.

## E5 — Frozen English intake development audit

At revision 76859b43c88953466f465407e9b2ff21d08acdf6, the public CLI produced 9/12 correct dispositions: four correct formal groundings out of seven complete or explicitly answered requests, five appropriate clarifications out of five, and zero false groundings in this small development cohort. Three programs compiled but were not executed. The rectangle goal was correctly grounded and then refused by the original catalog. The equivalent digest, rectangle and ZIP paraphrases all failed grounding (0/3); they produced seven, nine and fifteen questions respectively. The rectangle paraphrase reached the digest route rather than the geometry route. No generated-program execution or independent transfer credit follows.

- Receipt SHA-256: ed8457fa04022eda7e75de30fb8a66ab2980cbb9feef4a9d24845bd8b4f242a6
- Frozen cohort: 98a0dae972eb92e190f77da31e46410a630f737e8677638a2af7f6e7c0731056
- CLI: 91b9bcdd50f822c37d051d2a6d91b5e934a2c965ef405c358df31945bccda182
- Semantic worker: 676fefaef2310ce09d84757a0b641722ba1018e46fbcd56ddda3db9a62648f36 (same as E2b)
- Active profile: 38ab38d5a102de24d818cb395264196563bbdc22ffce9277750d11c907ddf0fe
- Active catalog: 147f1c8f7c119efccdf3c72ffa53525358a251355ea4a5311bf0b7d1e15f6e1c

The principal defect is semantic coverage under paraphrase, including dispatch, not insufficient polynomial planning. Do not expand the three specialized grammars merely to pass these public prompts.

### E5b — Existing semantic graph diagnostic

The existing paragraph intake uses ACE/ERG and SemanticParser, but explicitly stops short of linking separate sentence requirements into a complete program. Probe those existing components against every clause of the same frozen E5 requests. Preserve source spans, normalization links, full MRS alternatives, enumeration limits, translation dispositions, local grounding traces and grammar/tool pins. Report both unique exact sentences and occurrences, separating syntax/grammar coverage from translation and local contract grounding. Shared predicates across returned readings are diagnostic only; they do not prove equivalence, unambiguous roles, negation, scope, complete obligation coverage or admission. Local goals are not complete application deliveries. This diagnostic does not alter any production intake, provider, planner, corpus or activation path and runs no generated programs. Use the findings to decide whether a general role/scope fact projection into the existing goal review is supportable; otherwise retain the missing grammar or semantic mapping as an explicit blocker. Subsequent repair must use fresh differently structured cases and retain all refusal controls.

### E5b measured result and next bounded repair

The diagnostic built and executed at 5552d0a0c19e17bb06257e5b3af356ef2228b3b8 after two harness-only repairs (disambiguated the polynomial Goal alias; initialized and retained the ground_program diagnostic arrays). The earlier aborted run earns no experimental credit.

| Measure | Clause occurrences | Unique sentence probes |
|---|---:|---:|
| Denominator | 58 | 34 |
| Returned grammatical readings | 57 | 33 |
| Semantic translator returned synthesis | 57 | 33 |
| Completed enumeration | 10 | 6 |
| Reached 128-reading cap and failed local grounding | 47 | 27 |
| Completed enumeration but unsupported local grounding | 10 | 6 |
| Grammar timeout | 1 | 1 |
| Local construction goals | 0 | 0 |

Across the 34 exact unique sentence probes, ACE returned 3657 readings (not a count of distinct semantic structures). None of the sentences was changed by the existing program lexicon normalizer. The compact receipt reports zero infrastructure errors, zero model calls, zero generated program executions and pins_preserved=true.

- Receipt SHA-256: c7002ee0a726e5b1f15ffb8e104c1abbb15a1d9405a46f579cb6b2937cccc0be
- Runner SHA-256: 52c70eb568c8237f5c1f2a36fbf13acd9b94ce660b142dea0e52d586625f9cca
- ACE SHA-256: 4e3726a9e017d1e3eaa99fb89b873dfeaac3c0c0bd1989927cef6c42421f57ca
- ERG grammar SHA-256: 2968621bf88d50cffa9ec52c5edead7b16aabff573421f2f97c113e056ff5c82
- Program lexicon SHA-256: b6263f5b65619c95673ab6ced1259b2f855dd98ff3e2f4373ac6ba2c237aa7af
- Frozen cohort SHA-256: 98a0dae972eb92e190f77da31e46410a630f737e8677638a2af7f6e7c0731056

The synthesis disposition alone is not a requirement interpretation. The probe calls ground_program on individual clauses, which are not generally complete programs; a zero count of local goals does not prove an inability to extract useful partial facts. Nevertheless, explicit unsupported predicate diagnostics (file, hash, numerical limit, directory, area, replacement) show the current file-domain semantic grounding is incomplete. The one-reading "Ignore directory entries." rejects _directory_n_1; enumerating more alternatives cannot solve that case. The rectangle paraphrase's input declaration has no readings due to unpacking timeout. Existing stream_spec in src/symbolic/stream_ground.cpp rejects predicates outside its bounded vocabulary before stream construction; its current operations do not represent the reviewed file-service contract space. Existing frames::Graph and evidence helpers expose predicates, roles and source spans, but BehaviourRequirements is oriented to a small GUI/state entity set.

Before editing production semantics, inspect the retained complete MRS graphs for the six unique complete-enumeration sentences and the six digest control/paraphrase sentences (12 unique probes, 969 returned readings). These selections are diagnostic witnesses, not a new acceptance cohort. Preserve all readings of each selected sentence, their hcons and variable properties, exact source links, and pins. No new execution, larger grammar budget, model call or source-specific regex additions are necessary for this evidence retrieval.

E5c design boundary: extend existing role/source/scope-aware requirement representation to express partial computational facts independently of complete-goal success; explicitly distinguish exact technical identifiers and literals from grammatical numerals, predicate senses and unresolved references. Bind operation meanings to reviewed catalog metadata where possible. Merge compatible facts across sentences, retain conflicting and unresolved obligations, then use existing typed goal admission and builder. A vocabulary extension by itself is not a semantics repair. Do not select a first grammatical reading or treat a bag of shared predicates as sufficient grounding. No production changes or generalization credit until the retained graph evidence supports a reusable mapping and fresh independently frozen tests verify it.
