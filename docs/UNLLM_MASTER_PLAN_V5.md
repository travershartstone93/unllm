# unllm — V5 Master Construction and Research Plan

**Date:** November 25, 2026  
**Status:** V5 — final planned architectural revision and single governing implementation baseline; proposed work, not implemented or benchmarked by this revision  
**Applies to:** `unllm-upgrade` and `brick-miner`  
**November 26, 2026 amendment.** Preserve the first P7 self-maintenance trial after the verified H4 dashboard revision and rollback. Qualify repository-maintenance routing through the ordinary CLI before scoring the H6 corpus comparison. See [§9.1e](#91e-self-maintenance-of-unllm).
**Authority:** Supersedes `UNLLM_CONSOLIDATED_MASTER_PLAN.md` (V4 consolidation) and its three constituent plans as separate active roadmaps. See §11 for source history and V5 decisions. Retains their historical evidence and the live repository instructions. The existing `GROUNDED_CONSTRUCTION_PLAN.md` and `FUTURE_CODING_CAPABILITY_ROADMAP.md` remain related foundations to inspect at H0, not additional merged inputs.

## 0. Implementation direction and reading order

V5 turns the agreed acquisition and operational refinements into requirements of the existing architecture. It adds a concrete upstream source registry, coverage-driven acquisition, multidimensional classification, progressive qualification, dependency-aware provider selection, architectural sketches, independently derived verification oracles, mutation controls, durable project manifests and bounded autonomous execution. The existing H gates remain the sole implementation schedule; §8 maps their evidence to five integration checkpoints. Treat V5 as the planning baseline: subsequent material architectural changes require a recorded implementation failure, measured opportunity or newly established requirement, with a scoped experiment and rollback. Do not freeze known defects or preclude evidence-driven improvements.

This master plan retains the stored-brick hybrid architecture and every applicable admission, backfill, regression and offline requirement of V3. It replaces the underspecified search strategy with an explicit research-informed design, extends the contract and verification system, and begins work on semantic intake in parallel with construction. The interactive, responsive, corpus-aware Specification Builder is now a core user-facing route, drawing program categories and relevant questions from the full qualified catalog while preserving independent intent. No new component should be created if the current code already provides an equivalent, tested implementation.

The five coordinated tracks are **A — acquisition and qualification (brick-miner); B — semantic intake (unllm-upgrade); C — native synthesis and retrieval (unllm-upgrade); D — emission and revision (unllm-upgrade); E — independent evaluation (both repositories, with evaluator isolation)**. The milestone gates in §8 govern integration. A completed research prototype is not permission to activate it; use the controlled experiments in §9. Do not implement all candidate algorithms simultaneously. The first integration target is a small portable stateful subsystem, followed by the system-monitor dashboard and a structurally different application. The 10,000-capability target remains conditional, not a prerequisite for testing. Production category discovery is intended for the complete target-scale catalog; pilot categories are provisional and do not define the product taxonomy.

| Direction | Governing decision |
|---|---|
| Preserve | Authoritative source packages, G1 goal independence, existing report route, picker/port planner, C++ emitter, Tantivy/SQLite/Soufflé, approved offline workflows and evidence discipline |
| Strengthen | Abstract types, formal refinements/effects, mined usage patterns, incremental generation, source maps, bounded search, verification and semantic parsing |
| Operationalize in V5 | Executable source registry and acquisition scheduler; coverage and taxonomy; architectural sketches; goal-derived oracles; dependency-aware construction and durable project manifests (§§4–6) |
| Add core product route | Dynamic Specification Builder: category discovery from the full catalog, conditional questions, editable typed goal draft, approval, Quick/Guided/Expert modes |
| Replace experimentally | Generic best-first composition alone with bidirectional, abstraction-guided, hierarchical search; evaluate against the existing native control before activation |
| New tool pilots | Daikon, CBMC and libFuzzer where applicable; optional LearnLib, Infer, TLC, egg, MLIR, learned ranking, classical planning comparison |
| Transitional model assistance | Preserve the existing authorized hosted fallback chain; append Colibri (Qwen3-Coder-30B-A3B) as the final local LLM category, never as a prerequisite for native construction (§7.0a) |
| Do not add by default | A graph database, a mandatory Petri-net planner, SyPet's Java stack, a second production planner or a mandatory runtime generative LLM |

Dependency additions or replacements are permitted when compatible with the project and demonstrably beneficial. This supersedes blanket reluctance to add a dependency, not the existing approval, reproducibility, license and offline deployment safeguards. Use §10.1 for the decision process. The previous literature review is a research input; the referenced systems have not been benchmarked on unllm, and the current private/local working tree has not been freshly audited. H0 must resolve those limitations. All numbers newly proposed here are experiment settings, not measured performance.

### 0.1 Authority and implementation order

This is one implementation roadmap for both checkouts. Follow each repository's `AGENTS.md`, permissions and workspace rules; retain historical source files and experiment receipts. The detailed specifications in §§3–7 govern implementation; §8 is the only milestone schedule and §9 governs evaluation/promotion. Earlier A0–A4 application and M0–M5 mining schedules are retired as separate work queues (mapping in §11). The native no-LLM target, authorized transitional model assistance, and research comparison arms are deliberately distinct modes. The user-confirmed goal is authoritative regardless of the catalog; the qualified brick package is authoritative for implementation and metadata; the existing report route remains a protected path. Start with H0 and run the eligible semantic-intake, guided UI, mining and native-planning tracks in parallel after their specific prerequisites are met. Preserve and isolate immediate report-grounding defects before activating changes to that path; do not require finishing all report work before investigating general applications.

| Section | Governs |
|---|---|
| §§0–2 | Authority, research hypotheses and baseline evidence |
| §3 | Shared architecture and cross-repository ownership |
| §4 | Source acquisition, contracts, qualification, backfill and search projections |
| §5 | Native synthesis, composition, search scalability and missing logic |
| §6 | Source materialization, lowering, revision and verification |
| §7 | Failure routing, final Colibri fallback, native intake, responsive specification and exact transitional goal/design prompt protocol |
| §§8–10 | Single schedule, evaluation, dependency policy and deliverables |
| §11 | Source traceability and reconciled decisions |

## 1. Purpose and hypothesis

The objective is to construct correct, stateful, multi-component C++ applications from natural-language requests while minimizing runtime model dependence. The proposed change is to make the physical construction plan a deterministic product of search and planning over schemas attached to verified bricks, rather than require a model to write a complete application schema for every request.

A brick remains a stored, reusable implementation, not a prompt or a recipe for regenerating its source. The construction system should preserve that implementation wherever possible. A native C++ emitter should generate only the necessary integration code and supported computational constructs. The emitter must not be expected to infer missing application behavior from arbitrary source fragments.

**Hypothesis:** given a correctly grounded goal, a sufficiently expressive contract vocabulary and a qualified brick catalog, a bounded native planner can select, configure and connect implementations into an independently verifiable application, with less runtime inference and fewer invalid plans than a model-authored physical schema. The hypothesis must be tested; it is not established by the ability to emit C++ or by a large brick count.

A further hypothesis is that a shared semantic vocabulary, lexical index and deductive capability closure can improve candidate recall and reduce planner work relative to labels and schemas alone. Test that claim on a fixed corpus before expanding acquisition.

Retained hypotheses from V3: (a) observed behavioural fingerprints and evidence-qualified mathematical properties improve discrimination between same-signature providers beyond labels and schemas; (b) scoped negative knowledge and counterexample-guided refinement reduce repeated invalid searches; (c) typed program sketches and bounded equality saturation can reduce the cost of discovering useful new compositions. Test each independently against the V2 stack before combining or promoting it. None is a substitute for goal interpretation or independent verification. Mandatory metadata collection and retroactive inventory processing are distinguished from optional experimental reasoning features; absence of a proof must not be silently replaced by a guessed property.

A secondary hypothesis is that mining-time contract extraction and qualification can amortize the cost of semantic interpretation across future uses of the same provider. A model may assist in development and offline qualification, but the deployed construction route must not require an LLM. Existing model-assisted routes remain experimental comparison and transitional controls, not required production dependencies.

V4 adds four falsifiable hypotheses: (d) searching abstract capabilities and refining concrete bindings, together with forward/backward decomposition and conflict reuse, raises verified coverage or lowers search cost at fixed budgets; (e) mining upstream usage patterns, dynamic invariants and protocol evidence increases useful contracts/recipes per unit of qualification effort; (f) dependency-aware early cutoff reduces repeated mining and revision work without stale results; (g) a dedicated compact semantic parser plus compositional contracts improves fresh-English delivery without a runtime LLM. Test these separately, including null results. Add hypothesis (h): a corpus-aware, progressively responsive specification sheet reduces consequential ambiguity and improves verified delivery relative to single-turn natural language and clarification-only intake at acceptable user effort. Measure category discovery and goal fidelity independently of provider coverage and distinguish assisted specification from autonomous interpretation. Do not infer superiority to GPT-4 from fixed-goal performance or improved corpus retrieval.

### 1.1 Measurable programming capability progression

Use these reporting dimensions, not new milestone queues or prerequisites in a strict linear order. All claims require independent fresh tasks and distinguish confirmed-specification, fresh-English, guided and model-assisted inputs. A system may perform well at one level and fail at another. The intended runtime remains CPU-first, offline and non-LLM in the native arm.

| Level | Target and qualifying evidence |
|---|---|
| P1 | Small utilities from structured goals: compile and pass independent normal/boundary/error checks |
| P2 | Unfamiliar combinations of qualified providers: discover a plan without supplied physical sequence, show actual reuse and held-out combination transfer |
| P3 | Conventional CLI and desktop applications: launch, perform specified features, handle errors and shut down |
| P4 | Complex stateful applications: multiple interacting subsystems, event/ownership invariants, sequence and failure recovery checks |
| P5 | Revision of generated applications: preserve unaffected behavior and user code; verified add/change/remove and rollback |
| P6 | Unfamiliar computational logic: synthesize a missing implementation using the supported grammar, without disguised retrieval or a task-name rule; evaluate independent inputs |
| P7 | Externally authored projects: separately qualify source import, build discovery, representation recovery and safe revision; not a claim or prerequisite for the generated-project route |
| P8 | Broad comparison to GPT-3.5/GPT-4-class coding baselines: pinned identifiable models, matched tasks/tools, budgets, test access and acceptance; report failures, user effort and uncertainty |

Report success and wrong-accept rates separately per level and task family, not a single subjective rating. P7 is a later research track only after the generated-project revision path is validated; P8 is an evaluation objective, not a promised outcome or a target earned by corpus size. V5 additionally tests whether curated API-first acquisition improves distinct qualified yield, whether faceted coverage predicts transferable capability gaps, and whether independent specification-derived tests and durable execution improve verified delivery without increased wrong acceptance. §9 defines the controls.

## 2. Starting point and limits of evidence

The earlier plans report the following results. These are historical repository-reported observations, not newly reproduced measurements:

| Evidence | What it supports | Remaining limitation |
|---|---|---|
| Shared-needs catalog expansion: 104 to 127 cards; 100/100 fixed request specifications and 500/500 fixtures passed | Existing implementations and verified provider composition can add useful executable coverage | Does not establish fresh-English interpretation or automatic planning for arbitrary applications |
| Shared-needs ablation: 73 fixed specifications failed before staging, passed after staging and failed when a required provider was removed | Causal evidence for the contribution of selected providers to these fixed compositions | Does not prove the tasks were impossible by other construction methods |
| Cross-file mining fixture: seven standalone consumers and 63 expected answers passed | Selected methods and cross-unit dependency closures can be extracted and reused | Does not establish generic extraction of lifecycle, state and event semantics |
| Four historical requests: restoring operation descriptions yielded 0/8 fresh successes; supplying known working plans built 4/4 | Discovering a valid logical composition is distinct from connecting and emitting a known plan | Native discovery of that plan remains to be demonstrated |
| Lzip: 44 free functions examined, three extracted and planner-qualified; later inventory 73 definitions including 29 methods | Generic extraction and qualification of selected functions | Not automatic discovery of arbitrary contracts |
| GNU Ocrad: 105 free functions examined, two extracted candidates, zero planner-qualified; later inventory 367 definitions | Generic inventory/extraction transferred to another project | Extracted functions are not necessarily useful providers |
| One-brick comparison: mined and independently written implementations each passed 27/27 frozen-client checks; miner process consumed zero model tokens | Functional equivalence on those checks and zero-token miner execution | Shared setup and miner operation were not separately metered; no end-to-end cost or token superiority claim |
| Colibri H001 frozen prompt: three syntactically valid answers; first and third structurally matched, second omitted final field projection and changed a column parameter from integer to string | Syntax and type/obligation fidelity are distinct | No independently compiled or scored H001 result from these probes |
| Colibri H004: distinct count and minimum identified, but aggregation preceded annotation of original quantities | Operation recognition is not execution-order correctness | No independently compiled or scored H004 result from these probes |
| SpiralTile old interpreter schema: unrelated window operations forced into `insert_unique`, most behavior uncovered | A narrow schema can distort interpretation | Not a successful construction |
| SpiralTile unrestricted architecture prompt: plausible layers, binary tree, interfaces and tests; suggested Qt5/X11 and incomplete interfaces | Broader designs can be proposed | External API existence, platform suitability and completeness not established |
| SpiralTile detailed V2 prompt: captured 14 requirements, contradicted desktop/display scope with one tree per desktop, empty component file lists, truncated during tests | Verbose designs and ID coverage do not establish valid state/data flow | No independently verified SpiralTile implementation; compact V3 design prompt remains unscored |

Preserve the existing picker, port planner, report compiler, emitter, miner and qualification routes. The parent plan identifies `src/symbolic/provider_plan.cpp`, the integrated handoff in `experiments/boilerplate/integrated/provider_emit.cpp`, and `experiments/boilerplate/integrated/test-provider-plan.sh` as relevant starting points. Confirm their current interfaces before modifying them. Do not assume the 127-card bundle is the active production catalog or that the existing emitter supports arbitrary C++ application graphs.

Earlier `UNLLM_AGENT_ROADMAP.md` documents SWI-Prolog primitive-provider planning, Soufflé wiring checks, cvc5 scalar synthesis and C++/Qt emitters in the inspected behavior implementation (the corpus storage update documents SQLite packs and calls for locating actual Tantivy indexes). The repository text captured on November 24 also records `docs/UPGRADE_PLAN.md` line 125 proposing that Soufflé precompute compatibility and dependency relations. The user confirms Tantivy and Soufflé are already in the project. This establishes a reason to extend the existing stack, not that every tool is already wired to the current brick path or that the earlier behavior pipeline is still active. Audit the current checkout and integration boundaries in H0. Do not add another graph database, vector database or logic engine as a prerequisite.

The Colibri manual probes used Qwen3-Coder-30B-A3B on the development laptop (RTX 2070 Max-Q, 8 GB VRAM, 16 GB RAM). First H001 run: 2,570 prompt tokens, 52.2 prompt tokens/s, 9.2 generated tokens/s, 49.2 seconds to first token. Repeat: 9.4 generated tokens/s, 0.1 seconds to first token, consistent with prefix reuse. These are exploratory measurements, not evidence of reuse across different requests or a completed program. Preserve exact checkpoints/prompts and outputs; §7.3 governs reproducible comparisons. Historical miner evidence: `brick-miner/RESULTS.md`, `SHARED-NEEDS.md`, `project-input/RESULTS.md`, `one-brick/RESULTS.md`; main project B63 and related report controls must be located and reproduced or isolated at H0.

## 3. Architectural decision

Retain three authoritative representation families, with explicit staged IR lowering inside construction:

1. **Goal:** the user's requested behavior, constraints, ambiguity and observable outcomes. It is capability-independent and does not select brick IDs. Use the shared G1 goal representation in §7.3.
2. **Brick contract:** the versioned, reusable schema attached to one capability/provider. It describes behavior, invocation and integration requirements, not a reconstruction of its C++ implementation.
3. **Construction IR:** the task-specific, validated graph/program that selects and connects real providers, binds parameters and specifies control, state and lifetime. This is the physical schema the native planner should construct deterministically.

A goal may require capabilities that are absent from the catalog. Do not narrow the goal to whatever bricks happen to be retrievable. A contract cannot, by itself, decide when or why its provider should be invoked. A construction IR must contain those decisions.

```text
User request
    |
    v
Grounded initial goal intake (G1; capability-independent)
    |
    v
Interactive Specification Builder (Quick / Guided / Expert)
    |<------ full-catalog category and feature discovery (advisory)
    |<------ dynamic conditional question registry + typed user answers
    |        draft validation, review, approval / admission
    v
Validated capability-independent goal IR
    |
    v
Native decomposition / logical planning (abstract capability IR)
    |<------ Tantivy: lexical/usage search over capability descriptions
    |<------ SQLite: versioned structured contract facts and lookup
    |<------ Soufflé: inferred candidate relations and reachability
    |<------ behavioural fingerprints + evidence-qualified properties
    |<------ scoped negative knowledge (validated constraints only)
    |<------ existing Prolog/native planner + reviewed recipes/sketches
    |<------ abstract types, refinements, mined usage/protocols
    |<------ bidirectional search + subgoal memoization + lazy binding
    |<------ bounded counterexample refinement / pure IR equivalence (experimental)
    v
Deterministic schema compiler
    |        search, bind, compose, resolve dependencies, backtrack
    v
Validated bound construction IR + obligation ledger
    |
    v
Typed integration IR (legal C++ lowering operations only)
    |
    +---------------------------+
    |                           |
    v                           v
Brick materializer          Native C++ emitter
stored implementation       glue + supported new logic
    |                           |
    +-------------+-------------+
                  v
         Integrated source tree
                  |
                  v
     Build, launch, independent verification
                  |
           accept or diagnose
```

The schema compiler is a proposed extension of the native logical planner and physical provider path, not a replacement for the existing C++ emitter. Avoid creating competing planners or catalogs. Reuse the current port planner for connection checks and provider binding where its semantics apply; extend it or add an explicit application-graph lowering layer only when tests demonstrate a need.

| Responsibility | Owner |
|---|---|
| Understand the request and preserve all obligations | Goal interpreter and native validator |
| Elicit and confirm missing intent; render responsive category/feature/question sheet | Specification Builder over the typed goal draft and full-catalog registry; user owns material choices |
| Publish category/feature/decision descriptors and derived discovery views | brick-miner and shared vocabulary registry (§4.12); qualified, versioned projections |
| Discover upstream implementations; extract and qualify contracts | brick-miner, offline |
| Discover likely capabilities from wording | Existing Tantivy retrieval, with a dedicated brick-capability index/view |
| Retrieve exact contracts, ports, effects and provenance | SQLite structured catalog view derived from qualified packages |
| Infer possible compatibility, prerequisite closure and reachable capabilities | Existing Soufflé integration, extended through versioned fact export and rules |
| Find plausible providers | Capability resolver combining lexical, formal and behavioural candidates; no lexical hard gate for exact typed lookup |
| Record reproducible observed behaviour and property evidence | brick-miner qualification and backfill, using independent probes and supported analysis |
| Discover reusable partial structures and equivalent pure expressions | Existing planner and offline recipe learner; optional sketch/e-graph extensions |
| Learn from witnessed failures and proven incompatibilities | Scoped diagnostic ledger and bounded planner refinement, not an unrestricted repair agent |
| Decide what to connect, in which order and under which conditions | Native logical planner/schema compiler |
| Check concrete provider bindings and ports | Existing picker/port planner, extended as required |
| Place source, headers, libraries and dependency closures | Brick materializer |
| Emit calls, adapters, declarations, lifetimes, events and control flow from IR | Existing native emitter, extended as required |
| Test whether the resulting application actually satisfies the request | Independent verifier |

### 3.1 Cross-repository handoff and trust boundaries

One authoritative package and contract schema must serve every projection. `brick-miner` publishes staged immutable generations with source, qualified contracts, observed properties, protocol/usage candidates and evidence; `unllm-upgrade` consumes a compatible manifest and produces capability-gap receipts. Do not make mining depend on the hosted interpreter or the runtime planner's hidden evaluator. Candidate facts may be searchable in development but cannot masquerade as admitted guarantees. Separate production artifacts from the offline acquisition tools (Java/Rust/Python tools may be used offline without becoming deployed runtime dependencies).

The planner operates on abstract, logical and bound IRs, never on raw untrusted prose as executable semantics. The existing physical binding and emitter own final source materialization; an independent verifier owns acceptance. An incremental computation ledger spans stages but does not supersede source ownership or verification. Every task carries an obligation ledger from G1 through lowering, build and tests. A successful stage cannot delete an outstanding obligation.

Brick-miner owns the source registry, inventory, acquisition scheduler, classification, qualification and staged catalog/coverage receipts (§4.13). The main project owns whole-project provider selection and execution, including project-level dependency compatibility (§5.10), canonical project manifests and job state (§6.4). The specification-derived obligation compiler is a verifier-owned route (§6.5a), independent of provider selection and generated code when establishing expected behavior. The construction process receives admitted goals and legitimate public/development constraints; sealed evaluator material stays isolated. A native implementation may share existing storage/IR helpers, but must not allow a candidate to author, delete or weaken its own acceptance criteria.

### 3.2 Acquisition/construction feedback interface

Extend the current shared handoff rather than inventing a second catalog or changing the main checkout from the miner. A versioned capability-gap export contains admitted obligation IDs, requested contract shape, types, state/effect constraints, environment, candidates considered and rejection reasons, catalog digest and a minimal reproducible typed task. Never include hidden tests, expected outputs or reference solutions. Distinguish missing provider from parser, planner or emitter failure; only genuine acquisition needs enter the shared-needs ledger (§4.13).

The miner returns a matching gap ID, provider/candidate IDs, source provenance, qualification status, proposed catalog digest, tests and exact failure reasons: no known source, unsupported extraction, missing adapter, unknown contract, incompatible environment, qualification failure or missing planner/emitter support. It reads the main checkout and published catalog as read-only and stages successors for reviewed activation by the established main-project publication process. Gap closure requires ordinary binding, emission and independent verification, not merely a successful extraction. A model-generated component is separately labeled and quarantined for qualification, never counted as mined source. See §4.4 for the one admission pipeline and H6 for the causal closure/transfer gate.

For supported grouped reports preserve native lowering directly from `requirement.goal`; reuse this route for report/file-conversion subsystems of broader applications. No unnecessary design-model call on an already supported native route. The initial application-goal representation is independent of the catalog; optional model designs remain proposals under §7.0a/§7.3; the native schema compiler owns physical plans.

## 4. Extend the existing brick contract, not the source language

### 4.1 Required package contents

A qualified provider must expose a stable capability ID and provider ID, a versioned contract, a materialization manifest and the stored implementation or pinned library reference. Keep the existing card/component/provider format authoritative. Add an optional versioned contract view and migrate incrementally; do not duplicate authoritative metadata or invalidate legacy providers.

Every newly mined provider, including candidates not yet admitted, must carry a versioned machine-readable contract/annotation record and provenance; only qualified claims enter active inference/search. Every existing provider must be retrospectively processed under the same rules, including the V4 applicable field families (§4.9–4.12 and §5.9). Do not leave the old corpus as a second-class label-only collection. The compact runtime index contains the information needed for search and planning. Full implementation, source closure, licenses and test evidence remain available by digest but need not be read or sent to a model during retrieval. Retrieve implementation only after a candidate binding is selected, except when validation requires it.

A contract needs to describe:

- Semantic capability, input/output roles, aliases and supported parameter domains.
- Concrete C++ types and callable signatures; semantic types, units and representations independently of C++ types.
- Preconditions, postconditions and state transitions in a supported machine-checkable vocabulary; explicitly opaque behavior where not formalized.
- Error semantics, mutable state, effects, resource ownership, initialization, destruction, callback lifetime and thread affinity as relevant.
- Platform, toolkit, language/ABI, build and runtime dependencies, source/header closure and integration method.
- Provenance, license/notice obligations, content hashes, behavioral tests and qualification scope.
- A versioned behavioural fingerprint record: applicable probe domain, observed input/output or state/event traces, harness and environment digests, reproducibility status and references to evidence. Explicitly record not applicable, unavailable or unsafe-to-probe cases.
- Applicable formal property records with precise semantics, scope, preconditions, evidence tier and evidence references. Record unknowns; never promote a sampled property to a universal theorem.
- User-facing category/feature and decision metadata or explicit not-applicable/unknown status, including stable goal-field links, parameter semantics, question references and evidence (§4.12).

- Stable source-registry identity and upstream revision, acquisition method (API adapter, direct extraction, platform adapter, or separately identified synthesis), public symbol/source locators, acquisition receipt and applicable license obligations (§4.13).
- Faceted classification assessment: technical capability path(s), primary counting family, construction role(s), abstraction level, application relevance when evidenced, implementation form, platform/dependency and resource facets, provenance and evidence for membership (§4.12). Reuse existing contract fields for semantic types, effects and qualification rather than storing contradictory copies.

Illustrative contract view (not an existing provider or an approved production format):

```json
{
  "contract_version": 1,
  "capability_id": "system.metric.cpu.sample",
  "provider_id": "example.linux.cpu_sampler",
  "qualification": "candidate",
  "implementation": {
    "mode": "source_module",
    "manifest_ref": "example:cpu_sampler_manifest"
  },
  "environment": {"platform": "linux", "language": "c++20"},
  "instance": {"type": "CpuSampler", "ownership": "unique"},
  "ports": [
    {"id": "sample", "direction": "output", "cpp_type": "double",
     "semantic_type": "cpu.utilization", "unit": "percent"}
  ],
  "invocation": {"kind": "method", "symbol": "CpuSampler::sample"},
  "effects": ["read_system_metrics", "mutate_instance_state"],
  "constraints": {"initialization": "baseline_required", "thread_affinity": "unknown"}
}
```

This example illustrates a stateful CPU sampler, not a complete contract. Actual sampling interval, initialization, missing-data behavior and threading must be established from real implementation evidence. An unknown relevant property must not be treated as safe. Candidate contracts cannot enter the verified runtime search pool.

Do not list every compatible consumer explicitly inside every brick. Index semantic types, contracts and supported connection rules instead; pairwise lists become brittle as the corpus grows. Explicit exceptions remain possible for real compatibility constraints.

V4 adds the following applicable fields to the same package; migrate by versioned schema delta, not by creating a parallel catalog:

| Field family | Required information or explicit status |
|---|---|
| Parametric type scheme | Type variables, constraints/concepts, supported instantiation domain, value category and conversions |
| Refinement/effect contract | Formal predicate IDs and arguments; pre/post-state relation; read/write/allocate/release sets; aliasing, ownership, exceptions and temporal requirements |
| Compact property signature | Family and predicate version, observed true/false/mixed, proof scope, unknown/not applicable, witness references |
| Protocol evidence | State/action/guard/transition IDs, reset assumptions, trace coverage, known invalid transitions and uncertainty |
| Usage-pattern references | Source-linked invocation context, partial-order/guard/lifecycle evidence, candidate recipe or sketch IDs |
| Incremental provenance | Source and transitive dependency digests, configuration, analysis/tool versions, relevant annotations, stage output digests |
| Qualification and proof evidence | Analyzer/probe/test receipts, bounds, assumptions, unsupported cases, verification method, approval and requalification triggers |

Every retained provider/version must be assessed for these fields. Applicable does not mean every brick must have a discovered state machine, a theorem, or a use in a particular upstream application. Explicit `not_applicable`, `unknown`, `unsafe_to_probe` and `pending` are legitimate field outcomes with reasons. Required facts for an advertised integration mode must be qualified before that mode enters the new active planner. New algorithms/tools that have not passed their pilot do not block ordinary legacy use, but the ledger must record which assessment is pending and revisit it when the tool is adopted.

### 4.2 Deterministic schema extraction in brick-miner

Retain `mine-project`, `src/project_scan.cpp`, `src/project_mine.py`, `src/project_check.py`, `src/project_bundle.py` and their existing test infrastructure where active. Extend the existing native Clang scanner and Python orchestration rather than creating an independent C++ parser. Inspect what the scanner already exports first. Use real compilation databases, compiler settings and translation-unit context, not string matching on isolated snippets. Extend supported signatures gradually to structured return values, containers, value objects, explicit mutable receivers, ownership and independently testable modules. Reject inaccessible application state, unsupported macro dependencies, incomplete closure or unresolved ownership unless a verified adapter supplies them. Cache inventories and compiled probes by source, toolchain, compile flags and miner version, and use the bounded execution and incremental ledger of §6.4. Keep logs for crashes, timeouts and rejections; isolate writable paths and deny production credentials and active corpus write access.

| Contract field | Extraction/qualification route |
|---|---|
| Signatures, canonical types, declarations, overloads, access and source locations | Clang AST with real compiler settings |
| Referenced declarations, helper closure, includes and relevant build inputs | AST/reference analysis, compilation metadata and existing closure extraction; verify by standalone build |
| Control flow and conservative effect evidence | AST/CFG analysis and known API summaries; retain unknown calls/effects |
| Ownership, threading and lifetimes | Explicit source annotations, verified library contracts, analysis and targeted tests; do not assume complete inference |
| Semantic capability, units and behavioral intent | Reviewed API mappings, documented behavior, test specifications, naming as candidate evidence; optional offline AI-assisted annotation |
| Preconditions/postconditions | Restricted formal rules, supported analysis, explicit contract and discriminatory tests |

Use deterministic canonical serialization, stable provider identities and content digests. Identical source, toolchain, extraction rules and approved annotations must produce identical contract manifests. Changes in source, build conditions, annotations or contract semantics invalidate or trigger requalification of affected evidence.

Structural extraction alone must never promote a provider to verified semantic status. C++ signatures cannot distinguish a temperature from a utilization measurement, or establish correctness of a hidden algorithm. General inference of arbitrary program semantics is not guaranteed by Clang, symbolic execution or testing.

Offline assistance may propose annotations, not certify them. Record proposal provenance, review and tests. Reject unsupported, ambiguous or unsafe extractions; preserve them in quarantine. Keep the miner executable and runtime resolver independent of model access. Keep source and intermediate bulk data on the configured external corpus drive under existing mount safeguards.

### 4.3 Prefer integration-ready modules over arbitrary snippets

Use the least invasive materialization strategy that preserves behavior and complies with upstream licensing:

- **Invoke:** use an existing library/API or a stored self-contained provider through its verified public interface.
- **Adapt:** use a qualified wrapper to translate a representation, calling convention or lifecycle without changing behavior silently.
- **Compose:** place several providers and generate verified orchestration from the construction IR.
- **Synthesize:** emit a new function from supported native primitives and formal behavior when no adequate provider exists. Quarantine unrestricted development-time model proposals; qualify before activation.

A source fragment with unresolved private state, missing macro context, unverified ABI, inaccessible helper definitions or hidden side effects is not a usable module merely because it looks like useful code. Prefer preserving upstream library boundaries where extraction would be fragile. If a brick is admitted as a source module, copy its complete pinned closure and applicable notices. Do not silently edit it to resolve symbol conflicts; use a verified adaptation or reject the binding.

### 4.4 Unified capability package and derived search representations

Make the qualified provider package the single source of truth. Extend the actual existing card schema (or a versioned companion referenced by its manifest); never maintain four independent descriptions by hand. All published views must share the catalog generation, provider identity, contract digest and vocabulary/rule version. The portable contract can remain JSON or the existing serialization; SQLite is a derived structured index, not a second authority. The existing package format and physical stored source remain intact.

| Artifact/view per brick | Required contents or role | Producer |
|---|---|---|
| Source/module manifest | Pinned implementation, public symbols, closure, build dependencies and licenses | Existing miner extraction/qualification |
| Canonical contract | Capability IDs, typed ports, semantic roles, effects, state/lifetime, constraints, evidence, qualification status | Miner contract extractor and qualifier |
| Lexical document | Capability name, concise behavioral description, aliases, usage paraphrases, disambiguating context, category paths, input/output terms | Deterministic projection of approved annotations into Tantivy |
| Structured rows | IDs, ports, semantic types/units, environment, dependency edges, contract references, evidence status, recipes, fingerprint observations and property claims | Deterministic projection into SQLite |
| Behavioural fingerprint and property evidence | Versioned probe suite, normalized observations, applicable properties, counterexamples, proof or test receipts | Miner qualification and retroactive enrichment; project eligible summaries into SQLite/Tantivy |
| Scoped negative knowledge | Reproducible rejected bindings, counterexamples and justified incompatibility constraints, when attributable to this provider/version | Planner/verifier ledger, reviewed provider-level constraints exported to canonical contracts; no mutation of immutable packages |
| Datalog facts | Qualified provider/capability membership, port types/roles, known effects, dependencies, supported predicates and environment facts | Deterministic export from the same versioned contract |
| Derived relationships | Candidate producers/consumers, subtype closure, known prerequisite closure, compatible recipe candidates and conditional reachability | Soufflé rule evaluation; generation-wide derived view |
| Faceted taxonomy and coverage views | Canonical membership, primary counting family, abstraction/role and implementation form, evidence status, coverage and gap receipts; source registry references | Derived from canonical packages, shared registry and independent evaluation receipts (§§4.12–4.13) |

Generation-wide derived relationships and coverage views need not be physically duplicated in each brick file: attach its stable fact identity and rule/version provenance to the package; derive relations globally from all active packages. New providers automatically participate in relations after the next staged rebuild. Do not attach stale all-pairs compatibility lists. Index every admitted provider, not merely those that happen to be selected on a benchmark. Store full source/test material outside the lexical index; fetch it only after binding or for audit.

#### Shared vocabulary and formal search semantics

Maintain a small versioned semantic registry shared by miner and construction side: stable capability identities; semantic type identities and explicit subtype/equivalence rules; named input/output roles; units, representations and registered conversions; state/effect predicates with defined arity and interpretation; category membership and approved aliases. Support multiple categories and many-to-many relations. A lexical synonym is not automatically a type equivalence or a behavioral guarantee. Category membership is a navigation/ranking hint, not proof of substitutability. Scope, identity, time and units must survive all projections. Model these explicitly when the planner understands them; preserve unknowns otherwise.

Illustrative logical contract fragment, not a production card or real provider:

```json
{
  "capability_id": "system.metric.cpu.utilization",
  "provider_id": "example.cpu_sampler",
  "search": {
    "description": "Sample CPU utilization over an interval",
    "aliases": ["processor load", "CPU usage"],
    "usage_examples": ["Display live processor load", "Collect CPU percentage samples"],
    "categories": ["system.monitoring", "metrics.sampling"]
  },
  "ports": [{"id":"sample","direction":"out","cpp_type":"double",
             "semantic_type":"cpu.utilization","unit":"percent"}],
  "effects": ["read_system_metrics", "mutate_instance_state"],
  "qualification": "candidate"
}
```

This abbreviated candidate would not be published until its timing, invocation, initialization, error policy and applicable lifecycle constraints are verified. Search examples can be proposed by rules, documentation or offline model assistance. Preserve source/review provenance; reject misleading examples (e.g. CPU temperature). A positive semantic assertion must be grounded in actual behavior, not simply text similarity.

#### Mining-time integration (mandatory for all new bricks)

1. Inventory the upstream implementation with the existing Clang scanner, extract structural and dependency facts, record provenance and pin the actual source/build context.
2. Normalize to the existing provider schema plus shared vocabulary. Generate candidate semantic annotations from reviewed API mappings, source documentation and deterministic naming rules where supported; optionally use offline human/model assistance for unresolved meaning. Record explicit unknowns. Never claim arbitrary semantics have been deterministically recovered from source.
3. Produce the complete candidate contract, search descriptions and verified or explicitly unverified field-level evidence. Check semantic IDs, types, units, predicate syntax, callable signatures and package closure. Qualification tests must independently distinguish nearby incorrect meanings and check applicable lifecycle/state behavior.
4. Qualify using the ordinary planner/emitter route and existing miner admission checks. Freeze intended behavior, expected outcomes and known limitations before qualification. Compile an independent consumer outside the upstream project and compare to upstream where meaningful; independently check expected values/properties on ordinary, boundary and invalid cases. Test state sequences, error recovery, independent instances, initialization/destruction and ownership where applicable. Require actual target environment tests for platform-specific claims. Validate selectors, arguments and physical calls. Run a fixed typed task with baseline and staged catalogs under identical conditions, verify that the executable actually uses the provider and passes independent tests, then remove the provider in a disposable staged copy. Distinguish a reopened gap from an alternate valid provider. Reproduce cleanly from pinned inputs and check license/notices before promotion. Attach evidence, source/contract hashes and qualification scope to the package. If a required property is unknown or verification fails, retain the candidate and diagnostics in quarantine; do not export it as a verified provider or positive inference fact.
5. Run the applicable versioned behavioural probe suite and property assessment (§4.7–4.8) during qualification; attach observations, evidence status and digests to the candidate and qualified package. Record not-applicable or unresolved fields with reasons, and quarantine any candidate whose missing evidence is necessary for its claimed contract. Do not execute unknown upstream code outside the approved sandbox. Emit deterministic Tantivy documents, normalized SQLite rows and Soufflé facts from the qualified package. Existing reviewed annotations and immutable package digests are inputs, not generated afresh at runtime. Produce an indexability/round-trip receipt. Record index generation and vocabulary/rule digests.
6. Assemble a staged generation with all active packages and matching derived indexes. Run index integrity, rule and protected regression tests. Hand off to the main project for reviewed atomic activation under the publication policy in §4.5; the miner must not modify the active catalog directly. An interrupted or failed export must never expose mixed catalog/index generations.

No new provider may enter the new active construction search merely because its C++ code was mined. The admission gate requires the complete relevant attached metadata, tested behavior and synchronized projections. Preserve candidate/source archives even when formal qualification is incomplete. No mandatory model access is introduced into miner execution or runtime; manual or model-assisted annotation is an optional offline acquisition cost, not a hidden runtime step.

### 4.5 Retroactive enrichment and migration of the existing corpus (mandatory)

Apply the same package contract, vocabulary and projections to **every existing brick/provider**, including historical report providers, non-row modules, library adapters and existing reviewed recipe packages where relevant. Do not rebuild source code simply to enrich metadata. Do not assume the reviewed 127-card bundle is the entire installed catalog. Inventory the real active generation, all supported legacy generations/locations, aliases and provider versions; distinguish archived historical packages from live ones. Preserve historical snapshots byte-for-byte for regression reproduction. Backfill all retained providers in staged successor generations; archived versions may be processed on demand before reactivation, and must be listed as pending rather than silently counted as complete.

Migration procedure:

- Freeze and hash current source/manifest, record qualification receipts and effective active generation. Export an inventory ledger keyed by provider/version/digest. Account for every item: enriched-and-qualified, structurally enriched pending semantics, legacy-only pending requalification, rejected/quarantined, duplicate/alias or intentionally retired with reason. Distinguish verified capabilities from provider/card counts.
- Reuse existing card fields, signatures, licenses and test evidence when they support the same claim under the new vocabulary. Re-extract missing structural fields from pinned source and compile context; resolve semantic annotations with the same process as new mining. Never invent missing source or infer undocumented behavior from labels. Keep an explicit unresolved-field ledger.
- Preserve existing source hashes, provider IDs, public interfaces and legacy behavior. Version new contract views; if a provider's implementation/contract changes materially, create a new revision and requalify. Do not alter immutable bundles or historical benchmark fixtures. Where original source is missing, retain existing verified legacy behavior only within its previous scope and flag the new-contract gap.
- Retroactively run the same fingerprint and property assessment for every retained provider/version. Reuse existing independent tests only when they establish identical probe semantics and context; otherwise rerun applicable probes in a sandbox. Account for every provider's applicable/unknown/not-applicable fields, failed probes, reproducibility and claim evidence. Keep archived versions immutable and explicitly pending until assessed for reactivation. Do not infer a universal property from historical passing fixtures. Attach evidence to staged successor contracts, preserving original source bytes.
- Build the enriched Tantivy, SQLite and Datalog views incrementally in isolated staging. Reuse unchanged projections by digest; recompute dependent relations when vocabulary, rules or provider claims change. Compare clean rebuild against incremental result. Check duplicate/alias reconciliation, dangling references, qualification filters, counts, hashes and source round-trips.
- Re-run protected report/extraction controls, relevant standalone tests and ordinary planner/emitter qualification for new claims. A legacy success does not establish new semantics, nor does missing new metadata automatically invalidate a previously supported legacy route. Until new qualification passes, such providers must not be used as fully verified facts by the new planner; keep the old pinned route available.
- Report coverage separately for structural fields, semantic fields, fingerprint applicability/coverage, property evidence tiers, lexical documents, structured rows, fact export, qualification and active search admission. Publish counts and unresolved reasons, not a single misleading completion percentage. A provider is migrated for the new route only when its applicable required fields are qualified and all projections pass consistency checks.
- Activate a reviewed enriched catalog generation atomically, with rollback by digest. After first migration, make enrichment/projection automatic on every newly admitted or updated provider; a periodic consistency check or explicit rebuild must detect missing/stale views. No manual per-index editing and no bulk deletion of source or historical receipts.

Completion criterion: 100% of the actual existing inventory accounted for and processed through the enrichment pipeline (including explicit documented gaps); 100% of providers admitted to the new route have complete applicable qualified metadata and matching projections. An unresolved legacy provider must remain visibly pending and unavailable to new formal inference until resolved; do not manufacture annotations to meet a numerical target. The target is full retroactive enrichment, not forced promotion of unqualifiable providers.

### 4.6 Reuse the installed search and logic stack

**Tantivy:** implement or extend a separate capability index/view rather than querying entire source bodies or the Wikipedia corpus. Index fields for exact capability IDs and aliases, descriptions, usage examples, category paths, semantic role/type terms and approved recipe descriptions. Boost exact identifiers and reviewed aliases; benchmark field weighting, tokenization, stemming and paraphrase recall. Keep exact formal IDs in untokenized fields. Candidate retrieval must not turn similarity into a guarantee. Multiple required behaviors should yield separate subgoal queries, not a single long prompt whose strongest words dominate ranking. Provide a stable score/tie-break order and retain matched fields for explanations.

**SQLite:** use normalized keyed tables or equivalent views matching existing schemas. Suggested relations: `provider`, `capability`, `provider_capability`, `port`, `semantic_type`, `type_relation`, `effect`, `dependency`, `environment`, `annotation`, `qualification`, `recipe`, `recipe_requirement`, and `catalog_generation`. Index producer/consumer port type+role, capability ID, dependencies and qualification/environment filters; keep full contracts by digest. Use indexed joins/recursive CTEs for simple lookups and compare their cost against Soufflé. Treat SQLite as a compact catalog projection and persistence layer, not an execution planner. Keep general reference-corpus packs separate from trusted capability facts.

**Soufflé:** audit and extend the existing wiring checker/fact bridge. Export normalized finite facts for all qualified providers, not just text hits. Use stratified, versioned rules to infer exact and declared subtype matches, possible port edges, transitive dependencies, environment-compatible candidates, registered adapters and conservative reachability. Stable relations can be materialized once per catalog generation; task-specific filtering/closure can run on demand. Preserve explicit proof/reason traces or reconstructible supporting fact IDs. Never infer a positive guarantee from absent information or confuse one compatible port with a fully valid provider or application. No unrestricted all-pairs graph or enumeration of all possible compositions; use indexed port types, selective joins and measured caching. Existing Soufflé wiring checks must remain intact.

Illustrative valid-shaped Datalog fragment (proposed signatures; not current production rules):

```prolog
.decl outputPort(p:symbol, port:symbol, t:symbol, unit:symbol)
.decl inputPort(p:symbol, port:symbol, t:symbol, unit:symbol)
.decl qualified(p:symbol)
.decl subtype(child:symbol, parent:symbol)
.decl typeMatch(a:symbol, b:symbol)
.decl candidateEdge(p:symbol, out:symbol, q:symbol, inp:symbol)
typeMatch(t,t) :- outputPort(_,_,t,_).
typeMatch(a,b) :- subtype(a,b).
typeMatch(a,c) :- typeMatch(a,b), subtype(b,c).
candidateEdge(p,o,q,i) :- qualified(p), qualified(q),
    outputPort(p,o,a,u), inputPort(q,i,b,u), typeMatch(a,b).
```

Use explicit unitless IDs rather than conflating unknown units with equal units. The example is intentionally just a conservative type/unit candidate relation; the actual rules must also handle role/identity, scope, effects, environment, ownership and conversions wherever supported. A numeric sample edge is not evidence that CPU temperature can satisfy CPU utilization. Keep required semantic role checks in the binding/planner even when Datalog proposes a generic graph edge. Multi-input providers require all mandatory ports and preconditions; represent AND prerequisites and OR alternative providers, not a single reachability path. Cyclic dependencies without a valid seed or explicit supported event/state semantics must not count as achievable. Validate example rules and actual exported relations with the installed toolchain before adoption.

**Prolog/native planner:** reuse the current goal-directed logical and port planning infrastructure where active. Consume candidate relations from Soufflé and exact lookup from SQLite; choose actual instances, parameter bindings, ordering, branches, state transitions, lifetimes and resource constraints. Soufflé derives possible edges; the planner owns search and whole-plan validity. If SWI-Prolog is only in a legacy route, compare integrating its existing semantics against extending the current native planner; do not create two independent production planners. Reuse cvc5 only where already appropriate or demonstrated necessary for bounded formal subproblems, not to invent missing business semantics. Emitter and verifier retain their existing roles.

### 4.7 Behavioural fingerprints: search observed behaviour, not just descriptions

A fingerprint is a reproducible set of observations about a provider under a declared input domain, fixture and execution context. It is not a cryptographic identity or proof of semantic equivalence. The objective is to distinguish providers with identical signatures or ambiguous names and allow example-driven retrieval when the user supplies examples or the grounded goal entails checkable examples. Never invent expected outputs from a guessed interpretation.

Design small, versioned probe families by semantic signature and contract domain, not a single global test suite. For pure list transformations, include empty/singleton, duplicates, different orderings, boundary values and invalid inputs when permitted. For numeric operations distinguish signedness, rounding, overflow, NaN and tolerance policies where relevant. For stateful modules use operation sequences, initial state, receiver identity, errors, observations and final state; event-driven modules need controlled time, fake resources and trace ordering. Do not run arbitrary GUI, network, filesystem or system-mutating operations to obtain a fingerprint: use approved deterministic harnesses, fixtures, isolated temporary resources or simulated adapters. Pin compiler, platform, relevant configuration, seed and probe/harness digests. Record unsupported or unsafe probes rather than fabricating results.

Example for three providers with the same input/output C++ type; the table is illustrative, not measured catalog evidence:

| Probe input | Sort ascending | Stable deduplicate | Reverse |
|---|---|---|---|
| `[3,1,2,1]` | `[1,1,2,3]` | `[3,1,2]` | `[1,2,1,3]` |
| `[5,2,5]` | `[2,5,5]` | `[5,2]` | `[5,2,5]` |
| `[1,1,1]` | `[1,1,1]` | `[1]` | `[1,1,1]` |
| `[]` | `[]` | `[]` | `[]` |

A proposed companion record (not a production schema):

```json
{
  "provider_id": "example.stable_dedup",
  "contract_digest": "<resolved digest>",
  "probe_suite": "sequence.int.v1",
  "context_digest": "<resolved digest>",
  "observations": [
    {"case_id":"duplicates_unsorted", "input":[3,1,2,1],
     "outcome":{"kind":"return", "value":[3,1,2]},
     "evidence_ref":"<test receipt>"}
  ],
  "properties": [
    {"id":"stable_first_occurrence", "status":"observed",
     "scope":"tested integer sequences", "evidence_ref":"<receipt>"}
  ],
  "reproducibility":"pending"
}
```

Normalize typed values canonically, including representation, units, errors, tolerances and state traces; compare hashes only for exact normalized equality, and preserve raw observations by digest for audit. Do not compare across incompatible probe suites or treat an absence of matching observations as a negative result. Store compact lookup keys such as `(probe_suite, case_id, input_digest, outcome_digest, provider_version)` and query by applicable input/output patterns; use typed comparisons for ranges and tolerance. SQLite holds the searchable index and references; large traces remain attached evidence. Tantivy can index reviewed behaviour descriptors and property names, not huge raw traces. Export only appropriately qualified logical claims to Soufflé; observed examples may be facts about that specific test case, never unconditional guarantees.

Retrieval should union lexical, exact formal and behaviour-based candidates. An observed mismatch may exclude a provider for that exact required case if the domain, context and required semantics agree; observed matches rank or nominate candidates but do not prove correctness for other inputs. Do not dynamically execute the entire corpus at query time. If the goal supplies a new example, use a bounded sandboxed probe of already eligible candidates only when needed, under the shared task budget. Keep execution and testing costs separate from lookup costs.

Use fingerprints also for candidate duplicate discovery, inconsistent semantic annotations and alternate implementations. A collision is a review signal, not authority to merge/remove bricks. Require contract equivalence under declared scope and meaningful additional evidence before declaring substitutes; distinct performance, platform, side effects, error behavior or licensing may justify retaining providers even if observed outputs match. Fingerprint generation, property assessment and projection receipts become part of ordinary mining and §4.5 backfill for all existing providers, not a future optional metadata format.

### 4.8 Evidence-qualified mathematical properties and invariants

Maintain a versioned registry of property predicates with defined domains, arities and interpretation. Properties belong to a capability/provider operation or a declared state transition, not necessarily an entire class or application. Prefer properties whose use changes actual search decisions. Examples:

| Property | Required meaning and qualification scope | Potential planner use |
|---|---|---|
| Purity / determinism | No relevant observable external effects; repeatable output under specified input/context, considered separately | Eligible for expression rewriting or safe memoization only within that scope |
| Idempotence | `f(f(x)) = f(x)` with matching domains or equivalent state transition | Remove redundant application under valid effects/ordering assumptions |
| Associativity / commutativity | Defined binary operator and value domain; error and overflow semantics included | Regroup or reorder when justified |
| Order preservation / stability | Explicit relation, e.g. relative order of retained elements or equal-key ordering | Reject invalid reorderings and select appropriate operations |
| Monotonicity | Specified input and output partial orders | Bound/prune supported numeric or ordered search |
| Invertibility / losslessness | Defined inverse or preserved information and domain | Select reversible adapters; reject lossy conversions when forbidden |
| State invariants / resource constraints | Defined state predicate, ownership, transition and identity scope | Validate candidate sequence and lifecycle |

Separate assertion status from evidence tier. Suggested tiers: `unknown`, `proposed`, `observed` (finite checks), `contract_qualified` (accepted within explicit tested/documented contract scope), `proved` (machine-checked theorem in named semantics), and `refuted` (witness with context). A qualified contract can support ordinary provider binding subject to verification; a rewrite or hard pruning rule that claims universal equivalence requires a justified formal rule or proof under applicable conditions, not merely a passed test. Record assumptions, source/contract digest, evidence references, applicable inputs, exclusions, solver/theory/version if relevant. Preserve conflicts and quarantine or narrow the claim; no generic conversion of `unknown` into `false` or vice versa. An opaque operation remains a valid brick for its qualified public behaviour even if algebraic laws are unknown.

Use Clang/control-flow evidence, documented contracts, restricted symbolic analysis, existing cvc5 and independently specified property tests where they fit. Do not attempt arbitrary automatic theorem proving as a mining admission requirement. In particular, real-number arithmetic proofs do not establish C++ floating-point or signed-overflow equivalence. Use bit-vector or floating-point semantics where required, or restrict to a proved safe domain. Test noncommutative operators, impure calls, aliases, stable vs unstable sorting, overflow, NaN, errors and effects as negative controls. Property annotations must enter the shared registry and be mined/backfilled with explicit evidence; only sound applicable facts drive deductions. Track property coverage and cost by family, not a universal mandatory list of laws.

### 4.9 Specification mining: static, dynamic and protocol evidence

**Objective:** infer useful candidate contracts at acquisition time rather than pay for rediscovery on every construction. The Clang scanner remains the structural source. Extend it with real compile commands, CFG/dataflow, interprocedural summaries for supported calls, source slicing, and conservative alias/escape tracking. Unknown external calls remain opaque; absence of a discovered write is not proof of purity. Do not reimplement a whole C++ compiler or assume analysis is complete for templates, macros, indirect calls or concurrency. Clang dataflow is a framework for writing analyses, not an automatic full ownership proof engine. Compare an optional Infer/Pulse pass only where it can independently detect a class of defects not covered by existing tools.

**Dynamic invariant pilot:** use Daikon on a fixed sample of portable functions and simple classes, with Kvasir if compatible with the pinned compiler/host. The documented C++ instrumentation is less mature than its C support; test templates, optimized/unoptimized builds, exceptions and object values rather than assuming coverage. A fallback is deterministic harness-generated traces from the existing Clang extraction, with a trace-to-Daikon bridge or native predicate evaluation. Use bounded independent input generation, boundary values and seeded reproducible random cases. Capture pre-state, post-state, results, errors and effects in a normalized domain. Every inference is initially observational; use static proof, solver or independent targeted checks to qualify a stronger claim. Example properties such as sortedness, permutation, length preservation or non-null returns must use a declared input domain. A finite sample never establishes universal correctness. Compare native property probes versus Daikon-assisted proposals on the same fixtures and measure annotation effort, valid discoveries, false claims, supported types and wall-clock/peak memory. Do not require Daikon in installed applications.

**Protocol pilot:** use a finite action alphabet derived from actual public methods and parameter partitions. For safely resettable deterministic components, query an isolated harness with sequences of actions and normalized output observations; infer a candidate Mealy-style automaton using LearnLib or a small native reference learner. Begin with a buffer, iterator or controlled mock resource rather than real network or GUI. Provide reset semantics, seed/state, action preconditions and observable error handling; exclude nondeterministic or unresettable cases from this method until modeled. Use held-out sequences, coverage-guided exploration and known invalid transitions to test the learned model. Active learning generally uses approximate equivalence testing; record limits and never assert that the inferred finite-state machine exactly models arbitrary C++ behavior. A tested trace is evidence, not an authorization to omit unknown states. Keep the protocol's guarded transition claims with the provider and use only supported evidence in the planner. LearnLib is an optional offline dependency after comparison to a simpler trace miner.

**Admission:** each analyzer reports success, unsupported, unknown, conflicting evidence or failed harness. Separate proposed properties from proved properties and independently qualified contractual assumptions. An analyzer must never silently override a contradiction. Store witnesses and assumptions by digest; add proven facts through a reviewed successor contract, rerun qualification and regenerate projections. Retain the old version for reproducibility.

### 4.10 Mine usage relationships and partial-order recipes from upstream source

This is a V4 acquisition priority, complementary to Stitch learning from solved tasks. For a selected provider, scan its real callers and associated tests, using Clang resolved symbols rather than name matches. Extract bounded call/data-flow slices around the provider: argument producers, resource construction, guards, exception/error handling, consumers, cleanup and enclosing control scope. Preserve alternative branches and conditional order, not only a flat call list. Record which calls refer to the same instance and which state may escape. A partial order is not a guarantee that every topological ordering is valid; preserve dependencies, effect conflicts and relevant control edges. Evidence from several independent call sites may improve candidate ranking, but frequency does not establish correctness.

Produce candidate artifacts with origin revision/range/hash, license, provider references, abstract role bindings, required prerequisites, a minimal typed IR graph, conditions and observed/tested outcomes. Normalize local names and literals into parameters only when behavior is preserved. Avoid extracting an entire benchmark application and advertising it as a primitive. A pattern must have a reusable contract and independently validated substitutions or transfer. Use real provider IDs or explicit unsupported gaps; no invented APIs. Compile extracted slices with appropriate context and independently test important behavior, including alternative provider substitutions where permitted. Promote only through the existing recipe/sketch admission path (§5.4–5.5). Unqualified patterns stay in a separate development queue; they cannot discharge obligations. If a pattern requires a missing brick, emit a gap request and keep the candidate pending.

Use source-based partial-order API mining literature as a starting point, not as a mandate to adopt a specific historical tool. Compare a simple native call-site extractor to more advanced slicing only if the former misses material context. Evaluate extraction yield, false dependency edges, missing lifecycle/error conditions, time, source license coverage and transfer to held-out tasks. Mine both old and new providers from available, pinned upstream contexts; if a historical source is unavailable, record that limitation and do not invent call-site evidence. This makes a brick contribute both implementation and knowledge of valid usage.

Curated application usage-mining candidates: Kate (editor state, tabs, undo), Dolphin (file navigation and asynchronous operations), Gwenview (image navigation/thumbnails), KSystemStats (metrics), qBittorrent (network jobs/state), VLC (media pipelines), KeePassXC (secure storage/state), OBS Studio (recording/plugin pipelines), Audacity (audio editing), FreeCAD (document/command geometry) and QGIS (spatial data and GUI composition). These are source-registry candidate projects subject to §4.13 review, not mandatory dependencies or permissions to copy code. Prefer independently reusable modules and evidence-backed call/lifecycle patterns; exclude hidden benchmark solutions and hardcoded app-name dispatch. Verify the portability, license and environment of extracted code separately from usage evidence. Feed general architectural structures into §5.5 rather than recreate an upstream application verbatim.

### 4.11 Compact property signatures and layered representations

Use versioned capability-family predicate registries. For each applicable provider record compact masks for observed true/false/mixed, proven or qualified true/false, and applicability/unknown status; attach evidence scope and version. These may be bitsets or packed relational projections, with exact predicate IDs as the authority. Initial development may test 64/128/256 predicate slots per family; do not pad or invent predicates to reach a number. Different probe families or versions are not directly comparable without a validated mapping. Partial signatures must not treat unknown as false, and observed true may rank but cannot alone discharge universal preconditions. Only a relevant refutation or proof-supported contradiction can hard-prune a candidate. Use SQLite indexed predicate postings/bitset operations, Tantivy for discovery and supported qualified facts in Soufflé. Compare with existing full fingerprints at equal candidate budgets. Optional SMT matching of symbolic input/output summaries is appropriate only for a supported theory and exact domains; cap summary size and solver time.

Use three levels of data loading: (1) a small lexical/formal search view (IDs, types, effects, environment, compact properties); (2) a construction view (formal contracts, argument bindings, protocols, dependencies, scopes); (3) full package (source, tests, AST evidence, traces and notices), loaded only for selected candidates or validation. Keep full ASTs out of routine retrieval. Store normalized projections by stable digest. Separate cheap syntax/index filters from expensive semantic analysis, which should largely happen offline. Measure resident memory and I/O independently of planner search. If an index changes, update all affected projections atomically as in §4.5. All new field families and relevant assessment routines above must be applied retroactively under the same policy as new mining.

### 4.12 Corpus-derived program categories and question metadata (mandatory enrichment)

Extend the authoritative package with a reviewed user-facing capability/feature descriptor wherever applicable: plain-language feature name and purpose, search aliases and usage examples, category membership or evidence-backed category suggestions, observable behavior/goal-field links, material user-selectable parameters and units, supported versus requested domains, applicable question IDs/templates and conditions, relevant preference/default policy, and source/evidence references. Distinguish technical integration parameters (provider selection, handle ownership, ABI, etc.) from decisions a user actually needs to make. Many low-level bricks will have no directly meaningful user question; record `not_applicable` with a reason and retain their technical category/role. Do not fabricate a UI question for every function or force an arbitrary program type onto generic computational primitives.

Maintain the versioned program-category and decision registry alongside the existing semantic vocabulary. Build it by aggregating reviewed membership, feature descriptions, usage patterns and applicable recipes/sketches from the **whole** qualified catalog, not a pilot-specific application list. Category membership may be many-to-many; retain parent/child relations, cross-category links, stable IDs, aliases, evidence, visibility, and coverage summaries. Derive counts by distinct capability, not provider copies. Broad shared capabilities are not counted as independent evidence that an entire program category can be built. Category proposals discovered from mining are staged and reviewed; normalize duplicates, avoid unnecessary ultra-specific categories, preserve searchability of long-tail features, and permit a custom category/feature in the draft without adding it to the production taxonomy automatically. No manually maintained parallel index.

| Projection | Added data |
|---|---|
| Canonical package/registry | Versioned feature/category membership, question references, parameter semantics, applicability and evidence |
| Tantivy | User-facing descriptions, category paths, aliases, examples and decision search terms |
| SQLite | Indexed category hierarchy/membership, feature-to-goal links, deduplicated question registry, option domains, dependencies and revisions |
| Soufflé | Supported category membership/closure, feature implications, conditional applicability and conflict candidate facts; no assumption that reachability proves deliverability |
| UI query facade | Compact paged category/feature summaries and applicable questions keyed to active generation and goal digest; load detailed contracts only as needed |

The miner must produce/assess these fields as each new brick is mined, then validate and project them in the same staged generation as the existing source/contract/fingerprint data. Retroactively process every retained existing provider under §4.5 and record applicable, unknown and not-applicable fields plus evidence. Reuse unchanged projections by digest; if a category or question definition changes, invalidate affected derived views and check saved drafts against the new registry rather than silently interpreting old values differently. Question metadata is not a new authority on user intent and cannot weaken qualification. A malformed optional presentation descriptor is quarantined or explicitly marked pending; the underlying provider may remain usable under otherwise qualified routes but cannot advertise an unsupported UI claim. Production guided coverage requires complete migration accounting, synchronized projections and validation of all applicable admitted question descriptors. See §7.1a for runtime use and §9 for evaluation.

#### 4.12.1 Technical taxonomy and multidimensional classification

Maintain two linked, versioned taxonomies: technical capabilities (what an operation does) and user-facing application categories (what a program is for). They are not the same hierarchy. Use the existing shared vocabulary/registry and canonical package metadata, not new competing stores. Initial technical groups are below; they are seed definitions, not an exhaustive production list. Use stable IDs, parent/child links (acyclic for hierarchical relations), cross-links, aliases, migration records and explicit evidence. A provider can support several categories and roles; only one canonical capability identity is counted. A category may have multiple parents. Avoid physically copying implementations into category directories.

| Technical family | Initial subgroups |
|---|---|
| Algorithms, computation and data structures | Arithmetic, logic, conversion, strings/collections, ordering/search, trees, graphs, queues, maps |
| GUI and desktop | Windows, widgets, layouts, input, events, dialogs, notifications, desktop services |
| Mathematics and science | Numerical methods, linear algebra, statistics, geometry, signal processing, simulation |
| Files and storage | Filesystem operations, parsing, databases, serialization, compression, persistence, monitoring |
| Graphics and multimedia | Image transforms, rendering, audio, video, media pipelines |
| Networking | HTTP, TCP/UDP, WebSockets, discovery, transport, service interfaces |
| Application infrastructure and state | Configuration, logging, errors, identity, undo/redo, state transitions, event dispatch |
| System and hardware integration | Processes, CPU/RAM/GPU, power, USB, serial, OS APIs |
| Concurrency and automation | Threads, synchronization, queues, scheduling, cancellation, event triggers |
| Security and cryptography | Hashing, encryption, authentication, certificates, permissions |
| Developer tools | Parsing, build, source generation, diagnostics, tests |
| Document and geographic processing | PDF/document processing, coordinates, projections, spatial data |

Application relevance is many-to-many: for example timers can serve monitoring, automation and multimedia; file navigation can serve editors and file managers. A shared primitive need not have a direct user-facing question. Derive the production category/feature view through §4.12 and §7.1a using all qualified packages and qualified composition evidence. Never claim a category is buildable because of membership alone.

| Facet | Meaning and storage |
|---|---|
| Functional path and primary counting family | One stable capability ID; several category memberships but a single allocation bucket |
| Application relevance | Evidence-backed user-facing categories/features; unknown or not applicable permitted |
| Construction role | Source, transformation, decision, state, event, sink, orchestration; multiple roles allowed |
| Abstraction level | L0–L5 construction knowledge level defined in §4.13.4; not an admission grade |
| Implementation form | Native IR construct, standard/external library adapter, extracted implementation, platform adapter, or separately tracked synthesis/composition |
| Semantic and behavior facets | Existing contract types, units, effects, protocols, refinement/property and fingerprint evidence; query existing fields |
| Environment and resource facets | Target/toolkit/ABI, dependency closure, license, measured resource bounds and qualification scope; unknown distinct from false |

Use deterministic mapping from qualified contracts, source metadata, API namespaces, reviewed category rules and upstream usage evidence. Upstream categories and names are candidate hints, not authoritative behavior. Require explicit evidence and review for ambiguous mappings/new category definitions; allow unknowns instead of forced labels. Category admission must not silently assert a semantic guarantee. Attach membership and facet references to every new/retained provider through §4.4–4.5; native constructs and recipes/sketches receive applicable metadata in their separate registries. Derive SQLite indexes, Tantivy paths/aliases and Soufflé membership/closure facts from the same versioned source. Test category cycles, aliases, conflicting assignments, multiple memberships, missing classifications and reclassification across generations. Retain old versions for reproducibility. Coverage accounting and the scheduler consume these projections, not independently edited spreadsheets.

### 4.13 Acquisition strategy, source registry and coverage priorities

The objective is executable knowledge breadth and verified application coverage, not raw package/function count. Replace the Arch-centered default as a discovery strategy with a curated multi-source policy. Retain the existing official Arch/local routes, approved AUR discovery and source/workspace safeguards. V5 explicitly authorizes investigation of the listed source families as candidate inputs; it does not authorize uncontrolled downloads, builds, installations, crawling, redistribution or production activation. Require source/batch approval under repository policy before acquisition; once an allowlisted pinned batch and resource envelope are approved, the miner can process its eligible entries unattended without requiring approval for every symbol. New projects, material dependency/rights changes or exceeded quotas return for approval. Keep acquisition separate from ordinary native construction and preserve external corpus mount checks before bulk writes.

#### 4.13.1 Discovery hierarchy and initial upstream registry

| Priority | Discovery/acquisition source | Main role |
|---:|---|---|
| 1 | C++ standard library and supported compiler standard-library implementation/documentation | Portable foundational contracts and invocation providers; no copying internals by default |
| 2 | Boost | Categorized reusable C++ libraries, algorithms, types and examples |
| 3 | Qt6 | Desktop GUI, model/view, events, timers, integration examples |
| 4 | vcpkg | Discover specialist C/C++ packages, upstream URLs, versioned ports, dependency/build metadata |
| 5 | Conan Center Index | Recipes, source versions/checksums where supplied, consumer test packages and dependency options |
| 6 | KDE Frameworks | Desktop services and dependency-tiered reusable APIs |
| 7 | Official Arch source packages and approved local inputs | Existing extraction route, real-world portable/system implementations |
| 8 | Debian Sources | Versioned source, packaging and copyright evidence |
| 9 | Curated original upstream applications/repositories | Extractable components and actual usage/architecture evidence |
| 10 | AUR and targeted specialist repositories | Supplemental discovery and gaps under existing approval controls |

This is a preference, not a serial barrier. vcpkg/Conan/Arch/Debian are discovery/acquisition gateways; do not count their mirror copies or recipes as separate capabilities. Resolve a discovered package to its original upstream release or reproducible downstream patched source, preserve the exact patches and build configuration, and deduplicate by upstream identity/revision/content. A registry license does not establish the referenced source's license. No new mandatory package manager or service in the deployed engine; choose the smallest supported acquisition interface (existing package tool, structured recipe parser, pinned archive or checkout). Prefer stable released sources, public headers, upstream docs, tests, examples, manifests and use sites. Inspect actual metadata and resolve hashes rather than inventing versions or URLs. Acquisition endpoints are in §11.1a.

| Domain | Initial upstream candidates (leftmost normally preferred; choose on evidence) |
|---|---|
| Core computation and algorithms | C++ standard library, Boost.Utility, Boost.Algorithm |
| Collections, graphs and trees | STL, Boost.Container, Boost.Graph, Abseil, LEMON |
| Mathematics and scientific computation | Eigen, Boost.Math, GNU GSL, FFTW, OpenBLAS |
| Optimization | NLopt, Ceres Solver, OR-Tools |
| GUI | Qt6, wxWidgets, gtkmm, FLTK |
| Desktop integration | KDE Frameworks (including Solid), native Windows APIs |
| Graphics | Cairo, SDL, Skia, SFML |
| Images | OpenCV, stb, libvips |
| Audio | miniaudio, libsndfile, PortAudio |
| Video | FFmpeg, GStreamer |
| Networking | Boost.Asio, libcurl, Boost.Beast |
| HTTP services | cpp-httplib, Drogon, Crow |
| Storage | SQLite, DuckDB, LMDB |
| Serialization | nlohmann/json, RapidJSON, Protobuf |
| Configuration | toml++, yaml-cpp, Boost.Program_options |
| Compression and archives | zlib, zstd, LZ4, libarchive |
| Text processing | ICU, RE2, PCRE2 |
| Security | libsodium, OpenSSL, Botan |
| Concurrency | STL, Boost, oneTBB |
| System integration | libuv, hwloc, platform-native interfaces |
| Hardware | libusb, hidapi, libserialport |
| Geographic processing | GDAL, PROJ, GEOS |
| Documents | Poppler, PDFium |
| Developer tools | LLVM/Clang, tree-sitter |
| Logging/formatting | spdlog, fmt, Boost.Log |

Candidate sources are not approved install lists, predicted yields, or mandatory runtime dependencies. Start with one compatible provider ecosystem for a family when practical; alternatives are justified by portability, semantics, rights, performance or reliability. Qt is the initial GUI candidate, not a mandatory choice for all apps. Investigate native Windows APIs for Windows output; Linux compilation alone does not qualify Windows behavior. Reuse existing project libraries where compatible. Enforce whole-application dependency selection under §5.10.1.

#### 4.13.2 Three acquisition routes and source approval

- **Public API mining:** qualify documented functions/classes and library invocation adapters with real signatures, source/version and header/library locks, standalone consumer harnesses, declared semantics and independent behavior. A library adapter can count as one distinct qualified capability when actually invoked through the ordinary planner/emitter and all admission checks pass. Do not copy optimized internals when the supported public interface suffices; do not turn every overload, getter, alias or parameter variant into a capability.
- **Direct implementation mining:** retain exact C/C++ source closure and license evidence for portable or platform-specific functions, classes and reusable modules. Use Clang, existing extraction and qualified adaptation. Reject fabricated surrounding state and missing closure. Test extracted source against independent expectations and upstream behavior when applicable.
- **Composition mining:** collect call-site slices, initialization/cleanup, data/control flow, ownership, state and usage patterns from real examples, tests and applications (§4.10). Stage recipes and typed architectural sketches (§5.5); count them separately, not as new primitives. A distinct independently qualified executable provider may count once under the same capability convention.

Collect the source, public headers, build metadata, documentation, tests and example/usage locations where available. Pin artifact digests and document missing information. Upstream tests are valuable evidence and seed harnesses, not substitutes for independent tests or license review. Prefer API mining for breadth provisionally; measure its actual yield against direct extraction before setting any proportions. Composition mining begins in parallel and is measured by transferable sketch/recipe utility, not raw brick count.

Licensing is a hard eligibility condition for the proposed acquisition/use/distribution context, not a ranking score that can be outweighed. Prefer MIT, BSD, Boost, Apache-2.0 and verified public-domain/CC0 sources subject to their conditions; retain notices, attribution, patent/other applicable requirements and SPDX expressions where supported. Evaluate LGPL linking/distribution and relinking obligations, GPL/AGPL compatibility and distribution/network obligations case by case; keep these providers scoped and separate where required, not categorically unusable. Unknown, proprietary or conflicting terms are quarantined pending actual permission and review. Distinguish rights to inspect, locally build, redistribute source/bricks and distribute generated binaries. Record upstream file-level evidence, dependency licenses, modifications, notices and intended distribution policy; check the complete selected dependency closure rather than equating package labels with legal compliance. Expose material application licensing/distribution choices in §7.1a without making unsupported legal guarantees.

#### 4.13.3 Executable source registry and persistent acquisition queue

Maintain a versioned machine-readable source registry in brick-miner, using the existing manifest/SQLite mechanisms. A reviewed manifest is authoritative for source configuration and approval; a transactional job ledger is authoritative for operational state. Indexes and coverage reports are derived. Start with a checked-in seed manifest for the sources in §4.13.1 and the applications in §4.10; populate actual repository/archive URLs, immutable versions/hashes and license evidence before execution. Discover candidate additions from approved registry snapshots and explicit gap requests. Do not crawl arbitrary repositories or execute unreviewed package scripts. A discovery record can remain unresolved and cannot start mining without eligibility. No invented pins or source claims.

| Field group | Required registry or ledger contents |
|---|---|
| Identity and location | Stable source ID, upstream project, discovery gateway and locator, original upstream repository/archive, approved local mirror, release/commit and digest, patch and dependency manifests |
| Acquisition policy | Allowed route(s), source/rights review, approval reference, version/platform scope, bounded network/download/storage/build permissions, sandbox policy |
| Mining scope | Candidate technical families, applicable APIs/files/symbols, docs/test/example paths, excluded private/generated/vendor regions and source closure strategy |
| Qualification | Build/test commands as reviewed data, compiler/ABI/flags, harness/probe versions, coverage evidence and required review, unknowns and blocking reasons |
| Economics | Estimated and actual CPU/wall time, peak memory/disk, downloads, manual review, expected marginal coverage and qualification yield, prior attempts |
| Operational state | Job ID keyed by source/version/route/configuration; prerequisites, work item state, leases/attempts, checkpoint/artifact references, failure class, retry eligibility and backoff |
| Publication | Provider/recipe IDs produced, catalog generation, source/contract/evidence digests, staging receipt and activation status |

Queue states should distinguish discovered, pending approval, approved, fetched, inventoried, filtered/deferred, extracting, characterizing, standalone-qualified, planner/emitter-qualified, staged, promoted, quarantined, failed, cancelled. A state transition requires its evidence; `promoted` refers to the main project's reviewed activation, never automatic mutation of the live catalog by the miner. Support idempotent writes, leases and stale-worker recovery, atomic checkpoint/artifact commits, resumable jobs, deduplication across gateways, bounded retries for transient failures, explicit review for deterministic defects and source/license conflicts, and cancellation. Resume only against compatible inputs and tool/contract versions; otherwise revalidate affected stages via §6.4. Keep the read-only main checkout/staging boundary. Schedule within a global CPU/RAM/disk/download/time budget on the external corpus drive where appropriate; test mount availability, disk reservation, failure recovery and concurrent jobs. Do not launch unbounded build/test processes, install system dependencies or pass production secrets into acquisition sandboxes.

Maintain three streams: **foundational** (fill L0–L3 prerequisites and broad common operations), **demand-driven** (verified missing-capability receipts, not hidden benchmarks), and **exploratory** (underrepresented domains independent of current requests). Assign configurable resource shares with a non-starvation policy, measured on development data. Rank eligible jobs using stable, versioned scores based on expected newly covered obligations/families, reusable prerequisite leverage, novelty, source quality and estimated qualification cost. Initial implementation may use weighted marginal utility per estimated resource cost with a minimum denominator and deterministic tie-breaking; log feature values/weights, predicted and realized utility. Use separate queues for blocked, unclassified and expensive high-value jobs. Uncertain license or incompatible environment is a gate, not a negative score. Re-rank after batches; don't generalize transient failures into permanent rejection. Evaluate against current FIFO/package-order acquisition under equal resources; improve useful verified yield rather than merely number of scans.

#### 4.13.4 Foundational levels, coverage matrix and 10k allocation

| Level | Construction knowledge (not a qualification grade) |
|---|---|
| L0 | Native language/IR constructs: values, types, expressions, functions, branches, loops, recursion where supported |
| L1 | Fundamental operations: strings, collections, math, files, conversions, validation |
| L2 | Algorithms: search, sort, trees, graphs, transforms, numeric methods |
| L3 | Stateful components: timers, queues, histories, caches, connections, events, resources |
| L4 | Subsystems: GUI, storage, graphics, network, devices and services |
| L5 | Parameterized architecture: verified patterns joining subsystems |

Levels describe knowledge and dependency leverage, not a strict linear hierarchy. L0 native constructs and L5 sketches/recipes are tracked separately from the 10k distinct provider-backed capability count. Validate a minimum viable foundation at each vertical slice: reference operations, required semantics, provider or native construct, bindings and executable checks for the admitted task family. Report unimplemented primitives or missing emitter semantics separately; adding libraries cannot fix an absent loop representation. Do not require every L0 construct to be solved before demonstrating a supported L3 subsystem.

| Primary counting family | Provisional 10k planning allocation |
|---|---:|
| Algorithms, computation and data structures | 1400 |
| GUI and desktop | 1400 |
| Mathematics and science | 1000 |
| Files and storage | 1000 |
| Graphics and multimedia | 1000 |
| Networking | 900 |
| Application infrastructure and state | 800 |
| System and hardware integration | 800 |
| Concurrency and automation | 600 |
| Security and cryptography | 400 |
| Developer tools | 400 |
| Document and geographic processing | 300 |
| Total | 10000 |

This is the provisional allocation agreed for planning, not measured library yield or compulsory quotas. Count one stable capability once in its primary family while exposing all other memberships for retrieval. Record alternate providers, recipes, native primitives, candidates and learned/synthesized implementations separately. The target concerns distinct reviewed mined/external-API-backed capabilities; no inflation via wrappers with equivalent behavior, overloads, aliases, parameter variants or rebranding recipes. Rebalance using measured coverage, source-yield and user/application needs; stop if marginal usefulness is poor. Do not trade correctness or breadth for hitting a quota.

The **coverage matrix** is a versioned view over canonical capability IDs, required semantic operations, supported native constructs, recipes/sketches, provider/environment coverage and independent executable receipts. Define required operations and representative combinations for each domain using independently reviewed public development probes; track which prerequisite is absent and whether missing representation, provider, composition, emitter or verifier is the actual bottleneck. Record expected/observed coverage, proof/test scope, last checked catalog/rule/toolchain versions and explicit unknowns. Do not expose hidden acceptance data to the acquisition scheduler.

| Coverage dimension | Evidence required |
|---|---|
| Foundational | Required typed operations and constructs have admitted semantics and verified execution |
| Composition | Ordinary planner discovers valid combinations without supplied sequences |
| Architecture | Qualified reusable sketches transfer to structurally different tasks |
| Application family | Independent full-program behavior, not a sum of component counts |
| Platform | Real supported target/toolkit tests; mock or cross-compile status separate |
| Verification | Applicable oracle/check and coverage of mandatory requirements, not merely build success |

Present distinct capabilities vs allocation, qualification pipeline counts, dependency blockers, supported and unresolved combinations, domain/target evidence and last-tested generation. A category with many operations may still be blocked by a foundational missing operation. Use coverage gaps and actual demonstrated reuse to schedule work, while retaining the exploratory stream. Update incrementally on catalog publication and evaluation receipts, compare clean rebuild against incremental, and preserve historical reports. No separately maintained hand-edited truth for counts.

#### 4.13.5 Acquisition batches and economics

Use ACQ identifiers as job group labels, not milestones or separate work queues (avoid collision with historical B experiment labels). Run approved groups concurrently when resources and dependencies permit. H0/H1 establish inventory and a small qualified vertical slice; H1a/H1b establish qualification throughput and existing-provider backfill; H6 gates every production expansion. Begin composition mining alongside library discovery. No obligation to complete a whole library before advancing another group.

| Batch | Focus and starting sources |
|---|---|
| ACQ0 | Inventory/reclassify current corpus and preserve historical controls |
| ACQ1 | STL/Boost foundational capabilities |
| ACQ2 | Data processing/infrastructure: SQLite, Eigen, JSON, fmt, spdlog |
| ACQ3 | Qt6/KDE desktop capabilities and examples |
| ACQ4 | Networking/concurrency: Asio, Beast, libcurl, STL |
| ACQ5 | Graphics/media: OpenCV, SDL, Cairo, FFmpeg |
| ACQ6 | System/hardware: libuv, hwloc, libusb, native OS interfaces |
| ACQ7 | Specialist domain gaps via approved vcpkg/Conan and other gateways |
| ACQ8 | Architecture/usage mining from curated complete apps (§4.10) |
| ACQ9 | Coverage balancing and genuinely missing capabilities across approved sources |

Run a source-yield pilot before bulk acquisition: sample pinned STL/Boost and another documented library/API family, a portable source extraction project and an application usage-mining source. Choose independent development tasks before scoring; compare identical feasible candidate subsets and report differing eligibility/denominators rather than comparing raw function counts. Measure candidates discovered, callable/extractable, unique semantics, independently qualified providers and new distinct capabilities per worker-hour, peak RAM/disk, downloads, human annotation/review, dependency overhead and verified downstream coverage. Compare API adapters vs direct extraction where equivalent; composition mining is scored separately by validated transfer. Compare scheduler vs current acquisition order, family harness reuse vs isolated builds, and incremental vs clean processing. Predeclare budgets and minimum useful improvement on development data; preserve protected correctness and independent tests. Actual yield determines proportions and batch size, not an invented per-library count. Pilot outcomes can justify revising candidate preferences.

Qualification cost model: for remaining target N and observed distinct-admission yield y (0 < y ≤ 1), expected candidates ≈ N/y; at mean worker-minutes per candidate m, idealized worker-hours ≈ N*m/(60*y); idealized continuous days ≈ worker-hours/(24*w) for w effective workers. Example: 10,000 at 10 min per candidate and 100% yield takes about 1,667 worker-hours, 17.4 continuous days with four ideal workers; at 50% yield about 3,333 worker-hours and 34.7 days. Not a forecast. Measure source-level yield, duplicate rates, shared setup and per-stage costs, CPU/RAM contention, actual utilization, rejected candidates, human bottlenecks, verification and download overhead separately. Use observed ranges, not equal-cost assumptions for scheduling. The existing native target is approximately 16 GB RAM and a 3 GHz-class CPU; benchmark concurrency on the actual machine, avoid swapping and leave capacity for OS and active planner/compiler. Resource limits remain configurable and recorded.

#### 4.13.6 Progressive qualification and acquisition feedback

Extend the existing single admission pipeline (§4.4) rather than introducing a competing qualification scheme. Process cheap inventory, legal/duplicate/relevance/environment filters, structural extraction, semantic characterization, applicable behavioral evidence, standalone qualification, ordinary planner/emitter qualification and reviewed publication in increasing cost order. Share pinned build environments, API-family harness generation, instrumentation, compilation caches and independent test generators; keep per-provider behavior assertions and failure receipts. Expensive analyzers are applied by supported claim/risk and established value; an unavailable proof remains unknown, not silently passed. All mandatory applicable field assessments and ordinary-route qualification still apply. Do not skip independent behavior or promote preliminary stages because of schedule pressure. Keep untrusted builds/probes isolated, bounded and without credentials. Defer expensive or blocked jobs with a reason, not a false acceptance. Re-run necessary checks after version changes, and compare incremental artifacts to clean reproduction.

Use the H2/H4/H5 development probes: the portable SpiralTile tree, undo/redo editor, bounded synchronizer, timed monitor, image utility and HTTP service. Extract portable capabilities independently of their original application names. Do not hard-code a SpiralTile-specific dispatch path or mine the hidden evaluation implementations. Real KDE/Wayland integration requires actual API and environment evidence; a working portable mock is not proof of desktop integration.

The scheduler uses the three streams defined in §4.13.3 (shared gap handoff in §3.2). Existing demand-driven and exploratory selection rules remain:

- **Demand-driven:** prioritize missing capabilities reported by admitted goals and failed construction traces, clustered by equivalent behavior. Estimate reuse across distinct task families and verify that the gap is genuinely a provider gap rather than an interpreter, planner or emitter defect.
- **Exploratory:** inventory diverse packaged libraries and applications independently of known requests, identify reusable functions/modules with high coverage potential, and qualify those that contribute distinct behavior. This prevents the corpus from becoming a collection optimized only for previous failures.

Maintain the existing shared-needs ledger beyond row processing, linked to source-registry jobs and coverage gaps. Record capability descriptions, affected obligations, source candidates, current support, alternatives, cost estimates and qualification status. Avoid optimizing exclusively for frequency in the historical 100 requests.

Before expensive qualification, deduplicate source/closure hashes, canonical signatures and normalized contracts. Behavioural fingerprints nominate duplicates, not prove equivalence; use discriminatory checks and preserve distinctions such as stable order, inclusive bounds, ownership transfer and error policy. Keep legitimate platform or performance alternatives as separate providers of a capability. Report inventory, extracted candidates, standalone-tested, contract-qualified, planner/emitter-qualified and published populations separately. Count only distinct, reviewed, appropriately qualified capabilities toward H6. Never inflate the count with aliases, redundant providers, parameter variants or generated permutations. The historical 5,000-brick target is superseded by the conditional 10,000 distinct verified capability target.

## 5. Deterministic schema compiler

### 5.1 Search is necessary but not sufficient

A search index answers which providers might satisfy a local requirement. It does not decide the overall application architecture. The schema compiler must combine retrieval with constraint-based planning and explicit control/state semantics.

Start with a bounded fragment of the application domain. Define the semantic predicate vocabulary and native decomposition rules needed by the first portable subsystem. Extend only when real tasks require it. Natural-language descriptions are search hints, not executable predicates. Keep type equality distinct from semantic compatibility.

For a grounded goal:

1. Normalize supported obligations and state scopes into machine-readable subgoals. Keep unsupported semantics and ambiguous intent visible.
2. Resolve each subgoal using Tantivy lexical hits and direct exact capability/type/effect lookup in SQLite. Union eligible lexical, formal and applicable behavioural candidates; do not restrict formal producers to the lexical top-k. Use evidence-qualified properties when the goal explicitly requires them; unknown or observational-only claims cannot discharge formal obligations. Apply hard qualification, target/environment, semantic role and parameter filters before selecting a binding. Use stable tie-breaks and retrieve incrementally as new subgoals emerge. Log lexical misses independently of formal misses.
3. Query Soufflé-derived candidate edges and backward prerequisite relations from each required observable output/effect. Search backwards toward available inputs/resources and verified initialization, with forward availability checks as needed. Expand AND prerequisites together, alternative providers separately, and preserve role, scope and instance identity. Use inferred reachability only as a pruning/ranking aid where sound for the supported fragment; unknown reachability is not proof of impossibility. Never add a brick solely because it is lexically similar or shares a C++ type.
4. Build candidate compositions using native decomposition rules, supported computational primitives and versioned reviewed recipes. Unify inputs/outputs and bind concrete values, identities, units and scopes. Never invent a provider, method or adapter.
5. Validate data flow, control flow, state transitions, initialization order, resource lifetime and error behavior. Resolve dependencies transitively and reject incompatible platform/toolkit/ABI requirements. Insert only registered, justified conversion/adaptation operations.
6. Backtrack on an incompatible choice; deduplicate candidate states only when relevant semantics, effects, identities and remaining obligations agree. Use a bounded best-first or similar deterministic search, with a declared stable cost/ranking policy. Prefer verified reuse when equivalent, not merely the maximum number of bricks.
7. Pass the candidate through the existing physical picker/port planner where applicable. Consult scoped negative knowledge and consider typed sketches, bounded counterexample refinement and pure-expression equivalence only under the feature gates in §5.5–5.8. Emit a complete validated IR only if every mandatory obligation has a proposed realization; independent execution must still establish acceptance.
8. Return a structured failure or clarification rather than a fabricated complete plan when the vocabulary, providers, composition rules, budget or evidence is insufficient.

Initial search-budget proposals should be configurable and tuned on development data, not asserted as existing limits. Preserve the report path's current limits. Use one shared application expansion budget and deadline across recursive alternatives, not a fresh budget for each subgoal. For reproducible decisions, use fixed expansion ceilings, versioned scoring and stable ordering; treat wall-clock deadline exhaustion as a separate outcome that may depend on hardware/load. Record all candidate and rejection traces, with compact summaries for normal use.

Do not initially attempt unbounded synthesis or general theorem proving. Begin with finite typed search and explicit rules. Introduce a constraint solver only for demonstrated constraint complexity; it will not supply missing semantics or design choices automatically.

### 5.2 Construction IR

Use an incrementally versioned typed graph/program compatible with existing planner outputs. The IR should contain instances, provider bindings, typed values, data/control edges, event handlers, state/resource ownership, initialization/shutdown steps, build requirements and obligation references. Represent loops, branches and event cycles explicitly rather than assuming a topologically sortable graph models every application.

Example (illustrative pseudocode IR; symbolic IDs must resolve in the real catalog):

```text
instances:
  cpu:     verified CPU sampler provider
  ram:     verified RAM sampler provider
  history: two independently owned bounded sample series
  ui:      verified graph/window provider
  timer:   verified periodic event provider
initialize:
  establish CPU sampling baseline
  construct GUI and series with valid ownership
  connect timer handler; start timer after setup
on timer.tick:
  cpu_result = invoke cpu.sample()
  ram_result = invoke ram.sample()
  if cpu_result.valid: append to CPU series and update CPU graph
  if ram_result.valid: append to RAM series and update RAM graph
  handle invalid samples under admitted goal/error policy
shutdown:
  cancel timer before destroying its consumers
obligations:
  map each requested metric, update behavior and UI constraint to nodes and tests
```

This example omits exact APIs intentionally. The real IR may contain only declared operations with verified symbol bindings and supported semantics. A sample cadence, bounded history and error policy must be stated by the goal or recorded as admissible defaults; do not silently change mandatory behavior. Validate IR before materialization. No raw model-authored C++ is accepted as a verified construction node.

### 5.3 What determinism means

For identical admitted goal, catalog/recipe hashes, target environment, planner rules and search expansion budget, the native planner should generate an identical canonical construction IR or identical semantic diagnostic, provided an external time limit does not interrupt execution. The materializer/emitter should generate identical normalized source trees for the same IR and pinned inputs. Build binaries need not be byte-identical until toolchain-level reproducibility is independently established.

This claim does not imply that a model's goal interpretation is deterministic, that a valid plan always exists, or that any deterministic plan is correct. Test goal interpretation and physical construction separately.

### 5.4 Searchable recipes and explainable discovery

Index reviewed, parameterized compositions as recipes with their own capability contract, required inputs/effects, internal provider/primitive references, state constraints, expansion semantics, test evidence and versioned dependencies. Export their descriptions to Tantivy, exact requirements to SQLite and supported facts to Soufflé. Treat recipes as expandable candidate providers, not task-name dispatch or opaque stored answers. Reuse the existing offline recipe discovery direction and require fresh transfer evidence before promotion. Invalidate or requalify recipes when a constituent contract changes. Prevent recursive expansion cycles and charge expansion against the same task budget.

For each search, retain a trace: grounded obligation ID, query fields/terms, matching formal IDs, eligible candidates, inferred prerequisite path and supporting facts, rejected candidates and reasons, selected provider versions, planner backtracks and unresolved goals. Expose a concise explanation of why a provider or recipe was selected. Separate a missing alias, missing semantic type mapping, absent provider, incomplete contract, inference limitation, incompatible binding and planner budget exhaustion. Send the appropriate evidence to the miner or planner maintainer rather than treating every miss as a demand to mine more C++.

### 5.5 Typed program sketches: reusable partial structures

Extend the existing parameterized recipe format rather than introducing a second competing programming language. A recipe expands to known operations; a sketch is a partial typed IR with holes for providers, expressions or subplans and declared constraints on their bindings. A sketch is not a complete application, a prompt, or an exemption from verification. It is a candidate decomposition that reduces search while preserving all outstanding goals.

```text
periodic_observation_sketch:
  resource: owned State<T>
  initialize: [INITIALIZER -> State<T>]
  on [EVENT_SOURCE]:
      x = [DATA_PROVIDER](resource)
      if [VALIDITY_PREDICATE](x):
          y = [TRANSFORMATION](x)
          [CONSUMER](y)
      else: [ERROR_POLICY](x)
  shutdown: [CANCEL_EVENT]; [CLEANUP]
```

The real representation must define type variables, semantic roles, data/control edges, required effects, ownership, scope, error contracts, hole cardinality, allowed binding kinds and obligation mappings. Bind types and roles jointly; choose a complete lifecycle, not just matching individual ports. Use normal planner validation after expansion. Index eligible sketches by required observable effects, structural shape, inputs and outputs; add summaries to Tantivy/SQLite and conservative fact projections to Soufflé. Do not hardcode application names or benchmark solutions. Preserve the original goal and permit a primitive-only alternative when no sketch fits. Unfilled mandatory holes are diagnosed, not emitted as stubs.

Author a few domain-independent sketches initially (map/filter/reduce, resource lifecycle, event/observer, bounded state update) only after the baseline can express their semantics. Discover additional sketches offline from multiple independently verified plans using existing recipe-learning work and typed anti-unification where feasible: abstract shared structure, preserve necessary conditions, vary roles and values, and review new claims before admission. Require held-out transfer across distinct families, not merely paraphrases. Version all dependencies; reject recursive sketch expansions and charge all alternatives to the shared search budget.

#### 5.5.1 Architectural sketch families

Extend the same typed partial IR and recipe registry to L5 architectural patterns. Retrieve applicable high-level structures early by goal effects, event/state model, resource ownership and platform constraints; they are alternatives to primitive decomposition, not mandatory templates. A sketch declares typed holes, input/output roles, scope/identity, state/ownership, dependency and control/data edges, initialization and teardown, error paths, invariants and obligation mappings. Each hole can bind to a qualified provider, expandable sketch/recipe or supported native subplan. Record cardinality, shared type variables and constraints. Expand to ordinary IR and run the same validation. Do not treat a pattern name or a matched shape as proof; if a sketch does not fit, retain native search alternatives within the common budget.

| Pattern | Required structure/evidence examples |
|---|---|
| Producer–consumer | Typed producer/queue/consumer, bounded capacity, backpressure, concurrency, cancellation, shutdown |
| Observer / publish–subscribe | Event source, subscriptions, ordering, listener lifetime, unsubscription, failure policy |
| State machine | State identity, transitions, guard conditions, invariants and invalid events |
| Model–view–controller | Data ownership, model transitions, UI notification, event dispatch and thread affinity |
| Pipeline | Stage roles, typed data flow, ordering, error propagation and termination |
| Worker pool | Task queue, thread budget, cancellation, completion, exception handling and join |
| Repository | Persistence contract, identity, transactions, error/consistency policy |
| Command | Action and inverse/snapshot semantics, undo/redo validity, history policy |
| Adapter / strategy | Explicit interface, semantic compatibility, conversion or interchangeable behavior and selection policy |
| Resource lifecycle | Acquiring resource, initialization, guarded use, cleanup on normal/error paths |

Mine candidate patterns from real usage slices and accepted plans; generalize only with evidence of common structure across independently useful tasks, not name matching. Qualify each by expansion equivalence to its IR, meaningful negative controls, and independent transfer in at least two structurally distinct contexts before broad activation. Test a mismatched ownership/cancellation policy and an unfilled mandatory hole; neither can be accepted. Separately record proposed, qualified and used patterns; no counting toward 10k. H4a owns the initial architectural-sketch pilot, while source discovery can occur earlier.

### 5.6 Scoped negative knowledge and failed-search reuse

Keep a native diagnostic/constraint ledger backed by SQLite rather than a second database. Record the provider/contract/source digests, normalized subgoal and relevant plan context, environment, planner/vocabulary/rule versions, failure classification, witness, derivation and expiration/invalidation conditions. Separate:

- **Proved incompatibility:** a formal constraint violation for precisely defined bindings, domain and context. May prune exactly the covered search states after review or deterministic verification.
- **Reproduced counterexample:** an independently established failure for a particular input/trace and implementation. May reject a candidate that must satisfy that case; generalize only via justified reasoning.
- **Transient or unexplained failure:** build environment error, timeout, missing package, test harness defect, flaky test, unsupported semantics or search exhaustion. Diagnostic or bounded scheduling hint only; never a proof of impossibility.

Example: an adapter that truncates floating-point values is incompatible with a contract requiring exact fractional preservation, under its documented conversion semantics; this does not forbid the adapter in an integer-only application. A failed composition in one GUI thread context does not rule out a separately verified worker-thread design. Do not poison every use of two providers merely because one plan failed. Use explicit absence/unknown states and never derive negation from incomplete metadata.

Record and reuse canonical rejected partial bindings within each run. Persist only eligible evidence-backed entries across runs; key them by the relevant manifest, rules, goal constraints and environment, invalidate affected entries when any changes, and re-evaluate on rollback. Provider-intrinsic constraints discovered through failures may become reviewed, versioned additions to the relevant brick contract through the miner qualification path; task-specific failures remain separate ledger entries referenced by identity, not universal annotations attached to unrelated bricks. Export only sound scoped rules to Soufflé, and test exact-match invalidation and near-miss contexts. Compare memory on/off with identical goals, budgets and cold/warm cache policies; avoid leaking held-out evaluator information into future runs. An exhausted search remains inconclusive.

### 5.7 Counterexample-guided construction (CEGIS-style)

For supported bounded synthesis problems, use the existing native planner and cvc5 integration to refine candidate generation with checkable counterexamples. General application verification is not automatically reducible to a solver; use a restricted typed fragment initially (pure scalar/list expressions or small state transitions with explicit finite or supported formal semantics). Verify what the current cvc5 integration actually supports. If no suitable formal oracle exists, use independently specified development fixtures as empirical counterexamples and call the route test-guided search, not a universal correctness proof.

```text
admitted goal + initial constraints
  -> deterministic candidate search
  -> type/effect/lifetime checks
  -> supported solver or independent development verifier
  -> pass under stated proof/test scope OR counterexample
  -> validate witness; add justified constraint; replan
  -> stop on proof, qualified test acceptance, unsupported/unknown,
     or shared expansion/time/memory limit
```

Preserve the original mandatory obligations throughout. A counterexample must actually distinguish the proposed result from the specification; validate it before using it. Do not let a model choose a new desired outcome to fit the candidate. If cvc5 proves equivalence in an abstract theory, verify the lowering assumptions and relevant concrete C++ execution semantics separately. Solver `unknown`, unsupported theories, timeouts and exhausted candidates do not count as proofs or impossibility. Track constraint provenance, stable witness ordering, iterations, resource cost and failure reason. Use fixed seeds and bounded budgets; canonicalize witnesses where possible and record nondeterminism or interruptions explicitly. Never invoke external model repair in the deterministic arm.

Separate development/training counterexamples (permitted to refine search) from sealed final acceptance tests (never supplied to the planner during a scored run). Within a user-authorized non-benchmark repair loop, only user-provided or legitimately available verifier counterexamples may refine the candidate, and the repaired delivery must still face independent withheld checks where available. Report first clean acceptance and deterministic repair separately. Persist eligible witnesses through §5.6, not unreviewed generalizations. Prototype one vertical slice with a known wrong-but-type-correct candidate and a valid alternative that search discovers after refinement. Prove benefit at equal total search/solver/test budgets before promotion.

### 5.8 E-graphs and equality saturation (later, optional)

Investigate equivalence-class search after ordinary native composition works. An e-graph represents alternative expressions in a compact shared structure; equality saturation applies justified rewrites and extraction chooses an eligible expression according to an explicit cost model. This can reduce redundant exploration and expose alternative brick compositions. It is not an alternative to the capability graph, a general architecture generator, or a proof engine for arbitrary side-effecting C++ programs.

Begin with a small pure typed expression IR with precisely defined arithmetic or collection semantics. Example: `x+x` and `2*x` may be equivalent for pure mathematical integers or a specified bounded C++ integer domain with representable intermediate values. Do not assume equivalence for arbitrary C++ overloaded operators, floating-point exceptions, signed overflow, side-effecting evaluation or shifts. Each rewrite requires a versioned rule ID, applicability predicate, evidence/proof, type/domain assumptions and tests. Use the formal properties from §4.8 only when their scope justifies the rewrite. Treat opaque calls, aliasing, I/O, mutable state, event ordering and external resource lifetimes as non-rewritable unless a later dedicated formal model establishes safety.

Compare existing native canonicalization and bounded rewrite search first. Consider an e-graph library such as egg only if measured search redundancy justifies the integration and language/toolchain cost; do not mandate a Rust runtime dependency or install new tools without approval. If an approved library is used, pin versions, provide a deterministic bridge to the existing C++ IR and emitter, and keep it optional. Use capped nodes/e-classes, iterations, time and memory; stop on exhaustion and extract only validated expressions. Cost extraction should consider available qualified providers, integration cost, execution cost and deterministic tie-breaking; the cheapest expression is not automatically the best application plan. Re-run existing type/effect/obligation validation, relevant proofs and independent tests after extraction. Report rewrite receipts, saturation growth, alternative coverage, cost improvements and regressions versus the native baseline. Keep general stateful rewriting out of scope until independently justified.

### 5.9 Refinement types, effect summaries and contract entailment

**Design choice:** a small decidable, versioned predicate vocabulary in the native IR, not a second general-purpose programming language. A refinement consists of a base type, role/unit, logical domain and predicate over values or explicitly modeled state. For example, `Collection<T>` with `sorted(order, value)` and `permutation(input, value)` is distinct from a bare collection. The `binary_search` precondition may require the same order and comparator used by the sort; `sorted` alone is insufficient. Treat signedness, overflow, NaN, precision, ownership, nullability and representation as relevant conditions. Never equate C++ nominal equality with semantic equality. Use parameterized types with constraints rather than a distinct brick for every template specialization.

Begin with equality, type/role/unit constraints, range and finite enums, identity and ownership facts, selected sequence predicates and finite protocol transitions. Use explicit effect summaries and frame conditions: what may be read/written, created/destroyed, transferred/borrowed, or left unchanged. A postcondition uses a new state with the correct version/identity, not a global monotonically accumulated fact. A guarantee about one buffer cannot satisfy an assumption about another. Define read/write conflicts, invalidation on mutation, exceptions, failure-state guarantees, aliasing and event/callback lifetime in the supported fragment. Initially reject unknown state/effect relationships where they are necessary for an obligation. In particular, do not use monotonic Datalog inference as the sole model of mutable state.

Implement contract checks using native typed matching for simple facts, Soufflé for qualified finite relational consequences and cvc5 for bounded, explicitly modeled logical implication or expression synthesis. For a call under context `C`, prove `C => Pre` by checking whether `C AND NOT Pre` is unsatisfiable in the encoded theory. A satisfiable answer provides a possible violation; unknown/timeouts cannot discharge the obligation. Apply the postcondition and frame to the correct successor state, accounting for failure/exception paths. Solver results are conditional on faithful encoding and qualified provider assumptions. Use bit-vector arithmetic for fixed-width integer semantics when appropriate; mathematical-real proofs are not proofs about machine floating point. If a runtime check is allowed by the goal, it can establish a guarded precondition with an explicit error branch; it cannot silently change required semantics. Maintain evidence level and proof/solver receipt in the obligation ledger.

**Acceptance slice:** sort and search with order/comparator identity, same C++ type/different unit, two independent mutable instances, a borrowed object that outlives/does not outlive a consumer, and an effectful provider that invalidates a previously true predicate. Compare against the current schema-only route with identical providers and evaluator. Demonstrate actual precondition discharge or correct refusal, including solver unknown and contradictory contracts. Inspired by Synquid and Cobalt; neither original implementation is needed to enforce these rules in C++.

### 5.10 Hybrid composition algorithm: bidirectional and hierarchical

Use a single native planner interface and one authoritative IR. Start with the existing bounded best-first/port planner as control. The following is the proposed Cobalt/Duet-inspired experimental replacement of its *logical search strategy*, not another sequential planner. Reuse SWI-Prolog where it actually implements equivalent logic; decide via measured comparison, not language preference. cvc5 handles supported subproblems; it is not a global oracle for program intent.

A search state contains normalized remaining obligations, available typed values/resources and identities, abstract state predicates and effects, partial IR, bound parameters, environment/dependency constraints, cost and evidence references. Start with goal-directed backward search for required outputs or effects, and forward search from supplied inputs and legally initialized resources. An AND node represents all prerequisites; OR nodes represent alternative capabilities/providers. Use a shared expansion/time/memory budget. Alternate backward and forward work according to deterministic priority (fewest eligible alternatives, unresolved obligations, cost and stable tie-breaks); do not independently restart a full search for each subgoal. Where backward preconditions meet forward guarantees, attempt unification and entailment with compatible state/identity. A backward approximation may rank candidates but not assert feasibility. A path through a type graph alone is not sufficient.

Prefer an independently qualified recipe or sketch that covers the subgoal, then direct abstract capability and primitive decomposition. Preserve a primitive-only branch and a fair widening policy so recipe ranking cannot permanently exclude valid solutions. Use top-down decomposition to identify typed holes and local constraints, and bottom-up bounded enumeration of supported primitives and provider calls for holes that cannot be directly bound. Retain only typed, effect-safe fragments within scope; for pure computations an observational signature can group alternatives for search, but include distinguishing examples/refinement or reintroduce candidates before drawing a completeness conclusion. Connect subproblems only under verified interfaces and shared-resource constraints. Decomposition is not independent when scopes, aliasing or state couple the subgoals; keep those constraints in the parent and recheck globally.

Concrete algorithm outline (not existing code):

```text
plan(goal, generation, environment, budget):
    normalize goal; construct obligation and available-resource state
    initialize deterministic work queues, memo, conflict ledger
    while shared budget remains and queues are nonempty:
        choose next partial state and unresolved obligation
        try qualified cached recipe/sketch or direct abstract operation
        retrieve candidate family/port/effect relations on demand
        add all mandatory prerequisites, propagate formal constraints
        grow a forward fragment from available values if necessary
        meet forward guarantees and backward assumptions; unify identities
        specialize types and bind concrete providers only as required
        reject proved contradictions; record scoped conflict or witness
        if an abstract candidate is spurious, refine relevant abstraction
        if every obligation is bound, validate whole IR and physical plan
        if valid, return canonical IR and obligation/evidence receipt
        otherwise backtrack or progressively widen within the same budget
    return classified gap / unsupported / exhausted diagnostic
```

For an unsatisfiable binding, learn a scoped conflict over the necessary assumptions, rather than simply blacklist the entire provider. Use validated unsatisfiable cores when supported and check their applicability to the current context; an opaque analyzer failure, timeout or observed mismatch is not a universal conflict. Limit clause count, size and retention. Persist only evidence-backed constraints as §5.6 specifies. Test near-miss contexts where the same provider is valid. The native planner remains responsible for whole-program control flow and effect checks even when a solver proposes a fragment.

#### 5.10.1 Whole-application dependency-aware provider selection

Select providers against the entire project's dependency closure, not just local call compatibility. Hard-filter incompatible target/toolchain, ABI, toolkit/event-loop, license/distribution policy, version constraints, security policy, required semantics and explicit user restrictions. Treat missing evidence as unknown, not compatible. Maintain the dependency set, version bounds and global resource/effect constraints in planner state; two partial plans with materially different closures cannot be blindly deduplicated. Account for transitive and runtime dependencies, optional features, shared libraries, static linkage, plugin requirements, build options and conflicts. Use existing native/solver mechanisms where justified; do not introduce a second package resolver without measured need.

When correctness and other mandatory constraints are satisfied, rank using marginal project-wide cost: supported native constructs and STL, already selected libraries, qualified standalone providers, and new libraries are useful preferences, not absolute rules. A mature external implementation may be more reliable than novel synthesis; do not sacrifice verified behavior for fewer packages. Prefer a coherent toolkit and reuse of existing compatible dependencies; penalize unjustified additional build/runtime footprint, binary size, integration and redistribution burden. Pin selection and tie-break policy, use abstract binding until concrete dependency choices matter, and backtrack if a later binding conflicts. No silent downloads during ordinary construction. Missing locally available dependencies return a typed environment gap and, when appropriate, an explicit acquisition approval path. Emit a reproducible dependency lock, source/materialization manifest and applicable notices through §6.4.1.

Test equivalent providers with different closure costs, shared dependencies across subgoals, incompatible ABI/versions or GUI frameworks, license policy changes, and a case where a new dependency is the only correct choice. Measure distinct and transitive dependencies, build time/size, correctness and search cost with policy enabled/disabled; never count dependency reduction as a win if required behavior is lost.

### 5.11 Abstract types, lazy provider binding and refinement

Use TYGAR-style finite abstractions over polymorphic signatures and SYNGAR-style abstract behavioral classes to delay choices. A capability such as `collection.map<T,U>` or `ordered_collection<T,Comparator>` represents a constrained family. Use actual Clang-resolved canonical types, qualifiers, references, concepts and supported substitution rules at concrete binding. C++ overload resolution, templates, specialization, dependent types and implicit conversions are more complex than the Haskell systems evaluated in TYGAR; start with explicit approved generic families and compile each concrete instantiation. Avoid recursively enumerating all possible container nesting and type arguments. Bound type depth and candidate substitutions; record unsupported instantiation separately from impossibility. Reject unsupported operations or use an existing verified concrete provider. A concrete provider can have additional environment/cost/effect constraints; do not treat all providers of a capability as interchangeable.

Use an abstract graph that overapproximates possible connections for a declared finite fragment; if abstraction soundness is not established, use it for ranking rather than exclusion. Bind a concrete provider after relevant semantic and type requirements are known, and refine abstract states only when a concrete type or behavioral distinction matters. On an ill-typed candidate derive a distinguishing constraint (e.g., incompatible element type or comparator identity), update the abstraction locally, and retry within shared limits. CEGAR differs from CEGIS: the former refines an abstraction that admits spurious candidates; the latter adds a valid counterexample to a candidate synthesis specification. Both may be useful but must have separate traces and ablations. Use existing cvc5 for justified theory checks; do not implement every abstraction/refinement system at once.

Maintain abstract and concrete candidate sets, evidence of removed alternatives, refinement count and time. Compare against direct concrete enumeration on small exhaustive controls and realistic nested generic/provider families. Require preservation of correct alternatives or an explicit incomplete-search diagnostic. An optimization cannot turn unknown/exhausted into impossible. Keep SyPet-style Petri-net reachability as an optional alternative search implementation only if profiling exposes a specific resource/sequence weakness. No mandatory Petri-net layer or Java runtime.

### 5.12 Explicit complexity management and scalable retrieval

Storage scale is not composition scale. The search space may grow exponentially with branching and depth even when SQLite lookup is cheap. The following are required design principles for the new route:

- **Progressive widening:** use small deterministic candidate batches (e.g. 8, 16, 32 and 64 per subgoal for a development experiment), prioritizing exact formal IDs, qualified types/effects and reusable recipes. Count eligible lexical, exact and inferred hits separately; lexical top-k must not exclude exact formal producers. Widen when narrow choices exhaust or fail, respecting the global budget and fair scheduling. A cap is not proof that no provider exists. Pin ranks and ties, report truncated lists and alternatives missed.
- **Lazy expansion:** fetch dependency closures, protocols, full source and expensive proofs only when a candidate needs them. Use selective indexed joins and avoid computing the full producer-by-consumer matrix. Stable type/family relations may be materialized by generation; query-dependent candidate edges should be generated for the active goal. Bound fact count and intermediate relations, including recursive queries and recipe expansion.
- **Subproblem memoization:** key by canonical goal/IR fragment, relevant available values/state/identity/effects, remaining constraints, environment, catalog/rule/recipe digests and search policy. Cache independently validated compositional results; replay with rechecking and alpha-renaming only when context is equivalent. Cache proved impossibility only for the precise finite supported space and assumptions. Do not reuse timeout/exhaustion as impossibility. Distinguish cold and warm search. Use bounded LRU or measured alternative, not unbounded storage. A later catalog may introduce better solutions; invalidate or re-rank accordingly.
- **Canonicalization and dominance:** deduplicate only semantically equivalent states including state versions, resource identity and outstanding obligations. Rank by achievable coverage, cost and deterministic preference, not raw brick count. A cheaper partial plan cannot dominate another if it loses a necessary guarantee. Restrict equivalence rewrites as §5.8 states. Keep speculative signatures separate from proofs.
- **Budget accounting:** allocate one shared per-task budget for expansions, solver calls/time, relation tuples, memory, compilation attempts and recipe/sketch depth. Every branch/refinement is charged; report whether limit is time, memory or search. Permit configurable multi-hour offline runs with checkpoints and no uncontrolled loops, but enforce progress and memory caps. Save canonical frontier/memo with generation and rule digests; resume only if compatible, otherwise restart with explicit reason. Fixed expansion budgets aid determinism; wall time and parallel completion order cannot establish canonical equivalence by themselves.

**Soufflé implementation:** audit rule modes and profile first. Test magic-set transformation (query specialization) for suitable relations, compiled versus interpreted execution, task-specific demand facts, indexed joins, conservative stable closures, and incremental generation invalidation. Magic-set support depends on rule constructs and installed version; inspect negation, aggregation, functors and recursion and verify result equivalence. For small fixtures compare against independent exhaustive/native relations, including multi-input AND, cycles, unknown effects and subtype direction. If direct SQLite/native logic is faster at equal soundness, use it for that operation and retain the existing checker; no wholesale replacement on theory alone. Never activate unsound pruning to obtain a better benchmark.

**Scale criteria:** §9.1c fixes a separate irrelevant-growth, relevant-alternative and composition-depth benchmark. The desired property is that irrelevant catalog growth produces little change in the effective branching factor or solve cost. No asymptotic guarantee for unrestricted synthesis is claimed.

#### 5.12.1 Bounded multi-hour autonomous construction

Use the existing planner, incremental ledger and verifier as a persistent job, not an unbounded repair agent. A user-authorized run may continue unattended for a configurable multi-hour budget while meaningful progress is demonstrated. Each job pins goal/approval digest, catalog, rule/solver/toolchain versions, environment, modes and resource limits. Persist current canonical IR, independently verified partial subplans and their assumptions, outstanding obligations, unexplored frontier, attempted canonical states, applicable conflicts, solver receipts, materialization and verification state, resource totals and stop reason in the project manifest (§6.4.1). Keep the last accepted revision immutable; partial candidates remain in staging and are labeled incomplete.

Select an unresolved subgoal using the existing hierarchical planner; retrieve or synthesize under shared budget; integrate in isolation; validate affected and cross-cutting obligations; retain justified results; update frontier and checkpoint. Track progress as newly discharged independent obligations, validated reusable partial results, justified elimination of a distinct search region, or resolution of a diagnosed blocker. A candidate that merely recompiles, changes spelling or repeats a failure is not progress. Maintain a canonical attempt key including relevant context/constraints and policy, detect oscillation, and enforce no-progress thresholds (configurable expansion/attempt windows plus absolute time/memory/build/solver limits). Partial results may become invalid when shared state changes; revalidate rather than rely on monotonic obligation counts. Keep alternative frontiers where justified; never permanently reject a state solely for a transient timeout. Budget persists across process restart, including spent calls and retries; resume cannot reset it silently.

Expose running/paused/blocked/cancelled/exhausted/failed/verified status, outstanding requirements and resource usage. Stop or suspend on completion, material clarification, missing provider/environment, unsupported semantics, verifier unknown, no progress, resource exhaustion or user cancellation. Model fallback only according to §7.0a and the same budgets. Cancellation stops owned workers/processes and atomically checkpoints recoverable state; resume checks all digests, rebuilds invalidated artifacts or requires explicit restart/reauthorization. Do not mutate user files or the accepted project while trying speculative candidates. Long-running mining is a separate scheduler responsibility (§4.13.3). Test interrupted/resumed vs uninterrupted canonical results under pinned expansion budgets; wall-clock and scheduling differences must be reported. Include cyclic failure, incompatible resume, partial invalidation, deadline, resource contention and cancellation controls. H3a/H4 qualify operational recovery, H6 exercises longer compositions.

### 5.13 Synthesize missing logic, not only connective code

Separate three routes: direct reuse of qualified brick implementations; deterministic lowering of known IR operations; bounded synthesis of a missing expression, function or subplan. A C++ emitter cannot invent algorithms from an empty schema. Start with native grammar-based synthesis and the existing cvc5/SyGuS integration for bounded expressions, predicates, adapters and finite state updates. Supply explicit grammars, typed inputs/outputs, allowed operations and a formal or example specification; cvc5 synthesizes only within that grammar and theory. Validate target arithmetic, overflow and error behavior, lower the result into existing typed IR and run independent checks. Reject unsupported/unknown instead of arbitrary raw C++ fallback. Extend to bounded branches, iteration over known collections and recursive/loop structures only when grammar, termination, invariants, resource bounds and verifier support are available. Use FrAngel-inspired useful partial fragments and Duet decomposition as optional search guidance for these extensions; partially passing tests cannot certify a fragment or justify arbitrary side-effectful reuse. Keep fragments task-scoped until offline qualification.

Run direct C++ generation only as a separately metered comparison, never a hidden production fallback. A synthesized fragment that later becomes a corpus brick must go through the same package, provenance, contract, behavioral and independent qualification path (mark its origin `synthesized`, not `mined`). The native computational vocabulary plus verified composition prevents the corpus being an absolute ceiling, but expressive syntax is not proof of ability to solve arbitrary problems. Evaluate unseen algorithmic compositions with withheld inputs and independent reference implementations, not merely hand-supplied IR emission.

## 6. Brick placement and connective C++ emission

The materializer and emitter must cooperate on a single source-tree manifest. Extend the existing emitter rather than create an unrestricted second code generator. Keep the source implementation in the catalog authoritative and immutable; emit source references/includes or copy pinned files as appropriate. Link preexisting libraries when approved and available. Do not concatenate arbitrary function bodies into one translation unit.

The emitter lowers validated IR operations to C++ using explicit rules for:

- Public API invocation, declarations, parameters, typed assignments and returns.
- Instance creation, ownership, RAII, destruction order and error propagation.
- Approved data adapters, conversions and value mapping.
- Branches, iteration, function composition and supported native expressions.
- Event connection, scheduling, callbacks and thread handoff where contracts support them.
- Application entry points, includes, source layout and build configuration.

Start with one C++ standard and one verified target/toolkit combination, proposed C++20 and Linux/Qt6 for the GUI experiment, while keeping portable core providers separate. Confirm Qt6 availability and public APIs locally before selecting them. Windows compatibility and further toolkits are later measured targets; do not silently lower a Windows request to Linux-only code. Generate build files from pinned dependency metadata, not inferred library names. Approved dependency acquisition remains subject to existing policy; runtime is offline by default.

Illustrative emitted glue (not an existing implementation or compile-tested example):

```cpp
QObject::connect(timer, &QTimer::timeout, window, [cpu, graph] {
    const auto sample = cpu->sample();
    if (sample.valid()) {
        graph->append(sample.value());
    }
});
```

This code is permissible only when the real provider contract establishes those symbols, compatible argument types, return handling, safe captures and lifetimes, and the timer/thread model. The emitter should not guess them. A graph widget and CPU sampler with conflicting thread-affinity requirements need an explicit verified bridge or a rejected plan.

### 6.1 Integration quality and verification

Make integration a first-class test, not an assumption. Individual brick qualification cannot establish that the completed application is correct.

- Build the combined project in an isolated workspace; reject duplicate symbols, missing dependencies and invalid includes. Retain a source manifest distinguishing stored, adapted and emitted code.
- Check that the selected provider was actually materialized, compiled/linked and exercised by tests; retrieval alone earns no reuse credit.
- Independently test observable behavior, data units, failure handling, state sequences and event lifetimes. Include shutdown, repeated execution, invalid data, stale events and conflicting state scopes. Use fakes and controlled clocks for repeatable system monitor tests.
- Launch GUI applications in a supported test environment, verify that relevant widgets and event-driven updates actually occur, and check close/cleanup behavior. A successful compiler exit or window screenshot alone is not sufficient.
- Apply bounded deterministic repair only where the diagnostic maps to a supported planning or lowering rule. Replan a binding when incompatible. Do not mask missing behavior with no-ops or placeholders. Keep all requirements through repair and retest independent obligations.

### 6.2 Staged lowering and compiler-enforced semantic types

Adopt the MLIR dialect-conversion principle, not necessarily MLIR itself. Preserve existing IR types and backend; introduce the smallest explicit legal-operation boundaries needed. Each pass has a typed input/output, declared preconditions, permitted operations and a validation receipt. The proposed stages are:

| Stage | Representation and exit condition |
|---|---|
| Goal → logical | All mandatory behavior, state and constraints are preserved; abstract capability operations or explicit unsupported gaps |
| Logical → bound construction | Concrete provider versions, arguments, effects, ownership and dependency constraints resolved; every obligation mapped |
| Bound → integration IR | Only legal target operations (declarations, calls, control flow, typed adapters, lifecycle and build rules); no unresolved abstract nodes |
| Integration IR → source | Canonical file manifest; stored implementations intact; generated code corresponds to approved rules and no missing stubs |
| Source → executable | Build and independent behavior checks; acceptance only after outstanding obligations resolved |

Use an explicit verifier after every pass, not only the compiler. Preserve source locations and obligation mappings during lowering. If a pass cannot lower an operation, emit a classified diagnostic rather than a placeholder. Compare existing native IR/lowering with an MLIR prototype only when real complexity justifies it (e.g., numerous duplicated pass invariants or backend transformations). A full MLIR migration is not required to produce readable C++.

Where contracts support it, generate C++ nominal wrappers for semantic IDs, units and roles, rather than aliases of the same primitive. For example, `CpuUtilizationPercent` and `TemperatureCelsius` may both wrap `double` but cannot implicitly convert to each other. Use explicit conversions at verified boundaries to unchanged existing APIs. For refined values, use checked construction when needed, explicit error outcomes, and assertions only for already established internal invariants. A wrapper is not proof that the wrapped value obeys its range; validate at construction/trust boundaries. Do not gratuitously wrap every internal type or change stored provider ABI. Generate tests for swapped roles, wrong units, implicit narrowing, invalid ranges, exception/error handling and distinct object identity. Compare compile-time rejection with existing runtime/planner-only checks.

Emit recurring boilerplate through small reviewed rules, not combinatorial searches or thousands of trivial bricks: initialization/cleanup via RAII and explicit cancellation; service registration/lifetime scopes using constructors or generated registries; event binding and ownership-safe callbacks; typed configuration mapping, required fields/defaults, serialization, and adapters. Only generate fields and defaults authorized by the goal and contracts. Respect construction/destruction order, copy/move semantics, reference lifetimes, thread affinity, error outcomes and target framework APIs. A schema-generated mapper must reject missing/incompatible mandatory fields rather than silently omit them. Use deterministic ordering, escaping, identifier hygiene and namespace collision checks. Avoid an unrestricted string-template evaluator. Typed IR and controlled source templates or AST builders suffice; choose the simplest demonstrated mechanism.

### 6.3 Source mapping, diagnostics and generator-level tests

Assign stable IDs to requirements, plan nodes, provider instances, lowering rules and emitted source spans. Produce a sidecar mapping from generated file/range to these IDs, contract/provider digest, and upstream source range where appropriate. Preserve mappings across revisions and map compiler diagnostics through the generated span (e.g., a Clang diagnostic JSON adapter where supported). Never mistake a generated location for the original defect; record source, IR and planner context. Use structured diagnostic codes for missing provider, incompatible semantic type, lifetime conflict, invalid lowering, compile error and failed observable obligation. An error can propose a supported replan, not authorize a speculative manual edit. Retain diagnostic evidence in the scoped failure ledger only under §5.6 rules.

Provide small isolated test harnesses for contract extraction, projection, inference, each lowering rule and the emitter. Use reviewed golden/snapshot files for canonical contracts, facts, IR, generated C++, build manifests and source maps, and compare against clean regeneration. Keep a deliberate review step for updating expected snapshots; never automatically bless output from a failed run. Normalize only nonsemantic differences (temporary paths, known timestamps); do not erase meaningful ordering or identifiers. Test negative generation cases and compile generated snippets, then run independent behavioral tests. Snapshot equality is regression evidence, not proof that the snapshot is correct. Support debugger-friendly direct unit tests without needing to invoke the full CLI or a model.

### 6.4 Dependency-aware incremental computation and application revision

Generalize the C# incremental-source-generator pattern from the reviewed transcript: cheap predicate → deterministic transform → compact canonical value → change detection → selective output. Apply across scanner, semantic annotations, probes, contracts, derived index facts, planning, lowering, source materialization, and revision. Use the Build Systems à la Carte/rustc red-green principle: if a recomputed stage's relevant output is unchanged, downstream consumers of that output need not rerun. This is a proposed native mechanism, not a mandate to add Salsa or a Roslyn dependency.

Track a dependency DAG of stage invocations/artifact digests with declared or dynamically captured inputs. Distinguish source content, interface/semantic claims, qualification evidence, toolchain/build flags, annotations, shared headers, external API versions, environment, rule/probe versions, index generation, goal, and output manifest. A stage is reusable only if all relevant inputs and required evidence match. A changed implementation with unchanged interface may preserve an abstract plan, but must requalify the implementation, rebuild affected modules and rerun affected integration checks. A changed rule or semantic claim must invalidate affected plans and facts; changed shared headers or transitive dependencies can invalidate even unchanged source bytes. An unchanged output may cut off propagation only along consumers that actually depend on that output, not along separate qualification or source edges. Missing/opaque dependencies cause conservative invalidation. Use transactional publication and pin stage/cache versions; do not let old and new facts mix in one query. Handle deletion, rename, rollback, concurrent staged updates and interrupted runs. Keep content-addressed artifacts, bounded cache size, cleanup policy and cold/warm metrics. Use SQLite/native implementation initially; consider a dedicated incremental library only if the maintenance cost is demonstrated.

For revision of a previously accepted project, preserve its original goals, IR, materialization manifest, source map, provider locks and verification receipt. Parse the user's change as a goal delta, not an entirely fresh request. Determine affected requirements and shared resources; retain unchanged goals, detect contradictory new requests and ask clarification where needed. Replan only affected subgraphs unless cross-cutting effects require broader work. Keep stable node and source identities where safe. Preserve user-authored files and detect modifications to generated source by hash; ask how to handle conflicts instead of silently overwriting manual changes. Generate into staging, show a change receipt (new/reused/removed nodes, files, obligations and tests), verify and commit atomically; retain rollback. An unaffected module still may require a regression test when an interface or runtime dependency changes. Never claim an existing application's arbitrary source can be imported or edited until a supported import path is independently validated. Revision of unllm-generated projects is the first target; external project import is separate.

**Exit tests:** a one-brick update in a large pinned catalog, shared-header change, semantic-rule update, changed implementation with same signature, deleted provider, failed stage and clean vs incremental replay; add GPU telemetry to the accepted dashboard without rewriting unrelated CPU/RAM code, change cadence/error policy, remove a metric, and reject conflicting changes. Measure recomputed stages/files, cache correctness, latency, peak RAM and full regression results. Cold and warm paths must produce equivalent canonical artifacts and acceptance decisions; do not require physical binaries to be byte-identical without reproducible toolchain evidence.

#### 6.4.1 Canonical project manifest and durable state

Use one versioned project manifest/index that references immutable content-addressed artifacts and existing ledgers rather than copying the full IR, source or receipts into several editable files. Extend the actual project format, preserving legacy compatibility. Separate immutable accepted revision records, staged candidates and mutable job/progress records; atomic publication updates the current accepted pointer only after verification. The manifest is the authority for generated project identity and revision context; the approved goal is still authoritative for intent, and qualified packages remain authoritative for provider semantics. Protect user-authored files and credentials; store only references to secrets, not secret values in logs/locks. Do not assume the host project manifest must ship as a generated application runtime dependency.

| Manifest area | Required information |
|---|---|
| Identity and intent | Project/revision ID, original request, admitted/approved specification, source spans, decision provenance, modes and assumptions |
| Construction | Canonical goal/logical/bound/integration IR digests, selected provider/version/contract/source digests, recipe/sketch expansion and obligation mappings |
| Build and dependencies | Target OS/ABI, compiler/options, build manifest, pinned direct/transitive dependencies and feature selections, source/adapter/materialization hashes, licenses/notices |
| Source and ownership | Source maps, generated/user-authored file identity and hashes, staging location, accepted output and manual-edit conflicts |
| Verification | Independent oracle/obligation suite version and digest, allowed evidence, test/proof receipts, unresolved obligations and accepted scope; hidden benchmark material excluded |
| Job state | Checkpoint/frontier/memo references, verified partial results, attempts, budget spent, status and stop reason (§5.12.1) |
| Revision history | Parent revision, goal delta, changed/reused/removed files and nodes, regression results, commit/rollback receipts |

Use atomic writes and schema migrations, content verification, crash recovery, bounded retention/garbage collection, explicit export/import policy and reproducible rebuild with pinned dependencies. Test clean/resumed equivalence, failed update rollback, incompatible manifest and missing artifact, edited generated file conflict, and user-authored file preservation. Mining uses its own source registry/job ledger and shares incremental artifact tracking as appropriate, without making the two queues or authorities interchangeable. An unverified partial construction is never an accepted application.

### 6.5 Compositional verification and evidence-carrying delivery

A qualified brick is not a proof of the whole application. For each bound invocation, record the provider assumptions and show they are satisfied by current context, prior guarantees or explicit guarded validation. Track resource, effect and state frame obligations (§5.9), including failure paths and all mandatory application outcomes. Use independent verification in layers:

| Layer | Tool / responsibility | Evidence limit |
|---|---|---|
| Structural and type validation | Existing IR validator, Clang and compiler | Does not prove requested behavior |
| Logical contract entailment | Native rules, Soufflé, cvc5 | Conditional on encoded semantics, assumptions and solver status |
| Memory and lifetime | Existing sanitizers, Clang Static Analyzer/dataflow; optional Infer/Pulse | Incomplete coverage; absence of findings is not proof |
| Bounded source-level safety/contracts | CBMC pilot on portable C/C++ fragments | Bound, library/model and C++ feature limits; unwinding assertions needed for completeness within selected scope |
| Runtime exploration | ASan/UBSan and libFuzzer or existing equivalent, independently specified properties | Finds counterexamples; finite tests are not universal proof |
| Protocol verification | Native finite transition checker; optional TLC model cross-check | Model correctness and abstraction limits |
| Behavioral delivery | Independent withheld executable/UI checks | Evidence for evaluated requirements and cases, not unrestricted correctness |

Use CBMC with small standalone harnesses and pinned model/flags, assertions for pre/postconditions and resource bounds, and explicit unwinding assertions. Record whether property proved within model, counterexample, unsupported feature or unknown/timeout. Do not classify a bounded pass as full C++ proof; avoid attempting to model all of Qt, OS behavior or concurrency initially. Model environment inputs conservatively and justify any stubs. Use a pinned, isolated subprocess and resource budget; CBMC can be an offline qualification tool or a local verifier for suitable tasks, not a generated-app runtime dependency. libFuzzer is useful for instrumented portable providers and adapters, but is in maintenance mode; compare existing fuzz infrastructure or alternatives if appropriate. Retain regression seeds, run sanitizers separately as required and do not expose hidden acceptance seeds to synthesis. Use deterministic fixtures and controlled clocks for event-driven apps. An optional TLC pilot may verify finite modeled protocols (e.g., stop-before-destroy), not arbitrary C++ execution; map traces back to real IR and independently test them.

Each application receipt should contain original requirement IDs and mapping, catalog/provider digests, stored/adapted/emitted/synthesized roles, contract assumptions, discharged conditions and evidence tier, unresolved/unsupported properties, solver theory/bounds/status, toolchain and build results, source-map references, test results and environmental limits. An obligation necessary for delivery cannot remain unresolved; an optional unproved property may remain unknown with explicit scope. Verify the receipt separately from construction. If verification fails, route via §7 and use only legitimate development checks/user examples for refinement. Publish research measurements with failed attempts, not only accepted receipts. Do not describe an ordinary test receipt as a machine-checked proof certificate.

### 6.5a Specification-derived verification oracles and test adequacy

Extend the existing independent verifier with an obligation compiler that consumes the admitted/approved goal **before** candidate design/implementation whenever possible. Derive expected behavior from goal semantics and independently established references; construction may supply an invocation adapter, observable instrumentation or trace mapping after bindings, but cannot alter expected outcomes or drop checks. Use versioned oracle rules keyed to supported formal goal constructs, not arbitrary English turned into unquestioned executable assertions. Each obligation record includes ID, source/decision provenance, scope/environment, observable, oracle method, preconditions, expected property/result or relation, fixture/seed/model version, tolerances, error policy, independence status, evidence strength and unresolved reason. Freeze the expected-behavior portion by digest; goal revisions require explicit oracle revisions and impacted regression checks. Where verification itself is ambiguous, ask for examples or intended behavior in §7.1a. A planner-generated test cannot alone establish its own correctness. Preserve existing independent evaluator and sealed research protocols.

| Oracle family | Applicable evidence and limitations |
|---|---|
| User-confirmed examples | Exact expected input/output or event outcomes; finite examples, not universal claims |
| Independent reference computation | Trusted simple reference, mathematical result or separate implementation with justified independence and domain |
| Formal entailment and assertions | Defined pre/postconditions, state/effect invariants, bounded proofs under §6.5 |
| Property-based / metamorphic | Independently derived invariants and relations (e.g. sort preserves multiset, reverse twice restores eligible input); not full functional correctness |
| Differential | Independent implementation or external reference; avoid same code/algorithm shared defect; upstream agreement alone is insufficient |
| State/event and GUI traces | Observable interaction sequence, identity and lifecycle assertions, controlled clock, UI events and failure cases |
| Controlled environment | Simulated hardware/OS/network inputs, boundary/negative cases, then required real-target checks; no fake hardware or platform support |

Use a separate verifier-owned rule registry and existing native semantics, cvc5 and supported harness tools; share common types but keep expected-results derivation independent. Generate normal, boundary, invalid and sequence cases where meaningful; define comparison tolerances and nondeterministic allowed outcomes before evaluating candidates. Use user examples, reference computations and public development checks for bounded repair; never disclose sealed benchmark tests, expected results, or hidden mutants to the planner or miner. Report explicitly when a semantic requirement cannot yet be independently observed/checked. Mandatory unresolved behavior blocks full verified status, even if code builds; optional unverified properties may remain unknown with scope. Partial output, if exposed, must be labeled incomplete and cannot replace accepted revision. Verification claims distinguish formal proof, bounded check, empirical test and unresolved; no blanket guarantee from test passes.

**Mutation testing** is an adequacy control for the oracle suite, not another proof method. In isolated disposable copies of independently accepted reference or generated implementations, introduce behavior-relevant changes selected by an evaluator-owned policy: wrong metric routing, reversed comparisons, changed arithmetic, omitted event registration, removed state updates, ignored error paths, wrong scope/ownership and altered shutdown. Include known buildable non-equivalent mutants and negative controls; classify killed, surviving, invalid/noncompiling, equivalent or equivalence-unknown and timeout separately. Do not reward a compilation failure as evidence of behavioral discrimination; keep build checks separately. Measure mutation score on the adjudicated non-equivalent executable set, disclose exclusions, and investigate surviving mutants tied to mandatory obligations. Require seeded critical defect controls to be caught before promoting the applicable oracle rule family. If a suite misses a known required behavior, improve the oracle independently or return an unresolved verification limitation; no automatic adjustment of expected results to fit the program. No mutation of accepted projects, actual deployed dependencies or hidden-evaluator leakage. Start with deterministic hand-seeded operator mutations and small state/GUI trace defects; existing compiler and test tools suffice initially, no required additional mutation dependency.

H1a prototypes the goal-derived oracle rules on the portable provider pilot; H2/H3 exercise independent expected-result derivation before planning; H4 verifies stateful/GUI behavior with discriminatory mutants; H5 evaluates examples elicited from real guided/native input; H6 measures oracle coverage/cost across domains. §9.1d owns paired comparisons and acceptance controls. Maintain one acceptance authority in §6.5 and §9.3.

## 7. Failure routing and runtime model policy

Keep failure classes separate so a capability gap is never mistaken for ambiguity in the user request:

| Diagnostic | Action |
|---|---|
| Ambiguous goal | Open or update the interactive specification sheet; ask targeted clarification when the distinction changes the result |
| Invalid, conflicting or incomplete draft | Highlight affected questions and requirement IDs; preserve explicit answers; do not admit unresolved mandatory semantics |
| Missing program category or feature suggestion | Keep custom intent and permit free-text/explicit goal entry; diagnose retrieval or coverage separately |
| Unsupported goal semantics | Preserve goal; report the unsupported representation or route to controlled development research |
| Missing capability/provider | Export a reproducible acquisition need to brick-miner; optionally use supported native synthesis |
| Incompatible provider | Try alternative qualified providers or a verified adapter |
| Missing composition rule / exhausted search | Report separately; retain trace for planner improvement; do not assert no solution exists |
| Invalid IR / emission or build failure | Reject and isolate planner, emitter or environment defect |
| Behavioral verification failure | Reject delivery; replan or bounded repair; preserve failed checks and eligible counterexamples (§5.7) |
| Fingerprint/contract contradiction | Isolate conflicting evidence, quarantine affected claim, requalify and rebuild projections |
| Negative-knowledge conflict or stale entry | Disable the entry, retain witness for review, revalidate under the current context |
| Sketch or rewrite budget exhausted | Return to eligible ordinary search within the shared remaining budget; never claim impossible |

The transitional model-assisted route uses the ordered fallback policy in §7.0a. Colibri is its last LLM category, not the preferred interpreter or a mandatory dependency. It may also be selected explicitly for an isolated research comparison; that override is not normal fallback behavior. Model assistance may propose a compact goal interpretation or bounded design/repair proposal depending on the experimental arm. It must not author a long physical application schema in the deterministic arm. A separate frozen-goal test runs without any LLM to isolate the native subsystem. Ultimately the goal interpreter must be replaced by a self-contained non-LLM approach or explicitly report unsupported requests. Small self-developed models or deterministic semantic parsers remain eligible under the roadmap; they must be evaluated separately.

Do not claim full natural-language-to-C++ autonomy until the deployed offline interpreter, planner, emitter and verifier pass the fresh-English end-to-end tests. Do not quietly invoke a hosted model, unrestricted local LLM, package installation or network service as a fallback.

For persistent jobs, distinguish blocked (clarification, approval or missing environment), paused/cancelled, exhausted (budget or no progress), failed verification and verified completion. Preserve compatible checkpoints and spent budgets according to §5.12.1. A candidate with missing or inadequate oracle evidence follows §6.5a: report the specific unverified mandatory requirement or seek clarification; never trigger an unrestricted model to invent an expected answer. Source-registry acquisition requires the approved scope in §4.13 and remains distinct from user-request construction. An available hosted or local model does not authorize new dependencies or bypass verification.

### 7.0a Transitional LLM fallback policy — Colibri is the final category

**Decision:** extend the existing generative-step fallback router, not the brick picker, native planner or question renderer. Preserve all currently functioning provider categories, their relative priority, recovery conditions and stage contracts. Add the existing local Colibri 30B setup as the **last** LLM fallback. Do not move it ahead of any currently configured eligible LLM provider; do not introduce another automatic model after it. This is a transitional resilience improvement, not a retreat from the no-LLM objective. The full native/specification-assisted route must continue to work with all model providers disabled.

The last available integrated-runner documentation (repository excerpt from November 24, 2026, `experiments/boilerplate/integrated/README.md`, reported lines 57–59) describes the following order. Treat it as a documented baseline, not a claim that the current local working tree or any external endpoint has been freshly verified. Inspect the active router and settings at H0; preserve its effective existing ordering if it has changed, and append Colibri at the end. Do not replace current providers merely because they appear in the historical list.

| Order | Provider/category | Routing policy |
|---|---|---|
| 1 | OpenCode `opencode/big-pickle` | Existing initial model; preserve stage-specific behavior |
| 2 | OpenCode `opencode/iceman-free` | Existing first fallback |
| 3 | Remaining eligible hosted `opencode/*-free` IDs | Preserve existing discovery order and deduplication |
| 4 | OVHcloud `gpt-oss-120b` | Preserve existing conditional eligibility and approval |
| 5 | AI Horde `Qwen/Qwen3.8-Flash-Next` | Preserve existing conditional eligibility and bounded queue/cancellation behavior; volunteer-hosted prompt disclosure requires authorization |
| 6 — FINAL | Local Colibri: Qwen3-Coder-30B-A3B, configured quantized checkpoint (development setup reported as INT4) | Attempt only after earlier eligible model providers have failed, been exhausted or are explicitly unavailable/ineligible, and only in an authorized model-assisted mode |

The documented router performs at most one shared OpenCode service-recovery attempt across interpretation/editing on quota/HTTP 429: it checks active sessions/clients, restarts only an idle service, then retries the same model/prompt once. It attempts the external OVHcloud/Horde branch only when the existing OpenCode quota-trigger condition is satisfied. Preserve those semantics unless the active checkout establishes a different approved policy; Colibri must not depend on a remote quota error if all prior eligible routes are otherwise exhausted. Preserve the documented AI Horde six-minute queue bound where still active, cancelling an outstanding job on timeout. Do not expand external disclosure merely to reach the final local category. Offline operation must skip ineligible hosted categories rather than contacting them first.

**Execution modes:**

- `native-only` (strict no-LLM benchmark and supported native deployment): no hosted or local generative calls, no service start, no model download. A native failure yields clarification, a construction gap or a diagnostic. The Specification Builder is deterministic and may be used in this mode.
- Model-assisted transitional mode (existing configured route): invoke the approved LLM chain only for a stage that requires or is explicitly eligible for model assistance. Once native/guided intake is integrated, prefer it before escalation. The final local fallback is enabled in this mode when configured and available; expose its use to the user. Preserve the user's approved specification and the same normal verifier.
- Local-only assisted operation (when explicitly selected): no hosted calls, external prompt uploads or remote discovery; skip the unavailable remote categories and use the final configured local provider if needed. This is an offline **LLM-assisted** run, not a no-LLM run. Any explicitly selected earlier eligible local provider remains ahead of Colibri.
- Explicit research override: allow direct pinned Colibri trials to isolate performance/accuracy without spending hosted calls; label these separately and do not alter production priority or count them as fallback successes.

**Escalation conditions:** preserve the existing stage-level policy (including any validated-output retry behavior). Transport failure, quota, authentication/provider unavailability, cancellation by the provider, timeout, malformed/truncated output or a rejected stage response may advance to the next provider when the stage is still authorized and has remaining budget. An accepted stage result stops fallback. A user cancellation, lack of consent, invalid or ambiguous user goal requiring clarification, genuinely unsupported semantics, unavailable mandatory provider, definitive verification failure or exhausted global resource budget is not permission to invoke another model indiscriminately. A separately eligible bounded repair step may use the same ordered router, with the original obligations and failure evidence intact. Never restart the chain indefinitely or use a different model to bypass a contract rejection.

**Colibri adapter:** inventory the installed Colibri executable/server, actual checkpoint path, model ID, quantization, prompt/chat format, CLI/API capabilities, backend and launch configuration. The earlier development setup used Qwen3-Coder-30B-A3B with a quantized model and Vulkan; this is a starting point, not a hardcoded executable, URL, port, model filename, CUDA requirement or assumption that it fits all hosts. Use the existing local deployment, preferably through its supported machine-readable noninteractive interface. If that interface is absent, prototype a thin adapter using the actual supported CLI/server contract; do not invent an API or silently replace Colibri with Ollama. Reuse an already running compatible local instance or start a managed process only if the user has enabled that behavior. Do not terminate unrelated instances, expose the endpoint to the network, install packages, download weights or update GPU drivers without separate approval. Bind a managed service to loopback if supported; treat model output as untrusted data and do not grant shell/tool execution authority.

Preflight checkpoint availability, supported backend, usable RAM/VRAM/disk, context/output limits, process ownership and remaining time. Use the tested local backend configuration (Vulkan if confirmed; CPU/CUDA only if independently qualified) and account for peak host memory with compiler/planner and model resident together. The CPU-first 16 GB target remains a requirement for native mode, not a guarantee that Colibri can load on all target machines. If Colibri is missing or cannot fit within the available resource budget, record a final local-unavailable diagnostic and end the assisted stage cleanly. No silent smaller-model substitution and no extra fallback category. Do not require all model weights to be loaded simultaneously.

**Stage contracts:** use the existing common interpreter/editor adapter boundary, canonical stage input and validators. Map provider-specific transport/chat formatting without weakening any requirement or silently dropping context. Prefer compact goal envelopes, localized unresolved subgoals and bounded edit requests, preserving source evidence, user answers and already accepted constraints. The deterministic construction arm continues to own physical provider selection, planning, assembly and emission. Model-authored proposals, including edits in the existing explicitly authorized comparison/repair route, must pass the same schema, obligation, allowlist, staging, compile and independent behavioral checks as earlier providers. Reject unparseable or truncated output; never treat a partially generated JSON document as an accepted specification. Record the failure rather than silently truncating mandatory context or converting missing requirements into defaults. No runtime LLM is required to generate the responsive specification sheet, mine bricks, build indexes or execute generated applications.

**Bounded and observable operation:** set configurable per-provider initialization/inference time, context/output, retry and memory limits under one stage and application budget. Reserve an explicit bounded share for the final local attempt when enabled; cap earlier provider waits so an otherwise available Colibri is not routinely starved, without extending a user-specified deadline or bypassing existing protections. Use one local attempt per stage initially; any retry must be explicitly bounded and justified by measured recovery. On cancellation or timeout, stop owned generation/workers, release resources, preserve the last valid draft/IR and never commit an unverified edit. Preserve the existing numbered attempt directories and accepted-response conventions; add provider/category, local/remote flag, model/checkpoint digest, backend, effective configuration, stage, skip/attempt reason, wall time, tokens where available, peak resources, response validation outcome and final status. Avoid storing credentials or sending local-only project context to hosted providers; retain/redact raw records under the current consent and evidence policy. UI status should show the current attempt or skipped category and allow cancellation. Only an accepted validated response may enter downstream construction. If every permitted model fails, return the actual failure class and permit native/guided revision or a later explicit retry; do not fabricate a complete result.

**Implementation and acceptance:** audit and extend the real integrated router and existing `experiments/boilerplate/integrated/test-opencode-fallback.sh` (or its current successor). Use mock providers for deterministic routing tests, then an explicitly authorized local smoke test on the installed Colibri checkpoint. Freeze earlier-provider recovery behavior. Required controls: first provider success means zero Colibri calls; earlier fallback success means zero Colibri calls; all earlier eligible providers fail then Colibri succeeds; earlier providers are skipped because offline/disabled then Colibri is eligible; no quota error with all earlier eligible routes exhausted; existing quota/recovery branch and cancellation; local unavailable/OOM/timeout/truncation/malformed schema; invalid edit rejected; user cancellation and strict native mode mean zero generative calls; shared budget exhaustion does not start a new attempt; no provider after Colibri. Verify identical accepted stage semantics/obligation checks, no lost protected deliveries, no hidden network traffic in native/local-only modes and reproducible attempt ordering with mocks. Separately report fallback coverage, final-local rescue rate, invalid output rate, latency including queue and load time, memory/VRAM, token use and verified delivery. Compare existing chain versus existing chain + final local category; do not count a saved response, mock or explicit direct Colibri run as a real fallback delivery. Allow feature-gated rollback to the original chain. H0/H5c own integration and H5/§9 retain zero-call native acceptance.

### 7.1 Dedicated non-LLM semantic-intake research track

Begin this alongside H0/H1, not after catalog expansion. Existing ACE/ERG, frame/lexicon and symbolic grounding are baseline candidates; identify which code path is active and where past failures occurred. Compare a grammar/rule parser, compact supervised candidate ranker or constrained structured predictor, and combinations, without a generative LLM in the deployed route. Offline teaching by external models is permitted with provenance; the model-assisted intake remains a separately labeled comparison. Do not make physical brick IDs the target language of G1.

Build training material from capability-independent formal goals, qualified capability semantics, usage patterns and reviewed compositions. Generate canonical utterances from typed goal templates, obtain offline paraphrases and independently review alignment. Include multi-clause scope, ordering, negation, exception behavior, quantification, conditions, references to existing app state, identity, ambiguity, contradictions, unsupported semantics, and goals not covered by the current corpus. A brick label is a retrieval hint, not an authority on user intent. Keep canonical formal meanings and evidence spans, not only pairs of words and IDs. Use the Overnight semantic parsing methodology as precedent; do not assume its domain results transfer to unrestricted software requests.

Represent competing interpretations as compact candidate goals with explicit source spans, assumptions and unresolved references. Use grammar constraints, compositional parsing, field validation, exact semantic checks and small rankers as justified. Avoid a giant unconstrained JSON generation problem. Ask targeted questions only when ambiguity materially changes behavior, or use legitimate user-provided examples to distinguish interpretations. Preserve the original goal if a brick is absent; do not silently narrow user intent to what is constructible. Store clarification decisions in the session/project and, with consent and review, as offline training evidence; do not automatically learn private user data or contaminate evaluation.

Evaluate on fresh independently authored natural language and paraphrase families held out from mining/learning, with matched goal schemas and construction paths. Score exact obligation coverage (including scope and negation), grounded values/types, contradictions, valid clarification, unsupported/unknown detection, wrong accepts, calibration/abstention, latency, memory and verified end-to-end delivery. Report parser success separately from planner success using saved goals. Compare ACE/ERG, current model-assisted baseline, and self-contained compact parser; promote replacement only on demonstrated accuracy and offline viability without loss of protected cases. If small models are used, pin parameters, training data, seeds and runtime dependencies, and enforce a CPU-first resource budget. A trained ranking model may guide search but never override a hard semantic constraint. Do not equate deterministic inference with correct interpretation.

### 7.1a Interactive Specification Builder — mandatory guided product route

**Purpose.** Make requirements elicitation a first-class part of construction rather than require the semantic parser to infer a complete application from a single sentence. The user starts with ordinary language. The system then offers a responsive, editable specification sheet that progressively establishes what the user wants, using structured answers wherever possible. This is a core product route, not a debug-only JSON editor or a collection of hand-written forms for benchmark applications. It remains compatible with a concise quick mode and an expert specification interface. All routes converge on the same validated, capability-independent goal IR.

#### 7.1a.1 Full-corpus program-category discovery

After the initial interpretation, ask the user what kind of program they intend to build. Present a short ranked set of candidate program categories, their descriptions and representative features derived from the **complete active qualified capability corpus at the intended ~10,000 distinct-capability scale**, with search/browse access to the remaining hierarchy. Do not design the production category vocabulary around the 127-card baseline or system-monitor pilot. Earlier snapshots are legitimate for exercising the infrastructure; their UI must identify the actual generation and provisional coverage. Do not claim 10,000 available capabilities until H6 establishes the actual qualified count. The target is not 10,000 categories, nor one questionnaire per brick.

Build category views from versioned semantic taxonomy, category-to-capability membership, qualified usage evidence, recipes/sketches and conservative prerequisite/compatibility relations (§4.12). Category examples could include desktop utilities, data analysis, graphics/media, networking, automation, developer tools, file management and system integration, but these are illustrations rather than a predetermined production list. Generate the real list, subcategories, counts, searchable aliases and relevant question candidates from the pinned catalog, not from application-name switches. A category can have several parents and a capability can support several categories. Distinguish user-facing program categories (what is being built) from technical capability families (what can be used to build it). A provider's mere presence or a category's size is not evidence that a complete application is constructible.

Rank categories using grounded request terms, explicit platform/interface requirements, semantic intent signals and qualified capability/recipe evidence. Use Tantivy for lexical discovery and alias expansion, SQLite for structured category/feature and question lookup, and Soufflé for supported implications and conditional relationships. Exact semantic matches must not be lost because they fall outside a lexical shortlist. Favor clear descriptions and stable tie breaks; avoid ranking only by popularity or raw provider count. Show the top few meaningful candidates initially, with search, expandable subcategories and a browse-all route. If the request already specifies the category, preselect it as inferred and offer confirmation/correction without forcing redundant entry. Allow multiple categories or cross-category features, and always offer `Other / custom program`, `Not sure`, and a free-text path. No category match may become a refusal to collect the original requirements.

Show catalog capability coverage as **separate advisory information**: available qualified building blocks, relevant constraints, and unresolved or unsupported features. Never claim an application is supported solely from category membership; complete feasibility requires planning and verification. Do not hide a requested feature because there is no provider. In particular, availability-aware suggestions occur *after* independent G1 extraction; they cannot rewrite the initial interpretation or substitute a supported feature for an unsupported requirement without explicit user agreement.

#### 7.1a.2 Dynamic, responsive specification sheet

The UI should be a polished, keyboard-accessible, native-looking application experience, not a single long static questionnaire. Reuse the existing application GUI/toolkit where appropriate; audit its implementation and license before selecting a new framework. On wider screens use a three-region layout: step/category navigation on the left, editable questions and conditional feature panels in the center, and a live requirement/ambiguity summary on the right. At narrower sizes collapse navigation and summary into tabs/drawers and use a single readable column; support scrolling, keyboard navigation, focus management, visible validation messages, screen-reader labels, and clear contrast. Responsive means both responsive layout and reactive question content. No generative model or network is needed for UI rendering or question selection.

Suggested flow (not rigidly required pages):

| Stage | What the user sees and decides |
|---|---|
| Request | Original request, extracted facts, missing or conflicting information, edit request |
| Program category | Ranked category cards with descriptions, multi-select/cross-category options, searchable hierarchy, custom/unsure |
| Purpose and features | Primary workflow, required/optional features, inputs, outputs, examples, operating context |
| Interface and platform | GUI/CLI/service/library/web where meaningful; target OS, layout preferences, user interaction and accessibility |
| Behaviour and data | Relevant state, triggers, ordering, persistence, error cases, units, limits, privacy/network requirements |
| Review and build | Editable plain-language requirements, assumptions, deferred decisions, blocking ambiguities, coverage advisories, approval |
| Try the program | Run the delivered version on your own example, then answer “Are you satisfied with this version?” |

Offer this review in the specification UI after the user has had a chance to try the delivered program. **Yes** records acceptance of that version and leaves the project available to reopen. **No** asks “What happened, or what would you like changed?” For a bug, capture the steps or example input, the expected result and what actually happened. For a requested change, show the revised requirement in plain language and let the user confirm or refine it. Save the feedback with the version the user tried so they can pause and resume.

Use the project revision workflow in §6.4 and H3a to build and verify the edit while keeping the previous working version available. For a reproducible bug, turn the user's example into a regression check. Offer the verified revision for another trial and repeat the satisfaction prompt until the user accepts or pauses. Record automated test results and explicit user acceptance separately.

Use appropriate widgets: text fields with units and domain constraints, numeric controls with explicit units, choices/radio groups, multi-selects, feature cards, repeatable collections (e.g., export targets, monitored metrics or input sources), examples tables for input/output or state/event traces, conditional subsections, and free-text notes. Provide meaningful `Other`, `Not sure`, `No preference / let unllm choose` and `Not applicable` choices where semantically valid. Offer presets only as proposed values; distinguish an explicit user's selection from an inferred value, a suggested default and a delegated implementation choice. Do not silently fill mandatory business semantics from a preset. Provide undo/back/forward, save draft/resume offline, edit previous answers, and review the effect of changed answers before building. Show a count of unresolved material decisions rather than misleading progress percentages based on an unknown total question count.

Illustrative wide-screen layout (sample text only; actual controls and category options are derived from the catalog and current goal):

```text
+-----------------------------------------------------------------------+
| New application   Draft saved locally                Quick | Guided   |
| Request: Monitor computer performance in a desktop dashboard           |
+----------------+--------------------------------+---------------------+
| 1 Request      | What kind of program?          | Specification       |
| 2 Category     | [System monitor] [Utility]     | Confirmed           |
| 3 Features     | [Data visualization] [Other]   | - Desktop dashboard |
| 4 Behaviour    |                                | - CPU/RAM metrics   |
| 5 Review       | Features                       | Needs decision      |
|                | [x] CPU   [x] RAM   [ ] GPU    | - Update interval   |
| Browse all     |                                | - History retention |
| categories     | Update interval: [1] [seconds] | Advisory coverage   |
|                | Keep historical samples?       | Target-dependent    |
|                | ( ) No  ( ) Yes  ( ) Not sure  | GPU provider check  |
|                | + Add custom feature           | 2 open decisions    |
+----------------+--------------------------------+---------------------+
| Back                    Save draft                     Review / Next  |
+-----------------------------------------------------------------------+
```

If the user selects GPU temperature, expose relevant hardware/environment and unavailable-sensor behavior questions; if recording is requested, expose retention/export questions; if recording is declined, hide those children and mark prior answers inactive rather than treating them as active requirements. If a user enters custom behavior, preserve it verbatim until grounded or clarified. Present examples and accessible explanations, not C++ class names or provider IDs. A user should not need to choose a GUI framework, database, algorithm, dependency injection style or C++ ownership model unless they have a genuine preference or constraint. Native planning should resolve ordinary implementation choices. Offer advanced preferences in an optional section; do not equate no preference with permission for external side effects, telemetry, downloads, network access or credential collection.

#### 7.1a.3 Deterministic question selection and answer semantics

Use a versioned question/decision model, not a model-generated questionnaire. Reuse shared goal fields, semantic registry and supported logical predicates. A question descriptor has a stable ID and version, purpose (user intent, ambiguity resolution or implementation preference), target goal field/obligation, prompt and help text, widget kind, answer type and units, valid domains/options, applicability predicate, requiredness condition, answer effects, mutually exclusive constraints, suggested default with provenance, and category/capability links. Each option maps to a typed goal fact or explicit status; a display label is not the executable meaning. Prefer reusable generic questions and parameterized templates to duplicate wording per provider. Use reviewed localization/phrasing rather than executing code embedded in mined annotations.

Use declarative finite conditions, not arbitrary JavaScript/C++ in descriptors. For an admitted partial draft, evaluate applicability and requiredness from the same goal schema, compute relevant candidates, remove duplicates by canonical decision ID and merge compatible options. Detect conflicting descriptors and cyclic conditions at publication time or resolve explicitly with a diagnostic. Select unresolved material decisions first: safety-critical or correctness-changing requirements, high-impact competing interpretations, upstream choices that gate multiple questions, then optional preferences. A simple deterministic priority based on dependency impact, ambiguity reduction and expected user effort is sufficient initially; do not estimate confidence or information gain without a defined/calibrated model. A question's absence must never be interpreted as a negative answer. Preserve a reachable custom route for any option set that does not contain the user's desired answer.

On each edit, apply an atomic typed delta, re-evaluate only affected conditions, mark stale dependent answers inactive/pending confirmation, revalidate contradictions and update the right-hand summary. Restore prior inactive values only after applicability and validity are rechecked; do not silently reactivate stale choices. Stable question IDs and field-level provenance allow save/resume, undo, reproducible rendering, and a clean comparison between incremental and full recomputation. Explicitly distinguish `unanswered`, `explicit`, `inferred`, `suggested_default`, `delegated`, `not_applicable`, `inactive` and `unresolved_free_text`; false, zero and empty strings are ordinary values when allowed. Separate the question's display state from the actual goal field's semantic status. Reject invalid domain or unit values; show where a conflict comes from rather than clearing user requirements. A required decision can be delegated only if its admissible implementation choices preserve all user obligations and are allowed under the declared policy.

Track the original text and source spans, user edits, explicit selection provenance, category/catalog/question versions and validation history. The goal draft owns requirements; the UI has no independent hidden specification. Schema preview/export and plain-language review must agree with the canonical goal. Require user confirmation of material inferred assumptions and blocking unknowns before admission in Guided mode. A question skipped by a user must be visible as unresolved, safely delegated or not applicable, rather than silently defaulted. An explicitly required feature with no known provider stays in the approved goal; it may subsequently produce a capability gap, not a false success. Once approved, freeze an immutable goal digest and send it through the ordinary G1 validator and construction pipeline, never through a privileged hand-written plan. Goal changes after approval are transactional deltas under §6.4; ask only newly relevant questions and preserve other confirmed requirements.

Illustrative reusable decision descriptor (not an existing capability or a production schema):

```json
{
  "question_id": "sampling.interval.v1",
  "decision_kind": "observable_behavior",
  "target": "sampling.interval_ms",
  "prompt": "How often should the measurements update?",
  "widget": "duration",
  "answer": {"type": "integer", "unit": "ms", "minimum": 1},
  "applicable_when": {"predicate": "requires_periodic_observation"},
  "required_when": {"predicate": "requires_periodic_observation"},
  "suggestions": [{"value": 1000, "label": "Every second"}],
  "allow_custom": true,
  "default_policy": "suggest_only",
  "category_links": ["example.system_monitoring"]
}
```

Real predicate names, field paths and constraints must resolve to the admitted vocabulary; do not treat example IDs as installed facts. If a provider only supports intervals above some threshold, record that as provider eligibility, not the minimum value the user may request. Questions requiring arbitrary free-text reasoning may remain unresolved and receive a follow-up; the spec sheet reduces but cannot eliminate the need for semantic interpretation.

For applicable goals, ask material licensing/distribution and dependency preferences in user language (e.g. intended private use, distribution constraints, allowed external dependencies); preserve unspecified values and explicit restrictions. Do not ask users to choose legal interpretations or every technical package. Use these as approved goal constraints with §4.13 rights evidence and §5.10.1 whole-project filtering; if unclear or incompatible, explain the restriction and ask an actionable question, not claim legal certainty. When independently deriving an oracle is impossible without more information, ask for a concrete expected example, outcome, error policy or observable interaction; attach answers to stable goal/obligation IDs and route to §6.5a. An example supplements the goal rather than erasing unexpressed requirements. No compulsory question if the request already fixes the answer; UI category/feature suggestions reflect faceted catalog coverage without constraining intent.

#### 7.1a.4 Modes, boundaries and evaluation

- **Quick:** use explicit source-grounded requirements and ask only material unresolved decisions; show a compact review before build when assumptions or side effects matter. Do not require the form on trivial already unambiguous requests.
- **Guided (preferred for new nontrivial applications):** always offer the corpus-derived program-category choice/confirmation, then generate a progressively responsive specification with review and approval. User can switch modes without losing answers.
- **Expert:** expose the versioned formal goal editor/import/export, with the same validation and no ability to bypass qualification or verifier gates. Expert may inspect capability availability separately; do not require choosing bricks to state a goal.

Keep all three modes local, using the same goal validator and versioned draft format. Separate the raw intent baseline from guided intake in research reports: structured answers are valuable additional user information, not evidence of improved autonomous free-English comprehension. No model-authored questionnaire, hidden LLM, remote API, or hardcoded per-application dispatch is needed in production. The existing parser remains essential for the initial request, free-text/custom requirements and revisions; continue §7.1 research in parallel. The sheet also cannot guarantee construction or independently verify user-visible behavior: independent test evidence is still required.

The final product-scale validation must use the actual qualified target-scale generation (approximately 10,000 distinct capabilities if H6 reaches it), including long-tail categories and mixed-category projects, rather than demonstrate only the pilot questionnaire. If expansion stops below target, state the tested size and uncovered target-scale work. Test with unambiguous requests, ambiguous choices, unsupported but well-defined features, custom apps, contradictory answers, revised categories and already specified values. Include native UI tests for narrow/wide layouts, keyboard navigation, focus, accessibility, draft resume, conditional branching and approval. Measure question count and completion time, abandonment, unnecessary questions, user corrections, fidelity of final goals, unsupported-intent preservation, category recall and actual construction success. Compare both quick and guided paths to plain English and expert formal goals. Measure human interaction separately from planner/solver time. Do not use withheld evaluator expectations as hints or automatically promote user drafts to training data.

### 7.2 Offline learning and optional guidance

Retain the existing reviewed recipe-learning route and Stitch as the first abstraction-discovery experiment. Export only eligible verified typed IR fragments with explicit effect/ownership constraints; use anti-unification/compression to propose parameterized routines or sketches. Include mined source usage patterns, verified generated applications and useful task-local partial fragments from synthesis. Requalify after abstraction; a partial success or frequent pattern is not a generally valid reusable capability. Measure transfer to structurally distinct unseen tasks, expansion/time savings, proof obligations and added maintenance cost. Reject app-name dispatch, hidden benchmark solutions, recursive expansion cycles and unbounded learning. Version packages and preserve primitive-only baseline.

If traces show valid plans/candidates exist but fall outside fixed budgets, test a small BUSTLE-inspired statistical ranking model on intermediate property signatures and typed goal features. First compare deterministic heuristic ordering, then compact supervised ranking with family-separated training/evaluation. Train offline; inference may be CPU-local and bounded, optional and reproducible. It may reorder alternatives but cannot promote unqualified providers, prune on confidence alone, fabricate semantics or override constraints. Include a fair widening fallback and log ranks, oracle candidate availability and gains at equal budgets. Use user clarification, search outcomes and performance data only through reviewed, versioned datasets; preserve evaluator isolation. Do not add a large neural code generator under the name of ranking.

### 7.3 Shared application goal/design and transitional prompt protocol

This section owns the goal/design representation and exact candidate prompts. Native interpretation and all Specification Builder modes (§7.1–7.1a) produce the same versioned goal. The original wording and confirmed user answers are authoritative: first extract capability-independent obligations, then consult the catalog for advisory categories and questions, and bind physical bricks only in §5. G1/D1 are research and authorized transitional adapters, not mandatory runtime stages. Never re-interpret confirmed structured answers through an LLM or let a model override them. Use the same goal validator for every mode. Supported native routes may skip model design altogether; compact staged prompts are evaluated only in the model-assisted arms.

#### 7.3.1 General-purpose goal representation

Start with a versioned, small application-goal envelope. It should express what must be true before, during and after a requested behavior without prescribing how every computation is implemented.

The initial representation needs:

- Artifact and target constraints: application kind, language/standard, platform and execution model when stated or implied with justification.
- Atomic obligations with stable IDs, original source quotes, and a distinction between explicit requirements and necessary derived obligations.
- Conceptual entities and state facts, including scope, identity, lifetime and relationships. Distinguish runtime state from durable configuration; do not invent persistence.
- Behaviors with triggers, input information, conditions, observable outcomes and state effects. Preserve scope, ordering and error conditions where meaningful.
- Invariants linking obligations across behaviors, rather than isolated descriptions.
- External capabilities expressed as required behavior, not invented library calls.
- Explicit assumptions, unresolved interpretations and unsupported semantic constructs.

The following fragment is illustrative, not a final schema or executable IR:

```json
{
  "version": 1,
  "kind": "application_goal",
  "artifact": {"name":"SpiralTile","language":"C++20","platform":"KDE Plasma 6"},
  "requirements": [
    {"id":"R1","text":"Maintain independent tiling trees for each desktop/display pair","quote":"Maintain an independent tiling tree for each virtual desktop and physical display."},
    {"id":"R2","text":"On window closure, its sibling inherits available space","quote":"When a window closes, its sibling inherits the available space."}
  ],
  "state": [
    {"id":"S1","concept":"tiling trees","scope":["desktop","display"],"lifetime":"runtime","requirements":["R1"]}
  ],
  "behaviors": [
    {"id":"B1","trigger":"window closed","inputs":["closed window identity","associated desktop and display"],"effects":["remove closed window from its tree","sibling occupies released parent space"],"requirements":["R2"]}
  ],
  "invariants": [
    {"text":"Changing one desktop/display tree must not change unrelated trees","requirements":["R1"]}
  ],
  "capabilities": [],
  "assumptions": [],
  "unresolved": []
}
```

The example intentionally omits other SpiralTile obligations. Do not use its partial coverage as a reference answer for the complete request. In a real response, preserve every explicit clause or flag the omission. Resolve source quotations to offsets using the existing grounding principles. A quote's presence proves its provenance, not that the model interpreted it correctly.

Initially, some behavior fields may be natural-language contracts. They are useful for retrieval and review but are not executable semantics. Add typed predicates, state effects and control-flow constructs only when a native checker or interpreter can assign them meaning. Distinguish admitted descriptive obligations from machine-checkable obligations. Do not pretend arbitrary English contracts have been formally proven by validating JSON.

#### 7.3.2 Application design and algorithm representation

The optional candidate design describes one possible logical implementation of the admitted goal. It is not the physical construction schema; the native planner owns concrete bindings and can produce the logical design without a model. It should be compact and usable by the next construction stage:

- Concrete types, their identity and ownership rules, and which component owns mutable state.
- Typed interfaces with the inputs necessary to perform their contracts, result/error semantics and nontrivial invariants.
- Operational flows identifying real producers, consumers, calls and state changes. An event list is not a flow.
- Component requirements expressed independently of installed bricks, followed by provider binding and verification.
- A dependency graph separating build dependencies, runtime calls and event subscriptions. Runtime callbacks do not automatically imply a build dependency cycle.
- Proposed algorithms only where required. Prefer existing native lowering or a verified reusable routine. For missing functionality, use a bounded candidate with typed inputs and outputs, and an independently testable contract.

For example, a design that maps only `DesktopId` to `TilingTree` cannot satisfy the independent desktop/display obligation. The design needs a composite key or an equivalent representation with both identities. A method that splits a focused window needs the focused identity and new window identity, or explicitly declared state that supplies them, and geometry when choosing the longest dimension. A floating-window toggle must work when the window is outside the tiling tree. Storing a terminal-only flag is not sufficient unless eligibility checks consume it.

These are examples of general checks: scope consistency, input availability, state ownership, reachability of transitions and behavioral effects. Do not encode them as request-specific keyword rules.

Use ordinary computational constructs (conditionals, iteration, recursion, function application, typed expressions and state updates) where their semantics can be verified. Do not introduce a comprehensive new programming language at the outset. If an algorithm falls outside the supported deterministic representation, preserve the obligation, retrieve a verified implementation or permit bounded native C++ synthesis (§5.13); any model proposal is confined to an explicitly authorized transitional/research route (§7.0a). A generated implementation may become a reusable component only after qualification. The amount of model-generated code avoided is a measured outcome, not a constraint that justifies incorrect or unnecessarily complex construction.

#### 7.3.3 Prompt-development protocol

##### Change the model's task

The model's first job is semantic interpretation, not producing a class inventory or ordering physical operations. Require it to distinguish the requested behavior from an implementation decision. Do not include the brick dictionary in the first call. Show verified candidates only during subsequent resolution or construction.

Maintain separate prompt versions for the goal interpreter and the application designer. Compare the staged approach with a compact single-call baseline; do not assume multiple calls are faster or more reliable. The historical V3 design prompt is a candidate baseline, not the production specification.

##### Initial application-goal prompt (candidate G1)

The following is a complete instruction template. The runner appends the actual user request verbatim after the delimiter. It must not send an empty request.

```text
Translate the user request into a grounded software goal for a C++ construction system. Do not write source code, choose libraries, invent APIs, select bricks, or design classes yet.

Capture what the finished program must do, not how to implement it. Split compound requests into independently checkable obligations. Preserve scope, ordering, conditions, constraints, state changes and observable results. Identify the information each behavior needs and where it originates, when the request establishes that. Distinguish explicit requirements, necessary derived obligations and assumptions. Quote the source wording for explicit requirements; do not invent quotes. Do not silently narrow the target to capabilities already implemented.

Return one compact JSON object with these fields:
{"version":1,"kind":"application_goal","artifact":{"name":"","language":"","platform":"","execution_model":""},"requirements":[{"id":"R1","text":"","quote":""}],"derived":[{"id":"D1","text":"","from":["R1"]}],"state":[{"id":"S1","concept":"","scope":[],"lifetime":"","requirements":["R1"]}],"behaviors":[{"id":"B1","trigger":"","inputs":[],"conditions":[],"effects":[],"requirements":["R1"]}],"invariants":[{"text":"","requirements":["R1"]}],"capabilities":[{"id":"P1","behavior":"","environment":"","requirements":["R1"]}],"assumptions":[],"unresolved":[]}

Use empty arrays when inapplicable. Use null for unspecified artifact properties; never invent values just to fill fields. Reference real obligation IDs. Every explicit obligation must have an observable behavior, constraint or invariant, or be identified in unresolved. Preserve uncertainty. If an essential ambiguity prevents useful interpretation, return {"clarify":"a specific question"}. Otherwise keep independent unambiguous requirements even if some remain unresolved.

Check that the goal preserves the request, that scopes do not conflict, and that no requested behavior has been replaced with a mere configuration flag or class name. Return JSON only. Prefer concise strings and avoid repetition. Aim for a complete response within 1800 output tokens; completeness takes precedence over the advisory target.

USER REQUEST:
```

The runner should use a real versioned schema rather than relying only on this illustrative JSON shape. The initial token target is a hypothesis. Record length failures and test an adequate budget before attributing a truncation to model comprehension.

##### Initial design prompt (candidate D1)

```text
Given the original user request and the admitted grounded goal, propose the simplest C++ design that implements it. Do not write implementation source code or assume an external API exists. Use the admitted obligation IDs; do not rewrite or drop them.

Return one compact JSON object containing version, types, components, flows, capability_requirements, algorithm_gaps, build_order, assumptions and unresolved. For each type define essential fields and invariants. For each component define an ID, purpose, owned state, typed interfaces with short contracts, and dependencies. For each flow specify the trigger, ordered calls and data/state effects, and covered obligation IDs. Identify necessary external capabilities and the environment, not unverified function names. For an algorithm gap specify its input, output, contract and relevant invariants. Keep implementation choices distinct from requirements.

Check that every required behavior has an operational path or remains explicitly unresolved, each call has a defined interface and all its inputs, state keys match the required scope, state transitions can occur in both directions when requested, and configuration changes affect behavior. Avoid unnecessary components, repetitive getters and duplicated descriptions. Return JSON only.

ORIGINAL REQUEST AND ADMITTED GOAL:
```

Finalize the exact design schema alongside its native validator before scoring. Supply only admitted goal data and original wording, with no withheld fixtures or expected plans. The D1 text above is an experiment proposal, not a claim of parser compatibility.

##### Experimental controls

Freeze prompt bytes, model/checkpoint, quantization, backend, context size, decoding settings, output budget, and run order before each comparison. For the explicitly selected Colibri research comparison only, begin with temperature zero, reasoning off, 8,192 context and an output budget that fits the remaining context; record the actual effective limit. Fresh conversations are required for independent interpretations. Measure cold and reused-prefix runs separately, and record prompt processing, generation, time to first token, tokens and end-to-end latency including failed calls. Cache hits on identical prompts do not demonstrate reuse across requests.

Compare at least three arms: unrestricted architecture baseline, compact V3 single-call design, and G1 followed by D1. Evaluate G1 separately so an architecture failure does not conceal a correct goal. On staged failures, replay the same admitted goal or a supplied reference goal to separate interpretation from design. No hand correction earns first-submission credit. After development, freeze the chosen prompt and test independently authored requests without tuning against their results.

#### 7.3.4 Native validation and construction

Publish one versioned definition of each supported representation and use it for prompt generation, schema validation and native intake. Suggested experimental location: `experiments/application-goals/`; proposed native modules may include `application_goal`, `application_design` and `application_validate` after repository inspection. These names are proposals, not claims that files already exist.

Reject malformed or truncated JSON, invalid references, duplicate IDs, incompatible types, impossible state scopes and missing mandatory fields. Keep source-grounding checks separate from semantic checks. Permit only native semantic rules with clearly defined scope. Return different outcomes for invalid response, consequential ambiguity, unsupported semantic representation, missing provider, exhausted construction, and failed verification. Never silently change a user's meaning to make a plan executable.

Bind capability requirements to actual installed headers, documented APIs, platform and version constraints. For SpiralTile, establish a workable KDE Plasma 6 integration route, including native Wayland windows, before committing to a complete application design. Do not assume an out-of-process C++ executable can manipulate arbitrary Wayland windows. A minimal verified KWin adapter is permissible if consistent with the request's C++ preference; document the choice. Keep the portable core independent of KDE.

Carry obligation IDs from the source goal through the design, provider binding, emitted project and test receipt. Discharge an obligation only through a named checked property, verified provider guarantee or independent behavioral assertion. A component mentioning an ID is not evidence of implementation. A build passing is not evidence of behavioral completeness.

Retain the parent plan's native primitive/recipe search for supported subproblems, including explicit semantics and bounded expansion. Reuse verified component implementations where contracts match. For unsupported general algorithms, permit a bounded component-level native synthesis fallback (or a separately authorized model proposal under §7.0a) with a clear contract and tests; do not route an entire incomplete application to an unconstrained editor by default.

## 8. Implementation milestones and exit criteria

Perform the following as a staged experiment. Each milestone must preserve the protected regression route and produce reproducible receipts. Do not enlarge the corpus indiscriminately to hide planning defects. H-labels are the sole active milestone sequence; §11 maps retired A/M labels for traceability. Parallel execution is allowed only where dependencies and frozen input contracts/tests permit it. Track owners, prerequisites and feature flags in the experiment manifest. A pilot may fail and remain disabled without blocking the baseline path; mandatory admission/backfill, correctness and offline gates cannot be waived.

| Track | Start | Integration checkpoint |
|---|---|---|
| A — Acquisition | H0/H1, specification and usage mining pilot | H1b qualified staged generation; H6 scaling |
| B — Semantics and guided intake | H0/H5a in parallel, compact goal corpus/parser baseline and Specification Builder | H5b guided intake; H5 fresh-English and no-LLM end-to-end; H6 full-catalog category validation |
| C — Synthesis | H2 baseline; H2a/H2b refinement and scalability | H3/H4 validated construction; H4a missing logic |
| D — Emission/revision | H0 existing emitter audit; H3 lowering; H3a incremental revision | H4 integrated dashboard and revision |
| E — Verification | H0 sealed evaluator; H1 analyzer/CBMC pilots | Every milestone; H5/H6 matched evaluation |

First deliver a single vertical slice using one actual portable provider with real source, contract, projections, lookup, binding, source generation and independent execution. Next discover a composition of multiple providers without a supplied ordered plan. Then extend to a stateful subsystem and dashboard. Do not require completing the entire research backlog before running the first end-to-end experiment.

### 8.0 Integration checkpoints (reporting over existing H gates)

These five checkpoints summarize executable evidence, not new work queues or replacements for H prerequisites. Parallel tracks may finish out of order; report actual achieved scope. No checkpoint is earned by documentation, mock-only success or a supplied physical plan where discovery is required.

| Checkpoint | Governing H gates | Required integrated demonstration |
|---|---|---|
| I1 — Verified knowledge | H0, H1, H1a, H1b | Mine or bind a real source/API provider, classify, qualify, stage, index, retrieve and execute through the normal route; backfill accounting and source-yield pilot |
| I2 — Verified composition | H2, H2a, H2b, H3 | Discover unfamiliar multi-provider plan from fixed formal goals, emit and independently verify; dependency-aware selection and oracle controls |
| I3 — Verified application | H3a, H4 | Stateful dashboard and portable complementary subsystem, revision/rollback, manifest/resume and independent UI/event checks |
| I4 — Verified natural-language construction | H5a, H5b, H5 | Guided/native intake through ordinary application path with zero runtime LLM calls on supported tasks; distinguish user-assisted formal goals from autonomous English; H5c is a parallel transitional feature, not a native prerequisite |
| I5 — Verified scalability and generalization | H4a, H4c, H6 (H4b optional) | Transfer architectural patterns and novel logic, demonstrate measured corpus growth and search/qualification economies, test actual target-scale UI if reached; evaluate P levels separately |

Report each checkpoint with actual evidence, catalog/goal/source hashes, measured success, remaining gaps and rollback. H4a/H4c may contribute early, and H5a/H5b start at H0 as already specified. Do not delay an executable pilot until every source registry entry or target count is complete.

### H0 — Freeze and inspect the baseline

- Read both repositories' `AGENTS.md`, current experiment logs, manifests and the related direction plans. Inventory actual Tantivy index builders/query paths, SQLite catalog and pack schemas, Soufflé rule files/fact exporters and invocation mode, SWI-Prolog and native planner integration, and cvc5 usage. Determine which paths are active, legacy or experimental; pin versions and measure baseline search. Do not assume that general corpus retrieval already indexes bricks or that existing Soufflé rules discover compositions. Locate actual scanner, card export, picker, port planner and emitter entry points. Record existing support versus proposed support for source materialization and stateful application graphs.
- Pin actual active bundle, reviewed 127-card bundle, source revisions, compiler, model configuration (comparison arms only) and runner settings. Preserve historical defaults and verify effective configuration inside the child process. Inventory the current fallback router, model categories, stage contracts, service recovery and Colibri installation; freeze the pre-change ordering and routing tests before adding the final local category (§7.0a).
- Reproduce protected provider composition and report controls, including the immediate B63 ranking-citation/reader-grounding baseline (complete or isolate its defect without an unbounded report-only prompt-revision cycle). Re-run existing cross-file, one-brick and shared-needs controls as applicable (`./project-input/run-pilot`, `python3 tests/project/run.py`, `./mine-project shared`; verify actual commands and working directories first). Preserve historical commands/defaults, staged vs active separation and external corpus mount checks. Save the Colibri manual outputs, exact checkpoint and prompt versions (§7.3); do not score them as successful end-to-end construction. Keep the 100 historical requests as development/regression, not fresh acceptance.
- Seal independently authored held-out tasks, test oracles and grouped family splits before modifying construction rules. Separate application tasks from legacy report tasks.
- Inventory exact active versions, license, compiler compatibility, build/memory costs and offline installation path for existing and candidate dependencies (§10.1). Record baseline source/IR change and revision behavior, current parser failures, Datalog relation cardinalities and existing verification coverage. Set development-only resource thresholds and a matched test protocol before running the planned experiments. Assign tracks A–E and ensure independent evaluator access stays separate.

Inventory current acquisition gateways/approval policy, corpus drive resources, project manifest and checkpoint facilities, oracle/test isolation and source licenses. Establish ACQ seed registry schema, initial taxonomy/counting conventions and independent coverage probes; do not bulk-download before approval. Record actual baseline yield, or explicitly state unavailable.

**Exit:** working baseline receipts, a documented interface inventory, a reproducible experimental configuration, and untouched acceptance cases. If baseline results cannot reproduce, isolate the failure before attributing later changes to this update.

### H1 — Unified contract extraction, behavioural evidence, indexed lookup and deductive pilot

- Add a versioned compact contract view on a small pilot of approximately 10–20 real providers; include existing report providers, portable functions, at least one stateful class, and qualified event or lifecycle primitives if available. This is a proposed pilot size, not a catalog quota.
- Extend deterministic scanner export only where necessary. Compare extracted structural facts against independently checked source/build metadata. Add reviewed semantic annotations, formal predicates and materialization manifests. Preserve existing legacy cards and provenance. Establish the shared capability-gap export and receipt (§3.2); test a missing provider distinctly from an unsupported semantic or planner failure. Demonstrate both native extraction and library-adapter routes as supported.
- Produce all mandatory projections from one qualified package: Tantivy documents, SQLite rows and Soufflé facts; add a minimal versioned vocabulary and a small rule set for typed candidate edges and prerequisites. Reuse existing tools; compare against direct SQLite/native lookup. Retrieve contract summaries without loading source bodies. Resolve implementation by content digest only when needed.
- Implement one versioned probe family and property registry slice (§4.7–4.8) for the pilot; collect fingerprints and evidence for new and existing providers, including a same-signature behavioural discrimination fixture and at least one state/event trace if safely supported. Test normalized outputs, reproducibility, property status, unsupported probe handling, conflicting observations and projection consistency. Demonstrate example-based candidate retrieval without a name match. Do not require unproved mathematical laws as a condition of admission where not relevant.
- Exercise the complete new-mining admission gate and simulate backfill on existing providers. Check missing/stale index generation, false synonyms, unknown units, multiple mandatory inputs, unseeded cycles and qualified-vs-quarantined candidates. Verify incremental and clean projections agree.
- Test overloads, aliases, missing helper closure, mismatched units, private state, unknown side effects, incompatible environment and contract/source hash mismatch. Include valid but semantically different providers with identical C++ signatures.

Pilot registry-to-job-to-provider flow on the existing 10–20-provider scope; include a real documented API adapter, a direct extraction control and source/metadata approval/rights checks. Add faceted classification, coverage projection and first queue checkpoint/retry/cancellation control. H1 exit also requires a reproducible registry and provider evidence linkage; no inflated counts.

**Exit:** repeatable contract extraction from pinned input, verified manifest-to-source round-trip, relevant provider retrieval at a declared candidate budget, and seeded invalid or unknown-required properties rejected. At least one real provider follows the ordinary planner/emitter path using the new view. No new wrong acceptance in protected tests.

### H1a — Specification, usage and verification pilots (tracks A/E)

On the pinned H1 pilot, implement the compact evidence schema, refinement vocabulary, parametric types and effect/identity model. Run a small manually reviewed reference set and compare native structural/probe extraction against optional Daikon instrumentation; include contradictory likely invariants. Pilot CBMC on a supported portable function and a stateful bounded example, with a seeded violation, explicit unwinding/unknown checks and comparison to native tests. Use libFuzzer or existing equivalent for independently specified safety and behavior checks. Extract real upstream call-site slices into candidate recipes with source provenance and test an independently validated transfer. Pilot protocol inference on one resettable stateful component, comparing a simple trace reference and LearnLib if compatible. Check unsafe-to-probe and unavailable-source cases. Collect property-signature bitsets with evidence tiers and compare compact lookup against full fingerprints. Publish only qualified claims; mark experimental fields pending for the remainder. No new external tool becomes required just because it runs once.

Run the matched source-yield and progressive qualification pilots (§4.13.5–4.13.6), including shared family harness cost and independent behavior. Pilot goal-derived oracles on fixed typed goals, seed a behavior-changing executable mutant, and demonstrate that the independent checks reject it. Publish actual throughput and unresolved claims; optional analyzer failure is not an excuse to skip mandatory verification.

**Exit:** a real provider demonstrates the complete evidence package and ordinary planner/emitter path; at least one valid inferred property or usage pattern is independently confirmed, false claims are rejected, and tool cost/coverage is recorded. If a candidate tool is unsuitable, preserve native assessment and record the rejection. H1b processes every provider under the adopted contract version; later promoted analyzers trigger a tracked backfill of relevant pending fields.

### H1b — Backfill and publish a consistently enriched catalog

After the pilot proves the shared representation, apply §4.5 to the entire actual existing inventory in batches, preserving pinned legacy routes. Integrate the same metadata generation into the ordinary new-brick mining pipeline before bulk expansion. Produce an itemized migration ledger and generation manifest; reconcile every legacy provider and all derived indexes, including archived versions pending reactivation. Test interrupted export, stale rule/vocabulary digests, duplicate providers, rollback and independent qualification. No unlabeled or partially qualified provider may silently enter the new verified search path.

Backfill every retained provider with classification/registry provenance and applicable fields; reconcile old source identifiers and unknown rights/evidence without inventing metadata. Validate primary family counting and many-to-many membership, synchronized category/coverage views, clean versus incremental equality and staged activation. Archived pending providers cannot silently count as newly qualified.

**Exit:** full inventory accounting and enrichment processing; every provider admitted to the new route has applicable qualified fields, a matching lexical document, structured rows and Datalog facts, plus a versioned fingerprint/property assessment with explicit evidence, unknown or not-applicable status. Every retained existing provider has been processed and accounted for under the same enrichment policy. Unresolved semantic evidence remains explicitly pending; protected deliveries remain available and pass. The same unchanged input regenerates equivalent index/fact content. Atomic activation and rollback are demonstrated. H2 may begin on the pinned qualified pilot while backfill continues in isolated staging, but no general rollout or indiscriminate corpus expansion precedes this gate.

### H2 — Deterministic planning with fixed goals

- Introduce the smallest useful native schema compiler for a typed portable subsystem, such as tree/state operations or a data collection pipeline with bounded history. Supply independently authored, fixed admitted goals to isolate construction from natural-language errors.
- Reuse existing port planning and logical planning interfaces. Add only the IR/control constructs needed by the selected tasks; initially support calls, typed values, branches, sequence and explicitly owned state. Test an application subgoal requiring multiple operations, not simply a known provider invocation.
- Compare direct existing physical handoff against native search from the same obligations. Run the retrieval/inference ablation in §9.1a with the same catalog and planner/emitter. Test backward prerequisite discovery where essential providers do not appear in the lexical top-k; require all mandatory inputs and correct scope/ordering. Compare Soufflé-derived relations with an independent direct/native reference on small fixtures. Require provider alternatives, recursive dependency resolution, explicit unsupported-goal diagnostics and a deliberately incompatible first-ranked provider that forces backtracking.
- Test opposite-order semantics, incorrect state identities, same-type/different-meaning ports, missing prerequisites, and a removed required provider. If another genuine solution exists after removal, record it as alternative coverage rather than forcing a failure.

Freeze goal-derived expected behavior before candidate discovery. Test missing foundational construct versus provider gap. Record dependency constraints and canonical attempts; compare actual retrieved/selected providers, not a task-name recipe.

**Exit:** native search discovers and binds a valid composition without a supplied physical plan or model call on several development tasks, deterministically replays it, and rejects seeded invalid compositions. At least one held-out combination of known primitives passes independent tests. A replay of an already solved ordered plan alone does not pass this gate.

### H2a — Behaviour-directed search and scoped negative knowledge

Use the pinned H1/H2 corpus. Implement exact/example-based fingerprint lookup, applicable property filtering and the scoped negative ledger. Freeze separate ablations for fingerprints, properties and ledger reuse. Demonstrate same-signature disambiguation, correct rejection of a witnessed exact case, and safe retention of unknown cases. Run cold and warm searches on repeated incompatible bindings and test stale entries, changed contracts, different environments, unrelated goals and timeouts. Require deterministic receipts and no new false exclusions against exhaustive small reference searches. Do not make negative knowledge or fingerprint ranking mandatory until there is measurable benefit; attached evidence remains mandatory.

**Exit:** measurable retrieval or search improvement on fresh development combinations at equal budgets, no new wrong accepts or unjustified pruning on negative controls, full evidence provenance and invalidation. If a feature fails, disable its reasoning path but retain valid collected evidence.

### H2b — Research-guided hybrid planner and complexity controls (track C)

Using the same fixed goals/catalog as H2, add formal pre/postcondition entailment and effect/identity state (§5.9). Compare native baseline to a bidirectional search variant, then abstract type/provider binding, then top-down/bottom-up subgoal synthesis. Introduce each individually behind a flag and compare the selected combination. Implement progressive widening, lazy expansion, memoization, scoped conflict learning and shared budgets. Test a counterexample-guided abstraction refinement only after defining a sound or ranking-only abstraction; compare against direct concrete search with an exhaustive small reference. Profile Soufflé and evaluate query-specialized/compiled alternatives; do not materialize all pairs. Demonstrate same-type/different-meaning rejection, comparator identity, mutable resource versions, template constraints, missing dependency, and a valid solution outside the first batch. Measure cold/warm behavior, irrelevant-corpus growth and depth independently (§9.1c). Optional SyPet-inspired search is only an alternative within the same interface if baseline traces justify it.

Evaluate whole-project dependency preferences with matched controls (§5.10.1), including a necessary additional dependency and incompatibility/backtracking. Reject false pruning and dependency conflicts.

**Exit:** the selected search variant yields more independently correct compositions or equivalent verified coverage at lower cost with no new wrong acceptance; safe widening and failure distinctions demonstrated; no hidden concrete plan or model calls. Preserve existing search if the hybrid fails. Do not activate unsound pruning or impose a new global planner dependency on the protected report route.

### H3 — Hybrid assembly and emission

- Materialize selected real implementations through the existing export/assembly path where possible. Extend the emitter with a small set of IR-driven integration operations, build manifest and source accounting. Keep stored provider source immutable.
- Demonstrate a multi-translation-unit project integrating independently qualified modules. Include typed data transfer, an adapter if needed, explicit resource ownership, cleanup, and an error path. Build and exercise actual providers.
- Add integration-specific negative controls: duplicate symbol, missing dependency, conflicting library settings, wrong unit, incorrect lifetime and unhandled error. Exercise the diagnostics rather than simply fixing the seed fixtures manually.
- Measure source reuse by role and manifest, and emitted glue by construct, not just raw lines. Record normalized source hashes, compiler output and independent behavioral results.

Emit dependency lock and project manifest with mapped obligation/oracle receipts, licenses and source ownership. Exercise independent acceptance and negative seeded integration defects, not just compilation.

**Exit:** a deterministic native plan builds and passes independent integration tests using stored implementation plus emitted glue. Protected regressions pass. The same input yields the same normalized source manifest. No unqualified source or untracked manual edits enter the accepted path.

### H3a — Typed lowering, incremental generation and revision infrastructure (track D)

Add explicit legal lowering stages, source maps, generator unit tests and reviewed snapshots. Implement semantic wrappers/adapters for one role/unit conflict, RAII lifecycle rules and a typed mapping/configuration example using existing provider API contracts. Demonstrate compiler rejection of a wrong wrapper and meaningful diagnostic mapping. Build the incremental dependency ledger initially on extraction/index and emitter stages, including transitive header changes, interface unchanged but implementation changed, rule update, deleted artifact, interrupted run and clean/incremental equivalence. Preserve canonical source and stage manifests; test bounded caches and rollback. Extend revision to unllm-generated portable subsystems before full GUI revision. Use source mapping and independent acceptance receipts rather than making compiler messages the sole specification.

Implement durable job state, resume, cancellation, no-progress guards and accepted/staged separation (§5.12.1, §6.4.1). Exercise forced interruption, incompatible resume and rollback while preserving manual user code and spent budget.

**Exit:** unchanged canonical outputs are reused correctly, affected evidence is invalidated, and updated output agrees with a clean run. A revision retains unaffected source, preserves mandatory behavior and passes all independent checks. No manual overwrite or hidden generated-source edit. Complete real GUI revision at H4.

### H4 — Stateful desktop application experiment

Use the system monitor as the first application benchmark because it has independently observable behavior, reusable data providers and meaningful event/lifetime requirements. Start with a small portable core and verified Linux GUI adapter, then extend to a complete live dashboard. The actual user goal and evaluator determine mandatory features; CPU/RAM graphs and GPU temperature are a useful reference case, not a fixed assumption for all tasks.

- Stage 1: sampled metric → bounded history → independently checked result using simulated data and a deterministic clock.
- Stage 2: connect at least two separate metrics to GUI displays, including a timer, invalid-sample handling and controlled shutdown; verify each graph receives the correct unit and series.
- Stage 3: substitute real qualified system adapters, exercise live updates, and add GPU temperature when a supported and verified provider/environment is available. Missing hardware or provider is a diagnosed gap, not a fake measurement. Keep UI integration distinct from portable metric logic.
- Stage 4: transfer to another stateful application family, including the portable SpiralTile control below; also exercise a non-GUI stateful program and a distinct algorithmic family in H5/H6. Vary task structure as well as values; do not tailor recipes solely to the monitor.
- Stage 5: revise an accepted dashboard through goal deltas (e.g. add GPU temperature where not already present, change sampling cadence, remove one series); verify unchanged obligations and source preservation, correct teardown, and clean/incremental equivalence. Produce a compositional verification receipt and compare cold/warm revision costs. Include a rejected conflicting change and rollback test.

**P7 baseline before corpus expansion.** After the first verified Stage 5 dashboard revision and rollback, have unllm produce a patch for a real maintenance issue in its own repository using the current qualified corpus. Track E can select the issue and freeze the checkout, structured task and independent acceptance checks now. Record the first submission and the result after GPT review before broad H6 expansion. An unsupported build or a rejected patch is a valid baseline. Follow [§9.1e](#91e-self-maintenance-of-unllm).

Verify stateful/GUI requirements with the independent oracle route; exercise seeded wrong-series, missing event, invalid state update and shutdown mutants with buildable cases. Include an interrupted multi-component construction and verified revision receipt. Full acceptance requires all mandatory oracle obligations discharged.

**Exit:** a fully scoped application builds, launches, updates and shuts down correctly; independently withheld behavior checks pass without a runtime LLM when supplied an admitted goal. A second, structurally different fresh subsystem demonstrates composition transfer. Any unsupported mandatory feature blocks full acceptance.

**Complementary portable tiling-tree and controller control (may start in H2, not a prerequisite for the dashboard).** Freeze independent C++20 tree semantics: insert into an empty tree, split a specified leaf, remove and promote its sibling, compute rectangles, swap leaves, adjust ratios, flip orientation and equalize under an explicitly declared meaning. Check duplicate IDs, invalid ratios, root removal, rounding, non-overlap and layout coverage. Compare the normal pipeline with direct Qwen C++20 generation in the separately authorized comparison arm under identical independent tests, tool access and repair budgets. A supplied design/goal replay isolates design and assembly; it earns no fresh-English credit. Exclude the original JavaScript implementation from the from-English arm; a separately labeled source-porting arm may use it.

Then build a portable controller with independent desktop/display-pair tree keys, registry including floating windows, eligibility/configuration policy and mock platform adapter. Exercise create, close, activate, resize, scope moves, float/re-tile, tiling and terminal-only toggles, reserved work area, and controller-initiated versus user geometry changes. A passing mock is not a delivered KDE/Wayland application; actual KWin interface and supported environment checks are required before a real-integration claim (§7.3.4). This retains A2/A3's detailed acceptance controls while avoiding two competing first-application tracks.

### H4a — Typed sketch transfer and counterexample-guided refinement

After ordinary H2/H3 composition works, prototype a small sketch family and a separate bounded refinement arm. Sketches must generalize across multiple tasks and expand to the existing typed IR; reject invalid bindings, unfilled holes, incorrect state scope and lifecycle. Compare primitive-only/recipe-only search with the added sketches. In the refinement arm, use existing cvc5 only in its verified theory/domain or a legitimate development verifier; demonstrate an invalid candidate eliminated by a valid counterexample and an independently accepted alternative. Test solver unknown, witness mismatch, limits and evaluator isolation. Keep budgets shared and meter actual total cost. These experiments may start on portable subsystems before the complete dashboard is finished, but cannot replace H4's end-to-end gate.

Qualify initial architectural sketches from real usage/accepted plan evidence (e.g. producer–consumer and event/lifecycle or state machine), expand to normal IR, test shared constraints and independent cross-family transfer. Compare against primitive-only search at equal budgets; do not count patterns as mined primitives.

**Exit:** independent fresh transfer or efficiency benefit for each enabled mechanism, no hidden repair/manual plan, no new wrong accept or leaked held-out evidence. Unsuccessful experiments remain off by default.

### H4b — Optional pure-IR equivalence experiment

Only if traces establish redundant exploration of equivalent computations, compare bounded native rewriting/canonicalization against a scoped equality-saturation prototype (§5.8). Pin rewrite semantics, cost model and resource limits. Verify wrong-domain, overflow, floating-point and side-effect counterexamples; compare candidate coverage, cost, emitted correctness and memory at equal budgets. Do not introduce unapproved dependencies or broaden to mutable state. Apply the V4 dependency decision process (§10.1).

**Exit:** enable only if it demonstrably improves valid construction coverage or resource cost while preserving all protected behavior. Otherwise retain the native planner and document why. Not a prerequisite for the ordinary application experiment or migration.

### H4c — Missing computational logic and offline abstraction learning (track C/A)

Use a qualified bounded expression grammar with cvc5/SyGuS or native enumeration to synthesize missing predicates, adapters and state updates under fixed goals. Demonstrate genuinely absent implementation rather than a retrieved function renamed as synthesis. Test machine-arithmetic boundaries, invalid solver result, unknown, unsupported grammar, independent examples and combination with real stored providers. Extend to bounded loops/recursive fragments only after an explicit IR and independent termination/behavior checks. Compare a FrAngel-inspired task-local partial-fragment arm and a Duet-style decomposition arm when the grammar supports them. In parallel, evaluate mined usage recipes and Stitch discovery against primitive-only search; review contracts, verify substitutions and hold out whole task families. Optional compact search ranking requires evidence of search selection, not unavailable semantics, as bottleneck.

**Exit:** an unseen supported computational goal is synthesized and integrated without raw model-written source or a hand-supplied algorithm; independent behavior and proof scope recorded. Each learned routine requires independently demonstrated transfer and rollback; no unqualified partial fragment enters the corpus.

### H5a — Semantic interpretation pilot (start at H0; track B)

Implement the §7.1 comparison in parallel with mining and planner work: pin actual current interpreter, build independently reviewed formal goals and canonical/paraphrased training data, evaluate a compact grammar/ranking alternative and clarification mechanism. Use family-held-out fresh English, goal/constraint fidelity checks, unknown/unsupported and out-of-catalog goals. Feed saved goals into the native planner to isolate interpretation versus construction. Preserve G1 independence and track runtime model calls. This pilot need not wait for H4, and no full model replacement is approved without its own matched results.

**Exit:** calibrated comparison of native/compact and existing model-assisted intake, including wrong goals, correct clarifications, unsupported cases, resource use and downstream verification. Enable only demonstrated supported scope. H5 remains the actual integrated end-to-end no-LLM gate.

### H5b — Interactive Specification Builder (track B/D; start with H5a, integrate before H5)

- Audit existing UI, goal editor, session persistence and application revision interfaces; adopt the smallest compatible native frontend extension. Freeze the typed draft/decision schema and wire G1, guided answers and Expert import to the identical goal validator.
- Implement the versioned category/feature/question projection with H1/H1b, including new-mining and full retroactive accounting (§4.12). Exercise with the actual pilot generation without using pilot app names as permanent dispatch. Build a browsable/searchable hierarchy, ranked category cards, cross-category/custom paths, explicit coverage advisories and reactive question selection. Test long-tail and irrelevant distractor categories as the catalog grows.
- Build the responsive UI with Quick/Guided/Expert mode switch, dynamic panels, typed controls, conditional dependencies, review/approval, editable summary, local draft save/resume and goal deltas for revisions. Use the same canonical goal/validator in every mode. Include accessible layout and keyboard tests; no runtime model calls for generating/rendering questions. Preserve explicit unsupported requests and source provenance.
- Run S3–S5 (§9.1c) before promotion. Freeze independent user intents and answer policies; compare single-turn English, targeted clarification, Guided and Expert with the same downstream planner, accounting for additional user information and time. Measure true intent resolution, wrong confirmations and burden; do not count a fixed expert goal as autonomous English success.

Exercise user-facing licensing/distribution preferences and expected-behavior questions only when relevant. Validate unsupported-intent preservation, exact obligation mappings and oracle revision on changed answers; use full-corpus classification/coverage projections rather than static category counts.

**Exit:** the complete flow from ordinary English through category discovery, conditional questions, confirmation, frozen goal and ordinary build/verification works on multiple structurally distinct development tasks; unsupported custom requests are retained; invalid/contradictory drafts cannot pass; incremental and clean validation agree; modes preserve answers and the original goal. Provisional UI validation is allowed on early generations, but the intended full-corpus guided product is not considered scale-qualified until H6. Any unsupported mandatory feature remains an explicit gap rather than an apparently successful build.

**Post-delivery acceptance test.** Exercise the feedback loop in §7.1a.2 on a runnable program. Have a tester report a reproducible bug through **No**, show that the new regression check fails on the delivered version and passes on the revision, and rerun the prior behavior checks. Have the tester retry the revised program and select **Yes**. Verify that the project records which version they accepted and can be reopened for another change.

### H5c — Final Colibri fallback (transitional route; start after H0)

Implement §7.0a in the existing generative-step router. This small integration may proceed independently of the full corpus expansion and must not block native construction or guided intake. Keep earlier model categories and relative order intact; append Colibri as the final local category. Use pinned mock controls, an explicitly authorized local end-to-end smoke test on a supported stage, and a matched existing-chain versus extended-chain comparison. Preserve strict no-LLM and local-only modes, shared budgets, cancellation, attempt receipts and common acceptance gates. Report actual installation/backend limitations instead of hardcoding an unverified endpoint. Keep the original router behavior available for rollback.

**Exit:** all ordering, stop, skip, recovery, invalid-result, cancellation and native-mode controls pass; the actual local adapter is shown to handle at least one supported stage with validated output on a qualified host, or the unavailable condition is explicitly reported and the feature remains gated. No automatic provider runs after Colibri. No change to the mandatory native independence gate in H5.

### H5 — Fresh-English comparison and runtime independence

**P7 maintenance routing.** The structured H4 trial stopped at CLI dispatch with `Unknown field: checkout`. Preserve its 0/1 result. Route a bounded maintenance request from the ordinary CLI into the existing checkout. Qualify the route on a public development issue. The run receipt must show which source unllm inspected, how it located the owning code, which catalog it searched and the outcome of its own patch attempt. If it emits a diff, save the first submission, invoke the normal build and apply the independent checks and GPT review in [§9.1e](#91e-self-maintenance-of-unllm). Record who implemented the routing fix so that only patches produced by unllm earn self-maintenance credit. Brick-miner continues acquisition and qualification in parallel.

Once the route qualifies, pin the builder and rerun the frozen H4 task from its original checkout with the old catalog. Record this separately from the original baseline. For the H5 pilot, give the ordinary CLI a fresh maintenance issue in English and score its patch using the same review protocol. Record the first stage that prevents delivery if the CLI cannot produce a patch.

**Optional self-maintenance on real V5 issues.** When an issue fits an existing repair capability and has an independent acceptance test, give unllm one bounded attempt through the ordinary CLI. Save its first patch and run the normal build, acceptance tests, protected regressions and independent review. If the attempt fails, record the first blocker and continue the ordinary V5 fix. Compare total time and model usage with the direct fix, including setup, failed attempts, review, rework and fallback. Label estimates when a direct comparison is unavailable. Keep the workflow optional until it shows repeatable savings at the same acceptance standard.

**First reusable repair pilot.** Use a public development issue where an existing handler is missing from dispatch. Give unllm the observed failure and expected behavior. Have it trace a working sibling case, locate the appropriate handler, generate a candidate edit and test it. Attribute repair machinery and code supplied by Codex or a human separately from unllm's patch. Freeze the repair mechanism, then let the independent evaluator select a second issue in the same family. Give only the issue through the ordinary CLI, withholding the target file and prescribed edit. Score acceptance, regressions and total effort on that second issue. Use recurring V5 failures to select subsequent pilots.

Credit an accepted project fix as self-maintenance. Award recursive self-improvement credit when an unllm-authored change improves the resulting builder on unseen downstream tasks in the matched comparison defined in §9.1e.

- Run the G1/V3/unrestricted and staged G1/D1 prompt comparisons in §7.3 and the parallel non-LLM intake and guided UI controls. For native or model-assisted initial intake, keep the goal independent of the brick dictionary and physical architecture. Catalog grounding belongs after G1. Track assumptions and clarification decisions.
- Run the matched comparisons below. Diagnose the source of failures by replaying the identical saved goals through each applicable native configuration; separately evaluate ordinary fresh-English entry points.
- Evaluate a deterministic/self-developed semantic intake on the supported goal fragment without any runtime LLM. Unsupported requests must yield explicit diagnostics or clarification, not fabricated goals. Preserve full user obligations even when outside the supported fragment.

Score specification-derived oracle adequacy independently of goal/plan accuracy. Report P1–P6 demonstrated scope separately, with user-effort and fresh-English distinctions; P7/P8 require separate matched evidence, not inference from pilot success.

**Exit:** measured reduction in runtime model work per verified delivery and a net gain in correct fresh first-submission delivery or an experimentally justified equivalent-delivery efficiency improvement, with no new wrong accepts and no lost protected successes. Promote only the demonstrated scope. Model-assisted results are transitional; the long-term offline no-LLM route requires its own passing results.

### H6 — Expand coverage only where useful

**P7 follow-up after corpus expansion.** Score the comparison once the H5 maintenance route qualifies and the first expanded catalog is promoted. Use the same pinned, routing-capable builder for both catalogs. Run the frozen H4 task from its original checkout with each catalog, then repeat the pair on an unseen, independently selected maintenance issue. Within each pair, hold the task, checkout, toolchain, tests and review budget fixed. Count failed repairs in the results. If dispatch prevents inspection or catalog lookup, report the routing failure separately and leave the corpus effect unmeasured. Report whether expansion changed the fraction of mergeable patches or the assistance required. Repeat at later measured catalog checkpoints under [§9.1e](#91e-self-maintenance-of-unllm).

For each paired maintenance result, record whether an added brick enabled a previously blocked repair, reduced total repair effort, or produced no measurable difference. Identify the brick used when attributing a gain to expansion.

Use missing-capability reports to prioritize mining and composition improvements. At each promoted snapshot refresh the complete category, feature and decision views, compare incremental and clean projections, and measure guided UI discovery, relevant question recall, latency and usability. At the intended ~10k distinct qualified-capability generation run the product-scale acceptance tests in §7.1a; if target scale is not reached, explicitly report the remaining gap. No permanent pilot-only category list or hard-coded questionnaires. Continue the earlier proposed nested catalog snapshots (roughly 500, 1,000, 2,500, 5,000 and ultimately 10,000 distinct verified capabilities) only after marginal benefit and cost are demonstrated. Preserve deterministic builds, provenance, offline storage and qualification rules. Measure retrieval noise, search expansion and memory/disk cost as the catalog grows. Run the explicit three-axis scaling protocol in §9.1c on every promoted checkpoint; establish a bounded CPU-first budget and predeclared thresholds. Add learned recipes through the existing offline discovery and review route, not automatically from unverified generated plans. Each batch uses the same mining-time contract/usage/property/provenance assessment and retroactive migration for new schema or promoted analyzers. Stop indiscriminate mining when planner/semantic limitations dominate rather than hiding them with more entries.

Before promoting a new acquisition cycle, demonstrate a fresh admitted goal with a real capability gap, mine and qualify the missing capability without modifying that admitted goal, rerun the ordinary path, and independently verify reuse on at least one structurally different fresh task. Keep recipe learning and mined-primitives counting distinct. Separate fixed-goal causal evidence from fresh-English delivery; use identical model, planner, emitter and verification budgets for the causal comparison. Compare qualification throughput and human intervention on identical sources/checks against the previous method. Record marginal utility/cost and a plateau as a valid outcome.

Use approved source registry and coverage-driven persistent scheduler with foundational, demand-driven and exploratory streams. Publish each batch’s distinct-capability yield, worker-hours, manual review, dependency/rights status, qualification and coverage matrix; compare category allocation against measured blockers rather than force quotas. Run resume/interruption and resource-cap controls at realistic scale; measure oracle coverage, mutation adequacy and long-running progress. Evaluate independently authored tasks by P level and actual catalog size; stop if qualification economics, reliability or coverage gates fail.

**Exit:** each promoted catalog snapshot or planner extension demonstrates new transferable verified coverage or a measurable efficiency gain without regression. Stop or revise expansion if added contracts increase search cost without corresponding benefit. No specific brick count establishes general programming competence.

## 9. Controlled evaluation design

The primary experiment should isolate **who constructs the physical plan** from **how implementation is materialized**. Use the same pinned providers, supported semantic vocabulary, toolchain, test obligations and target environment wherever feasible. Do not grant the native arm hidden oracle plans or the model arm unsupported APIs. Report unsupported arms and failed runs rather than dropping them.

| Arm | Logical/physical plan | Implementation route | Question |
|---|---|---|---|
| A — current baseline | Existing model-assisted plan/design and existing physical binding | Existing emitter path | What does today's route actually deliver? |
| B — fixed-plan hybrid | Saved admitted physical plan; diagnostic only | Stored modules + IR-driven connective emission | Can the assembly/emitter integrate correct bindings independently of discovery? |
| C — native hybrid | Same admitted goal; native contract search and schema compilation | Same hybrid path as B | Can native search discover the plan rather than replay it? |
| D — placement-only control | Same validated bindings on eligible tasks | Only direct module placement/build, with no new connective code or privileged manual glue | Does connective emission add actual integration capability? |
| E — native fresh-English | Same goal-intake policy as comparison baseline; native downstream planning | Same hybrid path as C | Does removing model-authored physical plans improve end-to-end verified delivery? |
| F — offline independence | Non-LLM goal intake and native downstream planning | Same hybrid path as C | What portion of fresh natural language can the system actually handle without a runtime LLM? |

A pure emission/synthesis arm may be added for tasks fully supported by the native primitive vocabulary, but only if implemented fairly and separately metered. Do not compare it by asking an LLM to generate raw C++ and call that an equivalent native emitter. B is an upper-bound diagnostic for the selected assembly inputs and earns no first-submission or independent planning credit. D may be inapplicable when orchestration is indispensable; report this explicitly and preserve the full denominator. For paired planning tests, compare native and model-authored plans through the identical hybrid emitter when possible, in addition to A as the deployment baseline.

### 9.1 Test families

Use the following categories with independently defined behavior and discrimination cases:

- Existing protected reports, including scope/order pairs and known reader connection controls from the parent plan.
- Portable computational subsystems requiring multiple capabilities, including novel combinations of existing primitives.
- Stateful applications: identity, ownership, state transitions, lifecycle, error paths and event cycles. Development families include undo/redo text editor, bounded file synchronizer, timed system monitor, image conversion utility, HTTP service and portable SpiralTile; include simple, infeasible, ambiguous and single-constraint contrast pairs. Use independently authored structurally distinct applications (including a non-GUI stateful program and another algorithmic family) for transfer; do not tune on the acceptance set.
- Cross-module GUI integration with independent observable checks, including real and simulated data paths.
- Clarification cases, unavailable providers, incompatible environments and intentionally impossible obligations.
- Entire task families withheld from development, contract mining targeted by tasks, recipe discovery and prompt tuning.

Seal the acceptance corpus and evaluator before tuning. Keep equivalent task variants and component subgoals in the same split. Do not let miner acquisition or recipe learning inspect held-out task solutions. Development tasks may guide acquisition; label them accordingly.

### 9.1a Retrieval and deductive inference ablation (fixed corpus)

Before enlarging the corpus, freeze a qualified enriched generation and use independently annotated subgoals, candidate provider sets (including alternative valid providers) and full acceptance tasks. Compare the following cumulative configurations, keeping goal intake, planner, emitter, budget, provider pool and tests identical wherever possible. The first arm intentionally exposes only labels/legacy retrieval to isolate metadata benefit; do not remove qualification or final correctness checks from any arm.

| Arm | Search inputs and reasoning | What it isolates |
|---|---|---|
| R0 | Existing label/card retrieval | Actual baseline |
| R1 | Tantivy fielded descriptions, aliases, usage examples and categories | Lexical enrichment |
| R2 | R1 plus exact SQLite contract/semantic port/effect/environment lookups and filters | Formal typed retrieval |
| R3 | R2 plus Soufflé compatibility/prerequisite inference, backward candidate discovery | Incremental deductive benefit |
| R4 | R3 plus reviewed indexed recipes | Reusable higher-order compositions |
| R3-native | Same facts and semantics as R3, direct indexed SQLite/native traversal without additional Soufflé inference | Whether the existing Datalog engine improves cost/coverage over equivalent native logic |

Include fresh paraphrases, same-signature/different-meaning providers, non-obvious dependency chains, missing providers, competing valid providers, cyclic dependencies, multiple mandatory ports, incompatible targets and exact-ID retrieval outside top-k. Compare both fixed admitted goals and separate fresh-English runs. Record recall@k/precision@k for annotated subgoals (accept multiple valid alternatives), all-required-provider or equivalent-plan coverage, dependency discovery, false inferred edges, candidate count, plan success, wrong accepts and query/index build time. Evaluate quality at equal candidate and planner budgets. Include an exhaustive small-corpus reference to detect unsound pruning. Pin scoring, vocabulary, rule and index versions. Do not conflate improved retrieval recall with verified application delivery. Promote Soufflé extensions only if they add measured useful coverage, explainability or efficiency without sacrificing correctness; if equivalent native lookup wins, retain it and keep the existing Soufflé checker. Do not tune against held-out families.

### 9.1b Additional behavioural and search ablations (retained V3 controls)

Use the selected V2 configuration on the same pinned corpus and admitted goals. Collect all metadata for comparability, but expose only the permitted evidence to each arm; preserve independent verification and existing correctness checks in every arm. First test one change at a time, then the selected combination. Do not stack all new mechanisms and attribute any gain to a single one.

| Arm | Change relative to matched control | Key diagnostic |
|---|---|---|
| B0 | V2 selected retrieval/planner | Baseline |
| B1 | Behavioural fingerprints in retrieval/ranking | Same-signature discrimination, example retrieval, false exclusions, probe cost |
| B2 | Evidence-qualified formal properties in matching/pruning | Valid plan coverage, rule soundness and reduction in expansions |
| B3 | Scoped negative ledger (cold and warm separately) | Repeated invalid work avoided, invalidation and context safety |
| B4 | Typed sketches alongside existing recipes | Held-out structural transfer, expansions and unfilled holes |
| B5 | Counterexample-guided refinement on supported fragments | Valid witness rate, iterations, total cost and independent success |
| B6 | Native bounded rewrite/canonicalization vs optional equality saturation | Equivalent alternatives, valid extraction, node growth and resource cost |
| B7 | Selected independently justified changes combined | Net correct delivery and total runtime/qualification cost |

Include identical-label/same-signature different-behaviour providers, observed fingerprint collisions, insufficient samples, out-of-domain probes, nondeterministic contexts, mathematically false laws, changed provider versions, reusable and nonreusable failed contexts, unseen sketch structures, counterexamples distinguishing two plausible plans, and rewrite applicability boundaries. Reserve hidden provider variants and task families before designing probes/rules/sketches. The evaluator's held-out inputs and outputs never enter fingerprints, negative caches, search refinement or offline learning during scoring. Where a user explicitly supplies examples, include those as legitimate planner input in all arms. Separate cold search from warm reuse; reset caches for matched runs, use a frozen pre-evaluation training ledger for persistence experiments, and report any allowed in-run refinement separately. Count true impossible cases separately from unknown/exhaustion using an exhaustive reference for a small supported fragment. No benchmark-specific shortcut or false proof can earn credit.

### 9.1c Research-informed planner, mining, emitter and semantic ablations

Do not run a full Cartesian product of every feature. Use paired controlled development pilots, select independently justified changes, then freeze the combined configuration before fresh acceptance. Keep the same admitted goals, catalog, compiler, evaluator and resource budget for planner comparisons. For acquisition, compare the same source sample and independent qualification controls. Report excluded/unsupported tasks explicitly.

| Experiment | Control vs proposed mechanism | Primary measure / guard |
|---|---|---|
| P1 | Existing native search vs bidirectional effect-aware search | Verified fixed-goal success, expansions, conflict validity |
| P2 | Concrete provider/type enumeration vs abstract/lazy binding and refinement | Same eligible semantics, valid coverage, memory, spurious candidates |
| P3 | Direct goal search vs typed top-down decomposition + bottom-up enumeration | Unseen composition success, subgoal count and shared-state correctness |
| P4 | Progressive widening, lazy dependencies, memo and conflict reuse individually | Effective branching, total work, exact invalidation, no false pruning |
| P5 | Unrestricted compatible relations vs demand-driven Soufflé/native lookup | Result equivalence, tuple counts, p95 inference time and memory |
| M1 | Native probes vs optional Daikon and compact property signatures | Qualified useful properties per CPU/review hour, false claims and same-signature retrieval |
| M2 | Manual protocol evidence vs trace/active learner | Held-out transition accuracy, coverage, false acceptance and cost |
| M3 | Single-brick extraction vs upstream usage mining | Qualified reusable recipes, transfer, false ordering, provenance |
| V1 | Existing checks vs CBMC/fuzz/model pilot | Seeded defects detected, false alarms, unsupported scope, verification time |
| E1 | Current emitter vs staged typed lowering/semantic wrappers | Valid source, seeded wrong-type rejection, independent behavior |
| E2 | Clean vs incremental generation and revision | Equivalent canonical output, reuse, invalidation, regression and cost |
| S1 | Existing ACE/ERG/active intake vs compact semantic parser | Fresh goal fidelity, correct clarifications and wrong accepts |
| S3 | Single-turn natural language vs targeted clarification vs Guided vs Expert formal goal | Independently scored intent fidelity and verified delivery; count user time/questions separately; equal downstream construction budgets |
| S4 | Flat/static category/question control vs full-catalog indexed adaptive discovery | Category and applicable-question recall, irrelevant prompts, custom-intent preservation, p95 interaction latency at each catalog size |
| S5 | Full question/goal recomputation vs incremental edits, category switches and draft resume | Canonical semantic equivalence, no stale answers, accessibility, correct invalidation and approval, stable IDs |
| S2 | Pure reuse vs bounded synthesized expressions/fragments | New verified capabilities, independent behavior, solver cost |
| L1 | Primitive planner vs reviewed recipes/sketches learned from source and solved tasks | Transfer and search cost, no task-name dispatch |
| L2 | Deterministic ranking vs optional compact learned ranking | Coverage at equal budgets, memory, fair fallback |

**Three independent scale axes:**

1. *Irrelevant growth*: pin the same solvable goals and providers. Add unrelated qualified families in nested catalog snapshots up to the available target (127 baseline reconciled, ~500, 1k, 2.5k, 5k, 10k). Also use explicitly synthetic stress facts for storage/query tests, kept outside active verified counts; never call synthetic distractors verified capabilities. Measure eligible candidate set, recall, search expansions, p50/p95 latency, peak RSS, relation size and index load. Existing solutions should remain reachable and local planning work should not grow proportionally to irrelevant catalog size.
2. *Relevant alternative growth*: add eligible alternate implementations, near-miss semantic types, incompatible environments and generic types. Vary alternative count independently of total catalog size; test a required valid provider deliberately ranked late. Measure time to first verified plan, candidate widening, false pruning, concrete instantiations and backtracks. A harder problem may justifiably cost more; compare to matched control and fixed budget.
3. *Composition complexity*: fix catalog, vary subgoal count, depth, state identities, shared effects, event/lifecycle complexity and dependency fanout. Record actual expansion/branching distribution, not a simplistic theoretical count alone. Include both solvable and unsupported/unsatisfiable cases with a bounded oracle when feasible. Report solve rate and unknown/exhaustion at each level.

Use actual target-class CPU hardware (16 GB RAM, approximately 3 GHz; no GPU required), pin compiler/cache settings, report cold/warm runs, CPU model, cores, RSS and swap. Set hard caps before held-out scoring; proposed initial development thresholds for irrelevant-growth experiments are no new wrong accepts, no lost protected successes, p95 planner expansions and planner-only latency no more than 2× the pinned 1k baseline at 10k unrelated entries, and no sustained memory pressure/OOM. These are proposed engineering goals, not evidence or universal complexity bounds. Separate fixed startup/index I/O from planning and report timeouts and confidence intervals; adjust thresholds on development data only with justification and freeze before evaluation. Define a realistic process RSS cap that leaves room for OS/compiler; start at 8 GiB combined active planner/solver children for pilot if feasible, meter build/verification separately, and do not silently exceed total host capacity. If target is missed, profile, improve or stop expansion; do not weaken correctness or silently increase hardware. Set minimum meaningful gain and test denominators before each pilot. Larger/more difficult applications may need longer configured bounded budgets and checkpointing, but comparisons must use matched limits.

**Guided specification scale and usability:** on each nested qualified generation, include independently authored tasks distributed across categories, including mixed and long-tail categories and goals unsupported by the catalog. Evaluate retrieval of relevant categories and material questions, not just labels; independently score whether all required facts survive. Add unrelated category/feature descriptors without changing a fixed task; measure cold and warm discovery time, p95 incremental question-update latency and memory, question count and unnecessary question rate. As a proposed initial target on target hardware, aim for p95 local answer-to-visible-update latency <= 200 ms for cached ordinary edits, and <= 1 s for warmed category lookup; measure cold loading separately, allow cancellable longer inference and freeze thresholds after development. These are UX goals, not measured results. Count additional user information, number of turns, time, completion/abandonment and assistance separately. Include explicit unsupported/custom paths and a 10k target-generation run; simulated stress records may test performance but not count as qualified capabilities. No cross-arm claim of autonomous parity when the guided arm receives extra answers not supplied to the comparison arm.

**Reliability and benchmark parity:** report protected regression results, first-submission verified delivery, repaired delivery, false accept, correct abstention, clarification and unsupported/exhausted separately. Compare to a named and pinned LLM baseline only on the same fresh independently authored tasks and equivalent tool access, test visibility, dependency access, timeout and acceptance definition; record actual costs and model identity, not generic 'GPT-4' claims. Include desktop applications and revisions, algorithms and adversarial/boundary cases. Do not train or mine against withheld solutions; distinguish public benchmark overlap risk. Report conditional performance on supported scope and all-task denominator. An improvement in one stage is not proof of end-to-end parity.

### 9.1d V5 acquisition, coverage, oracle and autonomy comparisons

Freeze candidate sets/source snapshots, target environment, rights eligibility, budgets, independent checks and human review policies before each comparison. Use real pinned libraries/applications and development probes; keep benchmark reference solutions, hidden tests and hidden mutants out of the acquisition queue. Report all attempts, including quarantine and unresolved cases; compare matched eligible subsets rather than selectively dropping failures. Test each change independently before promotion; no assumption of gains from more dependencies or more workers.

| Experiment | Matched comparison and acceptance concern |
|---|---|
| AC1 | Existing Arch/local discovery vs curated registry API/source routes: distinct verified yield and transferable coverage per worker-hour, source/license completeness, manual effort |
| AC2 | API adapter vs direct extraction for comparable semantics: build/behavior, portability, dependency cost, source closure and yield |
| AC3 | Current acquisition order vs coverage/utility-driven scheduler: marginal verified coverage at fixed CPU/RAM/time/human effort; non-starvation of foundational and exploratory streams |
| AC4 | Isolated qualification vs shared family harness/build/cache and progressive filtering: equivalent independent admission decisions, false accepts, throughput and cost |
| AC5 | Labels/category-only vs faceted retrieval and coverage-directed gap detection: candidate recall, missing prerequisites, wrong pruning; clean/incremental classification equivalence |
| AR1 | Primitive-only vs qualified high-level architectural sketches: independent family transfer, search cost, lifecycle and shared state correctness; no complete-app dispatch |
| DP1 | Local provider ranking vs whole-project closure-aware binding: verified delivery, version/ABI/toolkit/license conflicts, transitive footprint, necessary new dependency control |
| VO1 | Existing verifier vs independent goal-derived oracle compiler: obligation coverage, expected-result fidelity, wrong acceptance, unknowns, cost; include same misunderstanding in candidate and candidate-authored test |
| VO2 | Independently adjudicated behavior-changing executable mutants: per-obligation detection, survivors, invalid/equivalent/unknown and build-only failure separately; critical seeded defects must be rejected |
| OP1 | Uninterrupted vs interrupted/resumed mining and construction: canonical result/diagnostic under pinned budget, manifest integrity, spent budget persistence, resource caps, cancellation and no-progress detection |
| OP2 | Full regeneration vs dependency-aware incremental application revision: verified unaffected behavior, manual-edit preservation, recomputed artifacts, rollback and total latency |
| PG1 | Formal, guided, fresh-English native and authorized model-assisted routes by P level: verified delivery, wrong accepts, unknowns, user effort, actual model calls and matched external model controls where available |

For AC1–AC4 record discovered/examined, rejected, duplicate, extracted/callable, standalone-qualified, planner/emitter-qualified, distinct published capabilities and separately qualified compositions. Record actual CPU/wall time, peak host memory and disk, download sizes, human review and shared setup; calculate marginal coverage/cost and effective worker utilization rather than extrapolating a universal per-brick cost. For AC5 require stable distinct counting under overlapping memberships and unknown taxonomy status. For VO1/VO2 distinguish production checks available to bounded refinement from sealed evaluation. Track oracle independence and evidence tiers; reject known incorrect candidates that happen to pass weak implementation-derived checks. For OP1 use hard expansion ceilings to isolate determinism from wall-clock differences and test both clean recovery and incompatible restart. For PG1 pin exact models/configurations when used, matched tools and time, task-level denominators and uncertainty; no claim of GPT-level parity from a fixed-goal or guided-only result. Apply §9.3 promotion/no-regression gates and report null results.

### 9.1e Self-maintenance of unllm

Track E selects an open, bounded defect or adapter issue in the existing unllm codebase and freezes its expected behavior before construction. One baseline candidate is the observed CLI dispatch gap for a supported typed dashboard goal. The patch must let the ordinary CLI build the monitor, preserve existing CLI behavior and correctly reject invalid inputs. If that issue already has a fix at selection time, choose another open issue. For the post-expansion transfer, select an unseen issue involving a different existing interface. Isolate hidden tests and reference patches from construction and mining. Release reviewer feedback only in the scored review rounds and exclude it from later fresh attempts.

For each attempt, pin the task, base commit, builder, catalog manifest, toolchain and budgets. Start in a clean checkout and fresh context. Have unllm locate the owning code, produce the patch and invoke the normal build. An independent GPT reviewer inspects the diff, interface compatibility and failure paths. Track E runs the hidden behavior checks and protected regressions and checks that the verifier catches a plausible faulty patch. Save the first patch before returning feedback. On each review round unllm makes its own revisions. Attribute any code supplied by GPT or a human separately.

Report mergeable first submissions and mergeable submissions after review as counts over **all assigned issues**, including refusals and failed builds. A mergeable patch passes the independent checks and protected regressions and has no outstanding reviewer finding requiring a code change. Record review rounds, model calls and cost, human edits, and the first blocking stage. Compare paired results on the frozen issue separately from fresh-issue transfer. If a verified patch changes the planner, miner or intake path, also compare the parent and patched builders on unseen downstream tasks with the corpus held fixed. That comparison measures whether unllm's own change improves subsequent builds.

### 9.2 Measures and instrumentation

| Measurement | Interpretation |
|---|---|
| First-submission verified delivery, with every mandatory obligation independently passed and no model-authored repair | Primary measure of useful construction |
| Wrong acceptance, unresolved obligations, clarification and unsupported/exhausted cases | Measures trustworthiness; compilation alone is insufficient |
| Clean first build vs. bounded deterministic repairs; end-to-end verified delivery | Separates initial construction quality from repair effects |
| Native plan validity, provider recall/precision at candidate budget, all-prerequisite coverage, expansions, backtracking and exhaustion | Isolates retrieval and planning performance |
| Migration ledger counts; qualified metadata completeness; projection and generation consistency | Proves new and existing bricks are processed and searchable without stale claims |
| Inventory/extraction/qualification counts, distinct capabilities vs providers/cards, duplicates, rejected candidates, newly solvable typed tasks and marginal coverage | Measures acquisition yield and utility rather than raw volume |
| Lexical versus formal hits, inferred edge validity, rule evaluation time, closure size, incremental/full rebuild equivalence | Isolates index and reasoning costs/benefits |
| Annotation/review labor, unknown semantic claims, rejected candidates, downloads, build/probe time and human intervention per new capability | Measures offline enrichment cost and real scalability |
| Fingerprint coverage by family, exact/partial example recall, collisions, reproducibility, probe cost and observed mismatch validity | Tests behaviour-based search rather than label similarity |
| Property claims by evidence tier, applicable deductions, false pruning and proof/qualification cost | Tests utility and soundness of formal properties |
| Negative-cache hits, skipped expansions, stale entries, invalidation and context-specific false exclusions | Tests legitimate failure reuse |
| Sketch match/expansion success, unfilled holes, held-out transfer and expansion reduction | Tests structural reuse rather than app-name recipes |
| Counterexample validity, solver unknowns, iterations, first vs repaired success and total refinement cost | Tests feedback-based construction |
| Rewrite applicability, e-class/node growth, extraction cost, equivalence receipts and memory/time | Tests optional equivalence search under target hardware limits |
| Executed providers, adapted modules, emitted glue and synthesized primitives, by role and source manifest | Establishes actual reuse and composition rather than retrieval claims |
| Identical IR and normalized source-tree hashes for repeated pinned runs | Tests the deterministic construction claim |
| Wall-clock/CPU time, peak RAM, disk, compiler and test cost | Tests viability on target hardware (16 GB RAM, approximately 3 GHz CPU, optional GPU) |
| Uncached/cached input and output tokens, including failed calls, plus offline annotation and qualification costs | Tests the amortization and low-inference hypothesis |
| Protected regressions, provenance and license completeness | Protects existing behavior and reproducibility |
| Ordered fallback attempts, final-local rescue rate, validation failures, per-provider latency/load/queue time, peak RAM/VRAM, cancellation and zero-call native controls | Measures transitional availability and safety separately from no-LLM competence (§7.0a) |
| Guided goal fidelity, category/decision recall, material omissions, unsupported-intent preservation, wrong approvals | Measures intent elicitation, not provider competence |
| Questions answered/skipped, unnecessary prompts, completion/abandonment, time, user corrections and p95 UI update latency | Measures human effort and responsive usability independently of planner cost |
| Draft round-trip, conditional invalidation and full/incremental equivalence | Measures reliability of revisions, saved answers and generated forms |

Measure total tokens per correct delivery, not just per successful call. Account separately for interpretation, editing, acquisition assistance, shared setup and direct authoring, and record cached/uncached input and output tokens including failed calls. Report fixed-goal, assisted-guided and ordinary fresh-English results separately. Record one-time acquisition, tooling and annotation costs separately from per-application runtime costs. Track manual intervention and independently authored test cost. Report all attempts with the effective bundle, configuration, manifests and runtime model-call logs. Zero calls in the miner alone does not imply zero calls end to end.

Add V5 metrics to the existing run receipt: source registry and job/approval IDs, actual source-route yield and distinct vs provider counts, coverage matrix generation and unresolved blockers, family distribution and acquisition stream shares, observed human/CPU/wall/disk costs, dependency closure and rights checks, architecture pattern transfer/expansion, oracle coverage and evidence status, critical mutation outcomes and denominator, persistent job progress/stop/recovery metrics, project manifest/revision hashes and P-level success/unknown/wrong-accept breakdown. Do not measure only successful attempts. Benchmark the CPU-first hardware resource envelope separately from optional hosted/local assisted models. Predeclare thresholds on development data before held-out runs; a stable or lower corpus count with increased useful coverage is a legitimate result.

### 9.3 Promotion and rollback

Before the fresh evaluation, specify the test set, budgets, acceptable resource limits and minimum useful effect size on development data. Initial hard gates: no new wrong acceptances in the evaluated controls, no lost protected correct deliveries, no missing mandatory obligation at acceptance, no unapproved provider/source and no runtime model call in the deterministic fixed-goal arm.

Require a repeatable verified construction benefit or equivalent-delivery efficiency improvement on fresh tasks, not merely a shorter schema or lower token count. Report results with denominators and uncertainty; small pilots are feasibility evidence, not broad reliability claims. The promoted route must be feature-gated by supported semantic/domain scope and manifest version. Disabling it restores the existing qualified path. Regressions, nondeterministic binding under pinned inputs, or hidden manual fixes block promotion until explained and corrected.

## 10. Explicit exclusions and immediate agent instructions

Do not:

- Replace the goal interpreter with a closed brick-name selection prompt or drop obligations that cannot be represented by current contracts.
- Limit the guided UI to pilot-specific categories, hardcode a questionnaire for a benchmark application, force user intent into available providers, or treat category membership as a constructibility guarantee.
- Silently assume a mandatory answer, convert unsupported requirements into optional ones, execute arbitrary UI/question scripts from mined packages, or report a user-assisted formal specification as autonomous English understanding.
- Assume that static analysis recovers arbitrary semantic behavior or that natural-language descriptions are executable rules.
- Confuse deterministic contract extraction, deterministic planning, deterministic emission and correctness; evaluate each independently.
- Treat stored source as code-generation instructions when a verified reusable implementation can be invoked or placed directly.
- Generate unchecked arbitrary glue, regenerate working implementations unnecessarily, or silently modify mined source to fix integration.
- Rewrite the existing C++ emitter or existing miner before checking their actual support and proving an extension is needed.
- Treat 10,000 bricks, a compiling binary, a launched GUI, or a successful saved-plan replay as proof of general application-generation capability.
- Add a runtime LLM, network dependency or unapproved download as a hidden fallback.
- Introduce a new graph database, vector database or redundant reasoning engine before measuring the existing Tantivy/SQLite/Soufflé/native stack.
- Treat lexical matches, category membership or a Datalog candidate edge as proof of a complete valid composition.
- Publish a newly mined brick into the new active route without its qualified contract and synchronized projections, or silently skip existing providers in the retroactive migration.
- Manually maintain inconsistent copies of metadata or materialize unbounded all-pairs compositions.
- Treat identical fingerprints as proof of equivalence, sampled properties as universal laws, or missing observations as contradictions.
- Execute untrusted mined implementations outside approved sandbox and resource limits to obtain behavioural evidence.
- Generalize a failure, timeout or solver unknown into a permanent incompatibility; leak held-out tests into the negative ledger or refinement search.
- Treat a sketch as a complete solution, perform unjustified rewrites on stateful or C++ arithmetic code, or introduce an e-graph dependency before an evidence-based decision.

Additional governing exclusions for V5:

- Do not acquire unapproved source versions, bypass rights or sandbox policy, or mistake a source discovery record for a qualified provider. No automatic package installation or ordinary native network acquisition.
- Do not inflate the count through aliases, provider alternatives, native constructs, recipes, sketches or trivial parameter variants; do not force category quotas at the expense of usefulness.
- Do not publish stale/incomplete applicable metadata, independently maintain conflicting category indexes or infer a whole application from category counts.
- Do not choose locally cheap providers at the expense of global compatibility, mandatory behavior, rights or reliability.
- Do not let generated implementations set or relax their own acceptance oracle. Unresolved mandatory behavior or inadequate known-critical defect detection blocks applicable verified acceptance.
- Do not reset spent budgets on restart, count repeated compilation as progress, overwrite accepted/user-authored files during speculative work, or allow unattended unbounded loops.
- Do not use the P levels or I checkpoints as additional implementation queues or claim GPT-level capability without matched evidence.

V5 is the frozen planning baseline, not an instruction to implement every research lead simultaneously. Changes after this revision must be supported by actual traces (retrieval miss, composition failure, contract/representation limit, failed oracle, resource bottleneck or verified new need), a bounded proposed change, comparison and rollback. Preserve no-hidden-model, no-fabricated-API, no-silent-obligation-loss, no-unverified-delivery and no-evaluation-leakage policies in all modes.

Start H0 first, then launch H1 and H5a/H5b foundation work as the corresponding baseline interfaces are pinned, followed by H1a pilots and H1b staged retroactive enrichment. Produce the concrete schema delta, interface inventory, research-to-code mapping, dependency ledger and sealed evaluation protocol before adding new public formats. Work on H2 and H3 against the qualified pilot generation while backfill proceeds in isolation; activate only after the relevant gate. Implement H2a/H2b with matched controls, H3a incremental lowering, H4 dashboard and revision, H4a/H4c missing logic and learning; H4b remains optional. Integrate the guided specification route and the no-LLM route in H5 before broad H6 claims; implement H5c after H0 independently, preserving the existing hosted chain and using Colibri only as its last authorized local LLM fallback; keep production category discovery data-driven at full qualified corpus scale. Keep existing code/paths available for rollback, and coordinate both repositories via versioned manifests and gap receipts. Preserve all prior metadata requirements plus V5 source/classification and coverage fields; no legacy provider is silently skipped. Start registry and scheduler foundations with H0/H1, the oracle pilot with H1a, and gate target-scale acquisition through H6. Use the I checkpoints and P levels only for evidence reporting. Record failed hypotheses and dependency rejections as well as successes. Do not attempt a sweeping rewrite in one agent session.

**Success is not eliminating all code generation. Success is reliably reusing stored implementations and deterministically generating only the integration and new computational logic that the validated plan requires, while remaining explicit about what the system cannot yet construct.**

### 10.1 Dependency decisions and compatibility policy

The user permits additions and replacements that improve the target and reliability. This does not mean every research prototype is an install instruction. For every candidate, pin version/commit, license and redistribution implications, supported platforms and compiler/ABI, offline build/install, CPU/RAM/disk costs, security/update maintenance and integration surface. Prefer a subprocess/offline tool with narrow serialized interfaces where a runtime link would create conflicts. Compare to the smallest existing/native alternative; use feature flags and rollback. Do not replace working dependencies until matched results justify it. No network use in ordinary native deployed construction or generated apps unless the user's application explicitly needs approved network functionality. An explicitly authorized transitional hosted-model comparison/assisted route is separately labeled and governed by §7.0a; local-only and native-only modes do not invoke hosted providers. Existing acquisition approval policy remains in force.

| Technology | Decision and scope |
|---|---|
| SQLite, Tantivy | Retain; canonical derived indexed contracts and compact retrieval; no separate graph DB by default |
| Soufflé | Retain and profile; selective/query-specialized inference vs native equivalent |
| Clang/LLVM | Retain and extend AST/CFG/dataflow; use supported analyzers and sanitizer toolchain |
| SWI-Prolog/native planner | Audit active paths; preserve proven routes; choose one production logical planner per supported domain through comparison |
| cvc5 | Retain/expand supported contract entailment and SyGuS; exact theory and budget receipts |
| Existing emitter and compiler | Extend staged lowering and source mapping; no wholesale replacement without evidence |
| Existing GUI/toolkit | Audit and reuse for responsive Specification Builder; new toolkit only if measured need and compatibility justify it; local declarative renderer, no mandatory web service |
| ACE/ERG | Preserve baseline and compare compact semantic alternatives; replace only on measured benefit |
| Existing model router / Colibri 30B | Retain authorized transitional provider order; append the installed local Qwen3-Coder-30B-A3B configuration as final category only, with verified adapter and bounded resource use (§7.0a); not mandatory for native deployment |
| CBMC | High-priority portable qualification pilot; bounded proof claims; optional local verifier |
| Daikon/Kvasir | High-priority offline candidate invariant pilot; custom trace bridge if needed; no unconditional C++ coverage assumption |
| LLVM libFuzzer | Adopt where supported as pilot alongside existing tests/sanitizers; maintenance status and alternatives reviewed |
| LearnLib | Optional offline protocol learner for resettable finite abstractions |
| Infer/Pulse | Optional independent static analysis; test C++ feature/toolchain compatibility |
| Stitch | Retain planned offline abstraction discovery; reviewed typed IR adapter and transfer gate |
| TLC | Optional finite protocol cross-check; not C++ execution proof |
| egg | Optional bounded pure-IR equivalence search; no mandatory Rust runtime |
| MLIR | Architecture reference; conditional integration only if native pass complexity warrants it |
| Salsa | Incremental computation reference; implement native ledger first; integration conditional |
| Fast Downward / SyPet | Optional narrow comparison in a compatible finite planning fragment; no separate production planning layer |
| Small statistical ranker | Optional local model; train offline, rank only, no mandatory neural inference for supported native baseline |

For Cobalt, TYGAR, Duet, Synquid, SYNGAR, FrAngel and NaLIR adopt algorithmic principles, not their language-specific implementations by default. No license assumption: independently inspect current licenses and source reuse terms before incorporating code. Keep Java/Rust/Python research tools isolated from the C++ runtime where feasible. Document if a candidate is rejected, the measured reason, and a replacement/fallback. The new route must run without hosted services or a generative LLM in the supported deployment scope.

Distinguish engine dependencies, offline acquisition/qualification tools and generated-application dependencies. The source registry candidate libraries are not engine dependencies by default. A generated project uses only selected, qualified and compatible dependencies, pinned in its manifest (§5.10.1, §6.4.1). Any addition/replacement of engine infrastructure follows the existing comparative approval process; V5 requires no new database, reasoning engine, mandatory Petri nets or general-purpose neural model. Existing optional experimental dependencies remain evidence-gated. Use existing native fixtures for initial mutation adequacy and scheduler tests.

### 10.2 Deliverable checklist for the implementation agent

Before activating a milestone, provide: actual repository commits and baseline receipts; reviewed schema/IR delta and version migration; commands/configuration with effective catalog digests; new tests and independent outcomes; feature flags, dependency decisions, resource measurements, known limitations and rollback. For each provider generation, publish inventory accounting (new, retained, archived, pending, rejected), applicable metadata completion and qualification, synchronized projections, evidence and licenses. For each accepted app, publish approved or otherwise admitted canonical goal, goal/decision provenance and versions, canonical plan, materialization/source mapping and verification receipt. For the Specification Builder deliver category/feature/question registry and migration accounting, projection/validation tests, responsive UI and accessibility evidence, draft round-trip and goal-fidelity results, explicit actual corpus size and full-scale test status. For research comparisons publish all attempts, confidence/uncertainty, held-out family protocol and selection rationale. Keep a plain-text experiment log linking each decision to the relevant source and result. Do not invent test success or treat the roadmap as implemented.

V5 additions to required milestone artifacts: reviewed executable seed registry and approval/rights records; source-yield and queue recovery receipts; full classification migration/coverage matrix accounting; architecture-sketch evidence, dependency selection and locks; project manifest and atomic resume/revision receipts; independent oracle suite and mutation assessment; measured I checkpoint/P level scope and actual corpus size. Keep source/provider, recipe/sketch and native construct counts distinct. Preserve original files and record the digest of the governing plan used for a run.

## 11. References, source inventory and consolidation decisions

### 11.1 Research leads

These are research precedents and implementation documentation, not measured unllm results. Consult primary material and current tool documentation at implementation time; avoid transplanting benchmark numbers across languages/domains. The prior discussion misstated Cobalt's publication year: the ACM paper is OOPSLA 2022 (DOI below). TYGAR's abstract and conference summary differ on the exact top-five count; the plan does not rely on that count.

**Construction, abstraction and synthesis**

- Mishra & Jagannathan, *Specification-guided component-based synthesis from effectful libraries*, OOPSLA 2022 — [DOI](https://doi.org/10.1145/3563310), [preprint](https://arxiv.org/abs/2209.02752). Cobalt: bidirectional search and conflict learning with effect specifications; evaluated on OCaml, not arbitrary C++ applications.
- Guo et al., *Program Synthesis by Type-Guided Abstraction Refinement*, POPL 2020 — [paper](https://arxiv.org/abs/1911.04091), [DOI](https://doi.org/10.1145/3371080). TYGAR/Hoogle+: compact abstract type search and refinement for Haskell; C++ templates require independent instantiation semantics.
- *Combining Top-Down Propagation and Bottom-Up Enumeration for Inductive Program Synthesis*, POPL 2021 — [DOI](https://doi.org/10.1145/3434335). Duet: complementary search over examples and grammars; scope-limited transfer.
- Polikarpova et al., *Program Synthesis from Polymorphic Refinement Types*, PLDI 2016 — [Synquid project](https://www.csail.mit.edu/research/synquid-synthesis-liquid-types). Refinement-guided synthesis; not a C++ type-system implementation.
- *Program Synthesis Using Abstraction Refinement* — [SYNGAR/Blaze research](https://www.microsoft.com/en-us/research/publication/program-synthesis-using-abstraction-refinement/). Abstract behavior and refinement; do not extrapolate reported domain-specific gains.
- *FrAngel: Component-Based Synthesis Using Fragments and Angelic Execution* — [preprint](https://arxiv.org/abs/1811.05175). Partial fragments and control structure search; scope to supported IR and independent checks.
- [SyPet](https://github.com/utopia-group/sypet), [original paper](https://doi.org/10.1145/3093333.3009851) — component synthesis using Petri-net reachability and binding; optional alternative, not a new permanent layer.
- [cvc5 SyGuS documentation](https://cvc5.github.io/docs/) — grammar-constrained synthesis and SMT; pin supported version and exact semantics.
- [egg](https://egraphs-good.github.io/) — equality saturation; only justified, bounded pure-expression rewrites.
- [Fast Downward](https://www.fast-downward.org/) — optional classical-planning control where the finite model is appropriate.

**Mining, retrieval and knowledge representation**

- [Clang dataflow analysis introduction](https://clang.llvm.org/docs/DataFlowAnalysisIntro.html) — framework for static analyses.
- [Daikon](https://plse.cs.washington.edu/daikon/), [manual](https://plse.cs.washington.edu/daikon/download/doc/daikon.html) — observed likely invariants; Kvasir C++ limitations and trace formats.
- [LearnLib](https://learnlib.de/) — active automata learning in a finite/resettable observation model.
- [Mining Specifications](https://www.microsoft.com/en-us/research/publication/mining-specifications/) — inferred program protocols from traces.
- [Mining API Patterns as Partial Orders from Source Code](https://research.google/pubs/mining-api-patterns-as-partial-orders-from-source-code-from-usage-scenarios-to-specifications/) — acquisition of usage relationships, not unrestricted sound extraction.
- [Learning to Represent Programs with Property Signatures](https://research.google/pubs/learning-to-represent-programs-with-property-signatures/) — compact behavioral guidance; evidence tiers required.
- [Soufflé documentation](https://souffle-lang.github.io/), [magic-set transformation](https://souffle-lang.github.io/magicset) — query-specific Datalog optimization; confirm installed version and supported rule forms.
- [DreamCoder](https://people.csail.mit.edu/asolar/papers/EllisWNSMHCST21.pdf), [Stitch](https://arxiv.org/abs/2211.16605), [Stitch implementation](https://github.com/mlb2251/stitch) — offline abstraction discovery; typed recipe admission and held-out transfer.
- [BUSTLE](https://arxiv.org/abs/2007.14381) — learned guidance for bottom-up synthesis; optional search ranking, not authoritative logic.

**Compiler architecture, incremental work and verification**

- [MLIR dialect conversion](https://mlir.llvm.org/docs/DialectConversion/) — legal operations, typed conversions and staged lowering.
- [Roslyn incremental generators](https://github.com/dotnet/roslyn/blob/main/docs/features/incremental-generators.md) — compact transforms, dependency-aware regeneration and incremental outputs; the supplied talk is qualitative inspiration, not a C++ dependency.
- [Build Systems à la Carte](https://www.microsoft.com/en-us/research/publication/build-systems-a-la-carte/), [rustc incremental compilation](https://rustc-dev-guide.rust-lang.org/queries/incremental-compilation-in-detail.html), [Salsa](https://salsa-rs.github.io/salsa/) — dependency tracking, early cutoff and demand-driven reuse.
- [CBMC](https://www.cprover.org/cbmc/), [Infer/Pulse](https://fbinfer.com/docs/checker-pulse/), [LLVM libFuzzer](https://llvm.org/docs/LibFuzzer.html), [TLA+ tools](https://github.com/tlaplus/tlaplus) — bounded verification, analysis, fuzzing and finite-model checking; independent tests remain necessary.

**Language interpretation**

- Wang, Berant & Liang, *Building a Semantic Parser Overnight*, ACL 2015 — [ACL Anthology](https://aclanthology.org/P15-1129/). Canonical utterances and paraphrases for supervision; preserve goal independence.
- [Compositional Program Synthesis from Natural Language and Examples](https://www.ijcai.org/Proceedings/15/Papers/117.pdf) — local decomposition/clarification inspiration.
- [NaLIR](https://www.vldb.org/pvldb/vol8/p73-li.pdf) — interactive ambiguity resolution in database queries; not a general-purpose coding parser.

### 11.1a Upstream source discovery entry points (V5 seed references)

These are candidate discovery locations discussed in the acquisition review, not approved pinned source manifests. Inspect the current registry/docs, confirm actual upstream URL/version/digest, license and build configuration before any execution under §4.13. A source URL is not a license or evidence of a qualified brick.

| Discovery reference | Use |
|---|---|
| [C++ reference](https://en.cppreference.com/w/cpp) | Standard API discovery/documentation; implementation and normative contract evidence must be pinned separately |
| [Boost](https://www.boost.org/) | Library families, docs, examples and metadata |
| [vcpkg](https://github.com/microsoft/vcpkg) | Versioned ports and upstream discovery |
| [Conan Center Index](https://github.com/conan-io/conan-center-index) | Recipes, source pins where present, dependencies, test packages |
| [Qt6 documentation](https://doc.qt.io/qt-6/) | Public APIs and examples |
| [KDE Frameworks](https://develop.kde.org/products/frameworks/) / [KDE Invent](https://invent.kde.org/) | Frameworks, applications and dependency evidence |
| [Debian Sources](https://sources.debian.org/) | Versioned source and copyright metadata evidence |
| [Arch package sources](https://gitlab.archlinux.org/archlinux/packaging/packages) | Existing package discovery/acquisition infrastructure |

The named upstream candidates and application list in §§4.10/4.13 are the seed research queue. Resolve real approved upstream locations through the registries; do not guess source archives, checksums or availability. The V5 edit does not introduce new empirical source-yield or license findings.

### 11.2 Related foundations and historical project evidence

- `GROUNDED_CONSTRUCTION_PLAN.md`: native planner and existing physical handoff; report controls, baseline pinning, recipe evaluation and promotion rules.
- Historical application-goal update: G1/D1, application decomposition, state/behavior obligations, prompt probes and independent acceptance, now governed by §§7.3, 8–9.
- Historical brick-miner update: contract and qualification, capability-driven acquisition, shared-needs and extraction evidence, catalog growth, now governed by §§3.2, 4, 8–9.
- `UNLLM_AGENT_ROADMAP.md` (November 18): earlier inspected behavior pipeline, SWI-Prolog planning, Soufflé wiring checks and cvc5 scalar synthesis; verify current integration status.
- `CORPUS_STORAGE_AND_EXPANSION_UPDATE.md`: SQLite pack storage and Tantivy index inventory, offline/external-drive safeguards.
- `docs/UPGRADE_PLAN.md` (November 24 captured repository text, line 125): proposed Soufflé compatibility/dependency precomputation; confirm current code.
- `FUTURE_CODING_CAPABILITY_ROADMAP.md`: longer-term offline construction and application targets; consult the live version during H0.

### 11.3 Exact consolidation inputs and decision register

The three plans below were merged into the V4 consolidated baseline. V5 directly revises that baseline using the agreed acquisition/coverage and final-edit decisions in the subsequent planning discussion; no other plan is imported as a competing work program. Hashes identify the exact source bytes.

| Source | SHA-256 | Retained material |
|---|---|---|
| `HYBRID_BRICK_CONSTRUCTION_UPDATE_V4_COMPLETE.md` | `ad5088f771daaac7c24c7f1ef2c77a07259c28c87b7ddb0de94ed7b645b67bdd` | Complete architecture, research, specification builder and final Colibri fallback |
| `APPLICATION_GOAL_AND_PROMPT_DIRECTION_UPDATE(4).md` | `e1b14ef1cea5e56dbb869f81deadca4d5d9974cf66bd14064d92071a7377954f` | Grounded goal/design schemas, G1/D1 prompts, historical probes and portable application controls |
| `BRICK_MINER_CAPABILITY_EXPANSION_UPDATE(1).md` | `248549b418b5cff886b5f02485f30cf36c5c92dcb3259d15d0b9e8ad592f3c7f` | Acquisition scope, contract qualification, miner evidence, gap closure and scaling |

| Apparent overlap or conflict | Governing resolution |
|---|---|
| Earlier model-first goal/design vs V4 native-first and guided intake | One goal schema; G1/D1 are authorized transitional/research adapters; native or confirmed structured input is preferred. No model-authored physical plan required in the native arm. |
| User-facing categories based on available bricks vs unrestricted goal | G1 remains capability-independent; category and feature recommendations are advisory after intake; unsupported custom requirements remain in the approved goal. |
| Original portable SpiralTile-first vs V4 dashboard-first | One first flagship GUI milestone H4; portable tree/control is a complementary H2/H4 experiment, not a competing prerequisite. |
| Miner publishes vs main checkout owns acceptance | Miner stages qualified immutable bundles; main project activates reviewed generations and verifies integrated output. |
| Mandatory enrichment vs experimental analyzers | Every retained/new provider is assessed with explicit evidence/unknown/not-applicable status; new tools become mandatory only after promotion, with tracked backfill. |
| Hosted assistance vs offline independence | Existing authorized hosted chain unchanged, Colibri 30B last; native-only no calls, local-only no hosted calls; measure assisted and native results separately. |
| 5,000 bricks vs 10,000 capabilities | Conditional target 10,000 distinct verified capabilities, not raw sources or aliases. |
| Earlier A/M schedules vs H milestones | Only H schedule remains active; mapping below preserves responsibilities and exit conditions. |

| Retired milestone | Consolidated gate |
|---|---|
| A0, M0 | H0 baseline, report controls and miner reproduction |
| A1 | H5a/H5b and H5; §7.3 prompt protocol and shared schema |
| A2 | H2/H3 and H4 portable subsystem control |
| A3 | H4 stateful controller/dashboard, with actual platform qualification |
| A4 | H4a/H4c/H5/H6 fresh transfer and reviewed reuse |
| M1 | H1/H1b shared contract and gap handoff |
| M2 | H1/H1a portable/non-row and stateful qualification |
| M3 | H1a/H1b/H2a/H2b qualification throughput and retrieval experiments |
| M4 | H6 nested growth checkpoints and promotion criteria |
| M5 | H6 causal acquisition-gap closure and fresh transfer (§3.2) |

### 11.3a V5 revision provenance and decision register

Base: `UNLLM_CONSOLIDATED_MASTER_PLAN.md`, SHA-256 `5b0f0088582db54be8a6cfcdb72acc6b16a400cf65bc8ee661c94433221fc676`. All three V4 constituent source plans remain historical as above. V5 integrates the subsequent approved acquisition hierarchy/registry, faceted classification, coverage matrix, economics, architectural patterns, independent oracles, persistent execution, checkpoints, capability progression and final refinements. The original consolidated file remains unchanged.

| Reconciled concern | V5 governing decision |
|---|---|
| Arch-centered emphasis vs broad sources | Curated registry and approval policy in §4.13 supersede the earlier narrow scope; Arch/local routes retained |
| API adapters vs extracted source | Both provider routes eligible under the same qualification; composition knowledge separately counted |
| Category allocation vs verified coverage | §4.12/4.13 one canonical identity, provisional primary family allocation and independent coverage evidence |
| Throughput vs reliability | Progressive qualification, shared harnesses and persistent scheduling do not weaken mandatory admission |
| Global dependency cost vs local choice | Hard constraints then evidence-based marginal cost in §5.10.1 |
| Patterns vs duplicate architecture engine | Extend existing recipe/sketch IR; no new mandatory planner |
| Tests derived from implementation vs independent expected behavior | §6.5a oracle path and mutation controls; unresolved mandatory claims block full acceptance |
| Resumption vs unlimited work | Shared persistent budgets, meaningful-progress guards and atomic accepted/staged state |
| H milestones vs new checkpoints and P levels | H remains sole schedule; I reports integration; P measures competence |
| Final plan vs future changes | Freeze as baseline; evidence-driven, scoped revisions remain possible |
| Prior ratings vs research evidence | Subjective plan ratings not imported; empirical criteria only |

No changes to the authorized model fallback ordering in §7.0a or the fundamental G1 goal independence rule. No new mandatory reasoning database or Petri-net architecture. The source candidates are not engine-dependency install instructions.

### 11.4 Scope and limits

This is the agreed V5 document revision of the consolidated master plan, not a new literature review, current source audit, implementation or reproduction of benchmarks. Existing related repository instructions and evidence must be inspected at H0; nothing here claims their current implementation status. The latest V4 is the governing backbone; the two earlier updates contribute detailed evidence, schema/prompt definitions, acquisition controls and application fixtures. Repeated references in milestone and test gates are intentional acceptance cross-checks, not a second implementation order. Original files remain unchanged. Do not treat any historical experimental result or proposed threshold as a new measurement.
