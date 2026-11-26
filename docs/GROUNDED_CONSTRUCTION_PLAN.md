# Development plan for reliable C++ construction from English

Historical development plan. The [V5 Master Plan](UNLLM_MASTER_PLAN_V5.md) governs new work. The protocols and protected cases below retain their original scope.

**Status — phase 2, grounding English report requirements.** The native planner now distinguishes a repeated ranking rule from a reference to it in a tie sentence. On the same 58 B62 interpreter answers, verified deliveries went from 43 to 46. All 43 previous successes produced identical executables. On four new requests, fresh submissions delivered 2/4 with the hosted chain and 2/4 with Luna at medium effort. On seven further refusals, supplying either ranking occurrence yielded the same verified executable. The next experiment will compare what each occurrence means for the plan and source obligations before asking for clarification. [B63 results](EXPERIMENT_LOG.md#b63--resolving-repeated-ranking-citations) · [B62 baseline](EXPERIMENT_LOG.md#b62--binding-ranking-fields-and-checking-predicate-populations)

The target is a correct, reusable C++ program on the user's first submission. Start with row-based command-line programs that read, group, select, count, filter and order records. Keep the hosted interpreter and optional editor in the integrated pilot. The implementation work belongs in the existing C++ provider planner. The miner can continue supplying bricks independently.

The first deliverable is concrete. A user asks for bookmark counts by URI scheme in order of first appearance. The interpreter describes that result. The planner discovers that the URI reader supplies the scheme, connects the reader to the grouped-report compiler and delivers a tested program without an edit or a hand-supplied operation. The second deliverable is transfer. The planner learns a useful sequence from successful programs and applies it to a fresh request whose field names, conditions and domain have changed.

## Why these changes come first

- **A known producer cannot reach a known consumer.** On H079, supplying the URI reader's scheme column to the report produced a program that passed 5/5 fixtures. Reversing the order passed 2/5. An invented reader selector, `scheme_lower`, passed the catalog's string check and then failed all five fixtures. This gives us separate targets for field binding, provider composition and argument validation. [B52 controls](EXPERIMENT_LOG.md#b52--where-the-14-report-interpretations-fail)
- **Visible operations still need someone to compose them.** Restoring retrieved operation descriptions on four historical requests yielded 0/8 fresh successes. Supplying the four working plans through the relaxed general handoff built 4/4 on the first attempt. The existing port planner takes an *already ordered* list of effects. It can choose compatible providers and connect them, but the general interpreter currently supplies much of that list. [Experiment log](EXPERIMENT_LOG.md) · [Current handoff](../experiments/boilerplate/integrated/provider_emit.cpp) · [Port planner](../src/symbolic/provider_plan.cpp)
- **Some decisions already recur.** H001 and H006 both group rows, select each group's last row, apply a predicate, then return a field. The threshold and comparison vary. The existing report compiler already handles examples of this sequence. Reproducing one is a regression check. Learning when to use it on a fresh task is the capability we need to demonstrate. [Historical requests](../experiments/boilerplate/stress/end-user-100/REQUESTS.md) · [Provider composition tests](../experiments/boilerplate/integrated/test-provider-plan.sh)

## Proposed boundaries

| Component | Input → output | Decision it owns |
|---|---|---|
| Hosted interpreter | English → versioned goal per output role | Requested fields, values, comparisons, scope, order, input/output format and unresolved requirements. Bind each explicit constraint to its wording. |
| Native field resolver | Goal + declared input layout + catalog field capabilities → bound goal or diagnostic | What each field means, where it comes from, and which interpretations remain plausible. |
| Native construction planner | Bound goal + primitive behavior contracts + optional recipe package → candidate ordered effects | Which transformations can realize the goal and in what order. A recipe is a parameterized sequence of existing effects. |
| Existing picker and port planner | Responsibilities, brick evidence, candidate effects and providers → bound physical chain | The picker supplies preferences. The port planner checks connections and selects available providers. |
| Existing emitter, compiler and verifier | Physical chain → executable, checks and delivery decision | Build and run the C++ program. Preserve outstanding obligations throughout fallback and repair. |
| Offline library learner | Eligible, checked plans → proposed recipe package | Discover reusable combinations. Only reviewed, versioned packages enter the runtime planner. |

NaLIR supplies the precedent for grounding language against a real schema and exposing consequential ambiguity. DreamCoder supplies the precedent for learning parameterized routines from solutions and using them in subsequent search. Stitch supplies an existing offline routine-discovery tool. A small neural search ranker is a later option if traces show that valid plans exist but consistently fall outside the search budget. [NaLIR paper](https://www.vldb.org/pvldb/vol8/p73-li.pdf) · [DreamCoder paper](https://people.csail.mit.edu/asolar/papers/EllisWNSMHCST21.pdf) · [Stitch CLI](https://github.com/mlb2251/stitch)

## Milestone 0 — Freeze the starting point

1. Pin the reviewed **127-card** bundle by manifest digest and record the actual runner, prompts, working-tree diff, native binary, model/effort and checksums. The historical 100-request driver pins release-101 and strips `BRICK_*` variables. Add an explicit experiment configuration and verify it in the child process. Preserve the historical driver's defaults. [Current benchmark driver](../experiments/boilerplate/stress/end-user-100/run.py)
2. Allocate examples before exporting plans. Mark all 100 inspected requests as development/regression. Choose training families, group each request with all its roles, alternative plans and paraphrases, and check for equivalent plan duplicates across split boundaries. Reserve fresh English, expected behavior and discriminatory fixtures with an independent author/evaluator. Hold back entire task families for the final transfer decision.
3. Preserve three controls: H079 with its known reader connection, an existing direct CSV/TSV/JSON report, and the two readings of “latest qualifying record.” For the last pair, use records for one key with quantities `1` then `8` and a threshold of `3`. Selecting the latest qualifying record returns the first row. Testing whether the latest record qualifies returns nothing. Both programs can compile and have exactly the same types.

**Exit:** the historical runner reproduces its pinned controls, the new driver proves which bundle and options its child actually used, and the untouched acceptance set is sealed. Use the existing native provider composition test at every subsequent milestone. Log failures and fix the cause before promoting the next change.

## Milestone 1 — Give the interpreter a goal it can describe without planning

Add a versioned `requirement.goal` alongside today's report and legacy operations forms. Start with one grammar for grouped results. Support input fields, grouping keys, projected expressions, numeric or text comparisons, predicates on source rows, representative-row selection, predicates on selected rows or completed groups, and output order. Preserve encounter order, tie policy, header mode and explicit field order wherever the request specifies them. Distinguish an unspecified choice from a declared default. Each role uses exactly one requirement form.

An illustrative H079 role fragment:

```json
{
  "requirement": {
    "goal": {
      "version": 1,
      "kind": "grouped_report",
      "fields": [{"id": "f1", "name": "scheme", "case": "lowercase"}],
      "group_by": ["f1"],
      "select": [{"field": "f1"}, {"count": "*"}],
      "order_by": [{"value": {"first_position": true}, "direction": "asc"}],
      "evidence": [
        {"path": "/group_by/0", "quote": "of that scheme"},
        {"path": "/fields/0/case", "quote": "normalized to lowercase"},
        {"path": "/select/1", "quote": "the number of bookmarks of that scheme, including repeated bookmarks"},
        {"path": "/order_by/0", "quote": "in the order they first appear"}
      ]
    },
    "runtime": [],
    "uncovered": []
  }
}
```

The example shows only the report clauses. The complete H079 contract must also account for input rules such as comment skipping, output encoding and CLI behavior. In implementation, require evidence for explicit output, predicates, constants, scope and ordering or identify the documented default that supplied a value. Resolve exact quotes to offsets in the original request in native code. Handle repeated phrases by occurrence or surrounding context. The resolver must separately validate the meaning attached to each quote. [Exact English requests](../experiments/boilerplate/stress/end-user-100/REQUESTS.md)

**Files.** Extend `integrated/interpret-report.txt`, `provider-prompt.sh`, `interpret-shape.jq` and the intake in `run.sh` under the pilot switch. Add a native goal parser and validator, proposed as `report_goal.{h,cpp}`, to `brick-provider-plan`. Publish one versioned field/operator definition for the prompt and validator, with parity fixtures for both. Keep the single-object response, existing output roles, and current legacy replay support. Reject conflicting forms, dangling field references, unknown semantic operators and invalid scope. Record unknown meaningful clauses as outstanding requirements. A deferred general request goes through the existing general path.

**Exit:** intake admits a valid goal from the ordinary model-response path, rejects mixed goal/physical operations, preserves every explicit obligation in the control examples, and gives different goal structures for the two “latest” readings. Supplied JSON verifies the contract; fresh English separately verifies the interpreter.

## Milestone 2 — Resolve fields and connect real readers

1. Extend the provider contract view with **field capabilities**. Each reader declares input MIME, supported selector values, resulting field identities and types, output column layout, and row/order guarantees. Prefer metadata supplied by the bundle. For an older pinned bundle, use a reviewed compatibility entry matched to the actual provider effect and call, following the existing public-contract overlay. Publish the same supported selector domain to the native argument validator. [Contract overlay](../experiments/boilerplate/integrated/public-contracts.jq)
2. Add `field_resolver.{h,cpp}`. Resolve goal field IDs against a declared source schema or a producer reachable from the input MIME. Carry stable field identities until physical lowering. Raw URI and derived URI scheme are different fields even though both contain text. A headerless input requires enough supplied information to establish its column layout. The builder cannot assume access to the end user's future file, benchmark rows or expected outputs.
3. Return distinct outcomes. A unique supported reading yields the producer and bound fields. Competing readings that would change the answer yield one targeted clarification. An explicit meaning with no implementation yields a construction gap. An illegal selector yields a validation error. An unavailable provider cannot decide which of two plausible meanings the user intended.
4. Split source acquisition from `plan_group_report` in `group_report.{h,cpp}`. Keep the legacy entry point as a wrapper. Add a row-lowering entry that accepts a bound input layout. In `provider_emit.cpp`, prepend the reader's effects to the report's effects and invoke `checked_port_plan` from the **real** input MIME through to the destination. The URI case uses the reader's accepted `scheme` selector and physical column zero of its one-field output. Account for later column drops, additions and reordering when resolving projections.
5. Update `route.jq` so a compatible whole-output adapter cannot bypass a goal's requirements. Handle the early Arch acceptance branch in `run.sh` as well. A candidate lacking evidence for a mandatory goal constraint continues to construction or is withheld. Keep the reason visible in the receipt. Propagate semantic ambiguity, unavailable construction and malformed input distinctly through `assemble.sh` to the runner. Preserve existing editor eligibility for construction gaps and prevent an unresolved choice from silently becoming an editor guess.

**Exit:** H079 passes all five checks from ordinary English with editing disabled. Its trace names the scheme producer, field layout and first-appearance requirement. A different declared reader supports the same report through the same interface. Existing CSV header handling, TSV column order and JSON property binding pass. Test a missing producer, wrong but type-compatible field, unknown selector, genuine ambiguity, a misleading MIME-compatible adapter, and a two-output request with one unresolved role. Run each gate against the normal handoff.

**Per-run record.** Keep the raw interpreter response. Extend `components/emission.json` with a trace per output role containing the goal version, source phrase and resolved offsets, required field properties, chosen producer/layout, rejected alternatives and reason, expanded effects, and remaining obligations. Link it to `result.json` and the independent check receipt by run and role. Preserve obligation IDs across retries. Discharge one only when a named provider guarantee, checked plan property or independent assertion covers that obligation. A successful build cannot discharge an unrelated clause.

## Milestone 3 — Define what primitive operations mean

**Implemented for one selected input row per group.** The planner derives the intended behavior from the interpreted goal, interprets the numbered effects of its direct candidate separately, and checks that they agree on fields, predicate scope, winner, tie handling, projection and requested order. A new value-based condition format also passed the build controls. Advertising it to the model produced inconsistent first-submission results, so it stays experimental. B56 implemented and tested the distinction between encounter order and order by a declared integer field on the same input files. B57 checks whether a comparison qualifies the eligible rows or the chosen row using source spans and a behavioral question. A disagreement can prevent a wrong delivery. B58 added a source-word index and tested a fresh kiln-log pair with opposite filter scopes. Wider independent testing remains open. Count, sum and combinations requiring several different representatives still use the direct compiler without this semantic check. [Implementation and test record](EXPERIMENT_LOG.md#b55--checking-which-row-a-condition-applies-to)

Port compatibility alone permits both programs in the “latest” pair. Give the planner a limited, executable description of row behavior. Start with the operations needed for grouping, row selection, filtering, projection and ordering. For each, declare the input/output fields, field roles, which rows survive, effects on duplicates and order, and tie handling. Define predicates and comparisons with their real text/numeric behavior. Unknown semantics keep that primitive outside automatic recipe matching.

Use a small typed expression tree for these descriptions. For example, the trees for `keep_if(latest_per_key(rows), condition)` and `latest_per_key(keep_if(rows, condition))` differ at the root. Normalize field names to stable references and literals to typed values. Preserve execution order and scope. Share these definitions between a primitive-only construction search, the recipe importer and the runtime matcher. Add semantics once per supported primitive; avoid per-request labels or hand-authored dispatch rules.

**Files and exit.** Add the primitive definitions and a C++ checker next to the integrated provider contracts; register the sources and tests in `native/CMakeLists.txt`. Establish the primitive-only baseline by lowering or searching for a valid expression under a fixed budget. Check each primitive description against its actual provider on duplicate keys, empty input, ties and the order-reversing fixture. A routine that groups before a required row-level calculation must fail matching even if its ports connect. Keep today's direct report compiler as the first candidate for goals it already covers.

## Milestone 4 — Mine reusable plans offline

1. In `provider_emit.cpp`, export canonical bound effects and arguments for **every complete provider role**. Today only report-derived roles save `planned_operations`. Record operation order, field identities and their changing layouts, catalog digest, role and receipt reference. Associate the export with final acceptance, independent checks and outstanding obligations after the run finishes. Admit a training example only when the exported computation is traceable to the executable that passed. Quarantine edits that changed that computation, partial chains and untraceable artifacts. Label author-supplied reference plans separately from plans independently produced from English.
2. Add an offline tool under proposed `experiments/boilerplate/recipe-learning/`. Export training plans as typed expression trees and run a pinned Stitch CLI. Encode a column reference differently from a literal. For example, `"1"` can refer to column one in a membership operation or be literal text in a comparison. Where two arguments refer to the same field, preserve that relationship. Keep multi-output roles traceable to their parent request.
3. Import candidate routines into quarantine. Expand each occurrence with its original arguments and check it reconstructs the bound primitive plan, including order, field references and tie behavior. Compose the primitive descriptions from milestone 3 to derive what the routine does and when it applies. Reject unsupported primitives, unbound arguments, invalid layouts and claims of equivalence outside the supported algebra. Frequency nominates a candidate; it cannot establish that a routine satisfies a request.
4. Package each retained routine with version, primitive-contract digest, formal arguments, preconditions, derived result, expansion and provenance. The installed C++ planner reads this package. Stitch runs only during offline discovery. Keep separate receipts for discovery, review and activation so disabling a package restores primitive-only planning.

**Exit:** a real sequence shared by multiple training requests round-trips with different arguments. Mutating a column reference into a literal, swapping predicate scope or changing a tie rule fails validation. Previously inspected H001/H006 can establish round-trip correctness. Promotion requires fresh transfer in milestone 6.

## Milestone 5 — Use learned routines in the native planner

Insert matching **before** `checked_port_plan` inside the provider path. Match the rooted expression for the requested result against a routine's derived behavior. Bind its formal roles to actual fields and constants, check preconditions and expand it into ordinary effects. Permit composition with primitive steps when the routine covers only part of the goal. Track which goal clauses each step discharges. The existing picker still supplies brick preferences and the port planner still validates the physical chain.

Use bounded search over the current relation, available fields, order guarantees and remaining goal expressions. Try the direct compiler path first, then eligible routines and primitives, with deterministic tie-breaking. Deduplicate equivalent candidate states only when their field lineage, order and remaining obligations agree. Charge all alternatives to **one** role deadline and expansion budget. Retain the existing ceiling of 32 expanded effects and share the current 15-second port-planning allowance across candidates. Record expansions, exhaustion and first valid candidate. Reject a physical chain with holes as an automatic complete solution.

**Exit:** demonstrate that the same frozen routine binds different fields and values on a new development request, and that the opposite-scope request picks a different plan or correctly remains unresolved. Report any gain separately as new working coverage, fewer search expansions, or reduced edit usage. A faster rediscovery of an existing plan counts only as a search improvement.

## Milestone 6 — Decide whether to enable it

Keep the historical 100 as a wider regression suite. For fresh acceptance, include new domains, new combinations of supported behaviors, opposite-order pairs with distinguishable nonempty outputs, ambiguous requests and explicit capability gaps. Check outputs, required ordering, error behavior and all destinations. The evaluator alone sees hidden inputs, expected outputs and any SQL oracle. The production side receives the English, any schema/examples legitimately supplied by the user, and its normal public catalog.

Run the current pilot as the deployment baseline. Then compare four configurations with the same new goal intake and primitive semantics:

| Field resolution | Recipe package off | Recipe package on |
|---|---|---|
| Only directly declared fields | Primitive planner control | Additional effect of learned routines on already-bound fields |
| Resolve producer-derived fields too | Additional effect of grounding | Combined proposal |

Feed identical saved interpreter answers through the ordinary validator for paired component diagnostics. Separately run fresh English once per request per arm through the real runner. Pin the model/effort, provider policy, bundle, picker, deadlines and verifier. Log effective configuration and hashes in the child receipt. Treat outages, fallback calls, failed generations and retries as observed outcomes. A replay or privileged saved-plan handoff cannot earn first-submission credit.

**Primary measure:** accepted on the first submission, no hosted edit, no unresolved mandatory obligation, all independent withheld checks pass. Split clean first builds from deterministic repairs. Also report wrong accepts per request and per delivered program, clarifications, uncovered work, latency and total tokens including failed attempts. Recheck the production editor-enabled path for overall verified delivery, token use per correct delivery and lost prior successes.

**Promotion rule:** require a net gain in fresh first-submission verified deliveries for the combined change, no new wrong acceptance, and preservation of protected correct deliveries. To promote a learned package, also require comparative evidence on at least three structurally distinct fresh tasks, consistent with the existing roadmap. If grounding alone earns the gain, ship grounding alone. If recipes only reduce search cost, report that result separately and keep them experimental for the reliability objective. Disable a regressing package by digest and replay with the prior package. Record denominators, authorship, budget, diffs and outcomes in the experiment log. [Promotion and rollback policy](FUTURE_CODING_CAPABILITY_ROADMAP.md#64-promotion-and-rollback) · [Benchmark scoring conventions](../experiments/boilerplate/stress/end-user-100/README.md)

## Implementation order

Start with milestones 0–2 as one deliverable: the H079 field-to-reader connection through normal English intake. This can improve the pilot even if recipe discovery later yields nothing. Milestone 3 gives both the primitive planner and learned routines the same definition of correct behavior. Milestones 4–5 then test whether past construction decisions actually help a new request. Milestone 6 determines which parts should become defaults.
