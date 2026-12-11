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

### E5c — Retained-graph partial requirement projection

The returned export contains 12 exact sentences and 969 MRS readings, 22,298 predicates and 9,009 handle constraints. The export SHA-256 is 82a5e5bc61e5952f288d01e203f6022433d3d452d5bcdad04d2017845ba1ebbd. The original twelve graph hashes were reproduced from sorted compact JSON with the final LF; the graph counts match their clause receipts.

Both SHA-256 sentences split the identifier into SHA and the numeral 256 in all 256 returned readings (216 card and 40 yofc). The two 4096-byte sentences contain 216 card and 40 yofc readings at that numerical span. The completed 2048-byte limit sentence has six card readings and three yofc readings. Fourteen of the 82 rectangle creation readings interpret the hyphen in command-line as an interval. These are observed graph defects, not a justification for blindly discarding grammar alternatives.

The single "Ignore directory entries." reading binds an imperative root to an entry noun with a directory compound modifier and matching qeq restrictions. All nine completed "Limit each record to 2048 bytes." readings expose either a direct ARG3 measure or a linked to-complement, an explicit each quantifier, and a byte unit with an adjacent cardinal token or a numeric compound. This supports a narrowly scoped development projection of selection exclusion and upper measurement bounds. The new implementation accounts for every predicate and handle constraint for these two frames; requires explicit role, quantifier and source-literal links; holds negation, conditionals, unlinked scope and unfamiliar frames; and records source-anchored technical identifiers using the existing normalization machinery. A year reading can contribute only if an explicit unit compound links the exact adjacent numeral. This is a constrained recovery rule, not a general calendar-to-number conversion.

Use the existing v5-composition-e1 runner's --project-requirements RESOURCES GRAPH_EVIDENCE SHA256 NEW_WORKDIR mode. Replay all 969 readings, not a selected first reading, and check the twelve synthetic role/scope/literal controls. A partial consensus requires completed enumeration and identical projected facts from every returned reading. Do not credit capped enumerations, unaccounted relations or disagreement. Record per-reading provenance, distinct candidates and holds. The development target is two consensus partial requirements (ten candidate readings), not recovery of all twelve sentence goals. Source identifier spans protect numeric interpretation in this replay; the lexical overlay has not been applied to ACE re-enumeration or installed intake, so do not claim improved grammar coverage. This bounded ASCII prototype still needs independent fresh semantic cases, wider scope handling, cross-sentence reference binding, catalog-grounded operation senses and existing goal-review integration. No production parser, builder, catalog or execution authority is changed. No raw returned graph file is committed. The new C++ projection remains pending local compile and replay.

### E5c measured result

The returned E5c receipt at revision 82cfc796f09237e52cc0ef49cf724c5982615a7c meets the bounded projection targets: 12/12 graph pins, 969/969 readings, 10 candidate readings, two unanimous partial facts, both synthetic positive controls and all ten synthetic refusal controls passed. Ten sentences are held. The exclusion of directory entries has one supported reading; the 2048-byte per-record inclusive maximum has nine, including three unit-anchored calendar recoveries. Seven sentences have technical identifier links; 256 numerical and 135 interval predicates overlap these identifiers (predicate occurrences, not unique readings or evidence of parsing improvement). The 959 held readings comprise 343 without a reviewed root-sense frame, 288 not direct imperatives and 328 unsupported graph envelopes.

- Receipt SHA-256: c5c2b8ceff98c66bf2755e5b2218c450f5a08754d8e0fbf395f087644f5280ab
- Runner SHA-256: 9c6149300e25ae5099fb70160442f9f980b6206afd5be9e737363bb93b061f82
- Technical lexicon SHA-256: a599d59ef4e8d6bc501ec80832df8d3a61852ac8de3b8ff00ba9e6886a201ab7
- Input graph export: 82a5e5bc61e5952f288d01e203f6022433d3d452d5bcdad04d2017845ba1ebbd

All pins preserved; zero new grammar calls, models, complete goal admissions or generated program executions. The replay is development evidence against the same graphs that motivated the implementation, not fresh English transfer.

### E5d — Fresh English transfer and lexical intervention

Freeze intake_e5d_development.json (commit cb7203b9bfdfe06fd3b96d177dcef1ca29e2819d) before running the new mode. There are two retained reproduction controls, seven fresh positive sentences, seven fresh negative scope/domain sentences, and four lexical pairs (one retained technical sentence, three new). The raw full-sentence ACE root, timeout (4 s), candidate limit (128), and per-probe outer deadline (18 s) are held fixed; no fragment fallback. Keep partial_requirements.h unchanged. A fresh positive matches only when complete enumeration and unanimous partial projection agree with the evaluator-only expected fact. Negative success requires complete enumeration and no candidate facts; distinguish incomplete holds and ambiguous/partial holds from successful semantic rejection. Any wrong unanimous projection is a false admission within the partial-fact experiment. The 4 paired technical probes compare raw versus exact source-linked surrogate text using the existing normalization machinery, preserving complete graphs and identifier identities. Count graph readings with identifier-overlapping numerical or interval predicates and exact-span, role-linked nominal anchors in normalized readings; this is a diagnostic and not a proof of semantic equivalence. Never admit a normalized graph as a complete program or use expected values to construct a partial fact.

Run --audit-partial-intake RESOURCES COHORT SHA256 NEW_WORKDIR on the existing v5-composition-e1 executable. Score the fresh positives and holds without rewriting their requests, rules or expected facts after observing the result. Do not confuse an unfinished grammar enumeration with a successful refusal or a normalized token anchor with a qualified computational sense. The mode returns nonzero for infrastructure errors, false admissions or failed retained reproduction; the fresh coverage denominators are reported independently. No production parser, planner, catalog, shared transport or authority changes, no model or generated program execution. This remains a development cohort authored for the experiment, not independent held-out acceptance. Cross-sentence target resolution and complete typed goal admission remain open; do not merge facts solely because their local entity kinds have the same spelling.

### E5d measured result

At e6415420a1fb57dc20962ff0317ead75bfd810e6 the unchanged projection reproduced 2/2 retained controls and admitted 4/7 fresh positive partial requirements. The other three positives had exactly one distinct correct candidate but incomplete support across the returned readings: Ignore file entries (1/2), Skip rows (2/3), Limit every record to 512 bytes (9/11). Their enumerations completed; do not treat unsupported alternatives as equivalent or use majority voting. Six negative controls completed with no candidate facts; the conditional exclusion reached 128 readings and remains an incomplete hold. Zero false admissions, infrastructure errors, model calls, complete goal admissions or generated program executions; 24 grammar calls and preserved pins.

| Technical probe | Raw readings | Normalized readings | Normalized readings with all identifier anchors |
|---|---:|---:|---:|
| SHA-256 | 128 (capped) | 0 | 0 |
| SHA-512 | 111 | 4 | 4 |
| UTF-16 | 23 | 5 | 1 |
| C++ command-line | 37 | 8 | 4 |

All four exact lexical identity checks passed. Three nonempty normalized arms removed identifier-associated numerical/interval predicates, but only SHA-512 met the all-readings anchor check. This does not establish semantic equivalence or a general parsing improvement. Do not enable the overlay by default or interpret a zero-reading result as success.

- Receipt SHA-256: 5400152bd70c35d451d0abc99ee944cefff670ae095695e64b31cc708be076bc
- Cohort SHA-256: aa009761185235d85817d89d586cfc18ab5a3721742efb41cb506b8933fb16b1
- Runner SHA-256: 5d80c3150630183175cdf2c8a89668be07946bd58bf5ebe36d3cba2a5d30a728

### E5e — Bounded partial-fact integration

The next experiment uses an opt-in internal PartialClauseReview callback on the existing record and archive intake reviewers. Installed callers leave the callback empty; do not claim that the default production CLI has acquired this feature. The existing review still owns all other source obligations, required input roles, contradiction checks and typed admission. A byte limit binds only to each input record, not a file-size or character limit; the archive exclusion binds only to the existing regular-file member-selection contract. The experiment is deliberately not a new general application planner or a sentence rewriting system.

The frozen intake_e5e_development.json cohort contains 14 cases: five expected complete typed goals (two original controls, two direct synonym gains and one simulated guided gain), eight ordinary holds and one invalid-confirmation rejection. The full source requests compose retained clauses with other obligations. They are not independent fresh clause transfer tests. Before review, the harness pins the prior E5d receipt, re-derives every projection from its 20 retained raw graph documents, and checks candidate counts and facts. Direct binding needs unanimous complete enumeration. The guided test supplies a simulated explicit whole-clause interpretation for a single candidate in a complete enumeration; it must match the exact source occurrence and candidate, cannot override unrelated obligations, and is not an actual user's confirmation. Wrong-target, wrong-unit, conflicting constraints, conditional exclusion, missing input declarations and extra unrecognized actions remain holds. The evaluator-only equivalent canonical request checks the full semantic task excluding only source-specific admission identities; it is not used for construction.

Use --audit-partial-composition RESOURCES PACKAGE PIN E5D_RUN RECEIPT_SHA256 COHORT SHA256 NEW_WORKDIR. Preserve the original E5 semantic worker SHA-256 676fefaef2310ce09d84757a0b641722ba1018e46fbcd56ddda3db9a62648f36 and catalog pin 147f1c8f7c119efccdf3c72ffa53525358a251355ea4a5311bf0b7d1e15f6e1c. Build only v5-composition-e1 for the experiment; no rebuilding the resolver. For each matched complete typed task, use the existing worker's ordinary resolve command in a network-disabled read-only sandbox. Selection is exploratory and reported separately, with no compilation or execution credit. Target 14/14 review dispositions and fact bindings, five matching typed goals, two direct and one guided grounding gain, zero false admissions or errors. Do not expand the two special-case review paths into a new grammar to pass these prompts. After this bounded integration, assess broader reusable role/operation grounding and independent whole-task transfer; arbitrary cross-sentence anaphora and automatic general goal admission remain unproved.

### E5e measured result

At 8e8f8d642d9adb98e877fe308870179e6ab43eb0, the bounded partial-fact integration passed all 14/14 dispositions. Two original controls, two additional direct groundings and one simulated guided grounding produced five complete typed goals, matching evaluator-only canonical semantics and all resolving to qualified providers. Eight ordinary holds and one invalid confirmation rejection passed. The five accepted requests represent three distinct semantic task contracts, not five new capabilities: the 2048-byte LF SHA-256 task, the 512-byte LF SHA-256 task, and three equivalent ZIP SHA-256/first-maximum requests. Every ZIP arm selected archive_files_zip, digest_sha256_records and sequence_first_maximum_index. Both LF arms selected digest_sha256_records with the respective checked domain. The resolver remained unchanged.

- Receipt SHA-256: c770593663a099c4def3bfc88d5de67fc4f70f5fdb0d072f2e5810f7d2970bf8
- Cohort SHA-256: a5d787d1667907fdcbb39d0c7565be5626fdb8376a75f77792942b32aafcca17
- Runner SHA-256: 7d70851b2589275840fc8051196d99bef9250492ea02d73a6caab3aa5d9b4171
- Semantic worker SHA-256: 676fefaef2310ce09d84757a0b641722ba1018e46fbcd56ddda3db9a62648f36

All 20 retained raw graph documents replayed, no new grammar or model calls, no compilation or generated program execution, zero errors or false admissions and preserved pins. The differently specified upper limits are treated as an unresolved requirement choice by the existing reviewer, not as logically inconsistent inequalities. This is integration evidence using explicit application-family routing and retained clauses, not end-to-end live English or independent acceptance.

### E5f — Live hybrid intake and functional delivery

The opt-in experiment now calls the existing reviewer first and freshly enumerates only source clauses it marks unresolved. It uses unchanged partial_requirements.h, exact technical identity hints without surrogate rewriting, the same full-sentence ACE grammar budget, and the existing reviewer callbacks. Direct acceptance requires complete unanimous projection. Guided cases carry simulated exact whole-clause confirmation matching one retained candidate in a completed live enumeration, with source identity and other obligations checked. No E5d or E5e receipts or graphs are inputs. Routes remain explicitly supplied by the development cohort; this does not test automatic CLI dispatch or arbitrary application understanding.

The frozen intake_e5f_development.json (final pre-run cohort commit be7ddcf76ca6ad80c465cd0251a5c5b2cd758004) contains five intended positives and six negative controls. New full requests vary digest algorithms (SHA-224, SHA-384, SHA-512), measurement bounds and exclusion wording, including a matched unguided/guided every-record limit. Each complete goal must match the independently specified canonical reviewer contract, retain source obligations, and pass the existing typed guard and catalog role checks. Negative cases must preserve the specific unresolved question; conflict, uncovered action and missing archive selection controls additionally require a bound partial fact. Report incomplete enumerations separately. A cautious hold on a positive is a coverage miss, not a false admission. The baseline and enhanced routes share the same catalog.

The original E5 installed worker and file-build profile, catalog, grammar, ACE and lexical overlay are pinned. Use the ordinary --installed typed-specification entry, not a second builder. Actual native program and guard proof must be retained. In network-disabled resource-limited sandboxes, independently compute digests via Qt's QCryptographicHash and expected first-maximum positions from known fixture names. C++ test fixtures generate stored ZIP bytes; no selected reader is used by the oracle. Check LF order, blank and repeated records, exact bound, unterminated and UTF-8 records, empty input, mixed archive order, duplicates, empty archive and directory-only archive, late oversized records or members, malformed ZIP, and both existing and absent destination refusal states. A successful build is not counted as delivery without every applicable positive and negative execution check. Target all five intended deliveries and six correct holds, but retain any unresolved grammar or construction blockers without adapting the cohort. The five positive arms have a maximum of 34 program invocations if all deliver (three LF arms at six invocations each, two ZIP arms at eight each). Distinguish baseline, direct gains and simulated guided gains. No production activation, catalog mutation or independent whole-task acceptance claim. First-party implementation and fixture code remain C++. This closes the bounded integration investigation if the delivery and refusal checks succeed; broader role grounding and source acquisition remain unfinished.

### E5f measured result and conclusion of the focused semantic-intake cycle

At revision 3a01387635c2fe0f004d1017847b083fff9f21a9, the live hybrid intake experiment completed 10/11 frozen cases: four of five intended functional deliveries and all six negative controls. The remaining direct positive, "Limit every record to 64 bytes.", returned 11 grammatical readings with nine supporting the same correct byte-bound fact. The two unsupported readings prevented unanimous projection. No construction was attempted in that arm. The matched simulated guided confirmation delivered the program. Do not change the original denominator, count the guided and unguided attempts as two delivered tasks, or waive unanimous admission to force a score.

| Delivered arm | Route | Maximum bytes | Program SHA-256 | Runtime checks |
|---|---|---:|---|---:|
| record_baseline | original review, SHA-224 | 128 | 37ddc9bfa39a235a2543555ca54b046a9058c2c08f30d20dc213ad4b70f63d39 | 6/6 |
| record_every_guided | simulated guided, SHA-512 | 64 | 1c466617cd41f58b15fe92e641cc319fc9be1c462c7ad0f781b41be72496d49d | 6/6 |
| archive_skip_sha384 | live direct, SHA-384 | 128 | f8128c67fed79be018c4a588189db0bb7b5a92a654125436b36ad18f832f5759 | 8/8 |
| archive_all_sha224 | live direct, SHA-224 | 96 | 24a4a2ecdb59586262eac96742d8ab19d69231c7595b6e3a333ab4f08cba58f5 | 8/8 |

Four distinct compiled artifacts, all 28 actual program invocations passed (16 positive outputs, 12 refusals), 11 live grammar calls, zero retained graph inputs, zero model calls, zero false admissions or infrastructure errors. The four delivered goals matched the frozen canonical semantics, preserved original source obligations and retained a byte-guard flow proof tied to their selected provider. The two wrong-unit/target controls produced correct local facts but were rejected as incompatible with the required input role. The multiple-limit, uncovered-action, conditional and missing-selection controls all held with the specified questions; the conditional enumeration completed with 42 readings and no projected candidate. The direct and guided byte-limit probes retained the identical graph document SHA-256. The ordinary installed builder and active catalog remained unchanged.

- Receipt SHA-256: 0dd14f3086c4b167f0e3f21f4c1f12d7daf195b4d4f1b182cd40df62bb432e82
- Cohort SHA-256: 5d068cdf424f2d9339c6d6b02c8559b8fc52fa3fc28f498e17195ca8bab9075c
- Runner SHA-256: 7123689fdf0dd80501d0e034d3ef33011e54bcd12bd62941e93571359b28d8ed
- Original semantic worker SHA-256: 676fefaef2310ce09d84757a0b641722ba1018e46fbcd56ddda3db9a62648f36
- Active catalog SHA-256: 147f1c8f7c119efccdf3c72ffa53525358a251355ea4a5311bf0b7d1e15f6e1c
- Reviewed profile SHA-256: 38ab38d5a102de24d818cb395264196563bbdc22ffce9277750d11c907ddf0fe

Evaluator limitation discovered in receipt audit: all four positive SHA-384 ZIP outputs were [0], including the mixed ZIP fixture. The SHA-224 mixed ZIP fixture expected and returned [1], but the remaining three positive ZIP checks also returned [0]. A constant-zero reduction would survive the SHA-384 positive-output subset; the refusal checks are not sufficient to discriminate it. These are genuine passing development invocations, not mutation-qualified independent whole-program acceptance. Require independently frozen nonzero winners, changed order, ties at nonzero indices, and wrong-map/selection/reduction mutations in a subsequent broader acceptance cohort. Do not retrofit E5f or re-score its original results. The recurring polynomial planner -Wmaybe-uninitialized compiler warning was not investigated or modified in this cycle.

The E5 focused development cycle is now concluded with one coverage miss. It established a bounded hybrid mechanism, not unrestricted English interpretation. Explicit family routing, legacy clause reviewers, developer-authored fixtures, simulated guided approval and the unused-by-default production callback are material limitations. The receipt does not establish automatic ordinary CLI discovery, actual user feedback, arbitrary cross-sentence reference binding, general cross-domain construction, or independent G4/H5/I4 acceptance. Preserve the experiment and the original negative evidence. No production activation, broad parser change, or qualification promotion follows.

## Cross-track checkpoint and remaining V5 decisions (2026-12-11)

Reconcile against master 47fad23aab8495fa795c4cebd8d0a5e6ebf51634 and its existing docs/V5_ACCEPTANCE_MAP.json, not the number of development experiments. The map has 54 criteria (24 satisfied, 20 pending review, 6 uncovered, 2 failed, 1 blocked, 1 not applicable); its underlying snapshot precedes this development work. This is a count of recorded states, not an updated completion or effort estimate. Keep those formal dispositions unchanged until their prescribed evidence and review are satisfied.

| Area | Established evidence | Remaining gate |
|---|---|---|
| E1/E2 fixed-goal composition | 5/5 + 7/7 structured mathematical development deliveries, range-safe common-factor repair, exact catalog pins | H2b/I2: broader cross-domain shared planning and independently frozen novel combinations |
| E3 bulk consumption | Owner-returned completion report: 202/208 deliveries, one execution failure, five not in successor, 4597 positive rows, 203 exact removals, 540/540 selected supplemental reference rows; installed point workflow delivers on enrolled goal but not original authored goal | H1b/H6, patch G1/G3/G4/G5: reconcile five wire holds and one execution failure, count genuinely distinct net-new usable behavior, independently test new tasks and reproduce/rollback before any promotion |
| E4 acquisition | 27 native numerical services tested, 23 authenticated drafts after redundancy holds | G1/G2: independent novelty, source-derived provenance and ordinary family admission; authorized bounded automatic campaign, not another local lowering demonstration |
| E5 semantic intake | E5f 4/5 functional deliveries, 6/6 semantic controls, 28/28 runtime checks | H5a/H5b/H5/I4: connect live partial facts to the ordinary entry and actual guided review, compare fresh direct/guided tasks and independent oracles; not more synonym-specific experiments |
| Wider V5 | Earlier scoped dashboard, revision, synthesis and causal RSI evidence | H3/H4/H4c/H5/H6, I3/I5, P3/P4/P5/P7/P8: review protected cross-domain regression and real fresh subsystem/revision/maintenance behavior; recipe adoption, broader comparison, scaling and independent acceptance as prescribed |

E3 evidence anchors: comparison receipt 6d88f0ce93005918907d8f04043e5c02d3864db42d854cd953577dea23172503, authenticated successor 68d8a2d181606bf962e18f19bf7e004da9d44d65cfa0a779c5a1a6ceba5b3b93, 337 inherited and 203 new exact bindings. The recorded pre-consumer maximum of 190 new checked non-null behaviors applies only to the evaluated wire-admissible scope, not a proof of full-contract equivalence or a count of qualified novel capabilities. E4 checkpoint: brick-miner 7c5500920158d35d6dd649241a7ba1acf26aa87c, zero admission/novelty credit for 23 drafts. No addition of these overlapping counts and no claim that the 200-distinct capability threshold has been met.

Next work sequence: (1) reconcile the isolated development changes with the current integration histories and protected baseline; keep independently replayable evidence and do not merge experiments indiscriminately; (2) resolve the ordinary acquisition/admission and measured novelty gap in one bounded, explicitly approved campaign, with source/closure evidence, exact wire coverage, and matched consumer/remove/rollback checks; (3) freeze a genuinely structurally different multi-operation and stateful application cohort before adapting the shared typed requirements/planner, evaluate original/expanded catalog and unchanged/changed builder arms separately, and use independently qualified oracles; (4) evaluate the normal direct/guided CLI and interactive specification builder with real explicit confirmation, then review the outstanding maintenance, revision, scaling and comparison gates. An independent evaluator must own final acceptance cases, not the implementing assistant. Do not activate a staged catalog or change the formal acceptance map based on this checkpoint alone. No new run is required merely to close E5.
