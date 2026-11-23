# B38 · Offline interpretation and wiring repair

On 2026-11-20 the experimental English interpreter and deterministic repair delivered **12 of 16 fresh requests without a hosted call**, including 12 of the 14 requests with a deliverable reference program. Eleven passed on the first assembly. The older ten-request suite gave a substantially different result. Fresh interpretation delivered **1/10**. Replaying previously verified specifications delivered **10/10** through the same local construction pipeline. The experiments used release-101, its 55 named outcomes, the real pickers, the native planner, the C++ emitter and compiler. Production continues to use its existing interpreter. [Protocol](PROTOCOL.md) · [Per-request evidence](evidence.json)

## Fresh English and verified controls

| Interpretation | Wiring repair | Correct first build | Correct after repair | Wrong delivery | Clarification | Unsupported stop | Other unresolved | Correct / all | Wrong / delivered |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Fresh English | Off | 11 | 0 | 0 | 3 | 0 | 2 | 11/16 | 0/11 |
| Fresh English | On | 11 | 1 | 0 | 3 | 0 | 1 | 12/16 | 0/12 |
| Verified specification | Off | 13 | 0 | 0 | 1 | 1 | 1 | 13/16 | 0/13 |
| Verified specification | On | 13 | 1 | 0 | 1 | 1 | 0 | 14/16 | 0/14 |

Wrong deliveries per request were 0/16 in each arm. In the two repair-on arms, the wrong rates by delivery path were 0/11 and 0/13 for first builds, and 0/1 for each repaired path. There were no repaired deliveries in the off arms. A fresh run counted only when the delivered executable produced the expected result on all three held inputs. The 12 fresh deliveries passed 36/36 such executions. Each interpretation's on and off arms shared the same initial assembly. The verified rows received the expected interpretation, including the correct stopping disposition for each control.

| Request | First equivalent rank | Fresh outcome with repair | Verified outcome with repair |
|---|---:|---|---|
| Sort, then take two | 1 | First build | First build |
| Take two, then sort | 1 | First build | First build |
| Before taking two, sort | 2 | Asked for a prefix | First build |
| First three, then last one | 1 | First build | First build |
| First one, then last three | 1 | First build | First build |
| Sort and remove duplicates | 1 | First build | First build |
| Remove duplicates and sort | 1 | First build | First build |
| Collapse adjacent duplicates | 1 | First build | First build |
| Keep lines containing ‘z’, then take one | 2 | Failed the development check | First build |
| Directory to JSON file list | 1 | First build | First build |
| SQLite view names to JSON | 1 | First build | First build |
| JSON keys to text | 1 | First build | First build |
| Sort into one file and read that file for the second output | 1 | Recovered | Recovered |
| Sort into one file and read the original for the second output | 1 | First build | First build |
| Take the first few lines | — | Correctly asked for a count | Correctly asked |
| Translate the lines into Finnish | — | Incorrectly asked for a search string | Stopped as unsupported |

### Retrospective role audit

| Autonomous arm | Delivered / requested | Behavioral failures among deliveries | Exact reference role plans | Deliveries with a multi-field operation |
|---|---:|---:|---:|---:|
| Fresh English, wiring repair off | 11/16 | 0/11 | 11/11 | 0/11 |
| Fresh English, wiring repair on | 12/16 | 0/12 | 12/12 | 0/12 |
| Ten historical requests, original acceptance suites | 1/10 | 0/1 | 1/1 | 0/1 |

For the fresh set the comparison included input format, output formats and sources, operation order and each named parameter. All delivered executables were also byte-identical to the corresponding verified-specification executables, including the rewired program. Six of the twelve repair-on deliveries bound a total of eight integer counts. Each count matched the number attached to its requested operation. Two cases bound two separate counts to different operations. No delivered operation had two or more parameter fields. The historical delivery was the parameterless build-wave operation.

The following rates cover named operation parameters. Input and output formats, sequencing and dataflow continue to be scored in the full-plan comparison above. Eligibility comes from the frozen requests and references, including the requests that stopped before delivery. Each delivered request counts at most once in the violation numerator.

| Autonomous arm | Parameter violations / all deliveries | Parameter violations / eligible deliveries | Eligible deliveries / eligible requests |
|---|---:|---:|---:|
| Fresh English, repair off | 0/11 | 0/5 | 5/8 |
| Fresh English, repair on | 0/12 | 0/6 | 6/8 |
| Historical CLI replay | 0/1 | Unmeasured (0 eligible deliveries) | 0/3 |

The fresh eligible requests were the two sort/take orders, the fronted “before” request, the two count-binding requests, the substring request and the two file-dependency requests. With repair on, the “before” and substring cases were withheld. The historical eligible requests were inventory, sensors and payment. All three required multiple fields in one operation. The parameterless build-wave program was the only historical delivery. No delivered case awaited adjudication. These are descriptive cohort rates for accepted programs.

**How much does 0/6 tell us?** If six independent deliveries were sampled from a population with a common violation probability `p`, the chance of observing zero would be `(1 − p)⁶`. Setting that probability to 0.05 gives an exact one-sided 95% upper limit of **39.3%**. The rule-of-three approximation gives 3/6, or 50%. These were author-designed, related requests, so that calculation illustrates the limited precision of six observations. It cannot supply a population bound for end-user requests. All six exercised single-field operations. Quality on multi-field operations remains unmeasured until eligible cases reach delivery.

The two independent B38 archives yielded byte-identical role audits. Nondeliveries remain visible in the per-request record. This audit establishes what matched on these requests. A finite behavioral suite can miss a bug on another input, and a raw reference difference can be permissible when the user leaves an internal choice open. [Per-request audit](milestones/delivery-audit.json) · [Read-only scorer](milestones/rescore_deliveries.py)

### Where meaning was lost

The active catalog could supply the operations for 14 requests. One also needed a dependency between output files, represented by an experiment-only edge. The production vocabulary shortlist contained all necessary operations in 14/14. A correct, fully parameterized plan was constructed in 14/14, appeared in the top three in 14/14, and ranked first in 12/14. Of those 12, eleven were first-build deliveries and one required rewiring. The ranking experiment compared input and output types, literal bindings, execution order and file dependencies. It accepted the declared equivalent plans for sort and global uniqueness. [Frozen requests and reference meanings](cases.json)

The before-clause correctly reversed mention order. Its remaining error was ranking “taking the first two lines” near a prefix operation, then requesting the prefix. For the substring request the selector preferred keeping nonempty lines. Both complete correct meanings ranked second. A third clarification was also unwarranted. Translation into Finnish was outside the catalog, yet the interpreter asked what substring to match. Thus the 0 wrong deliveries include two misleading questions. One of the three questions was appropriate.

### Historical replay

The ten archived B32 requests and acceptance suites were reused unchanged. Every saved-control specification was selected from a past passing run. Both arms ran afresh without hosted calls. The legacy suite uses its published checks for acceptance and has no additional independent holdout in B38.

| Historical request | Fresh English | Previously verified spec |
|---|---|---|
| JSON build waves | Passed 6/6 checks | Passed |
| Reverse nested groups, clean/sort names, reverse URI list | Three programs withheld | All three passed |
| URI byte lengths, gzip recovery, FIFO reconciliation, inventory alerts, sensor latches, queue header | Six clarifications | All six passed |

For the nine CLI tasks, all required operation names appeared in the shortlist **9/9**, but the generator constructed the saved input/output types, operations and parameters in only **1/9**. The tenth task requested a reusable C++ header. The experimental interpreter only constructs CLI plans. On the FIFO and two threshold tasks the correct outcome was available, but the binder could not populate several columns, comparisons or thresholds from the same request. A better selector could recover the two narrow misses. The wider replay first needs a generator that can put those plans in the candidate pool. The replay compared candidates to the saved operations, parameters and I/O types. Other implementations could have equivalent behavior. [Archived replay results and reference hashes](evidence.json)

### Conditional PDF repair

With the archived B24 word-counter implementation held fixed, the working converter passed **4/4** original behavioral checks. Feeding the original PDF bytes directly to the counter dropped it to **1/4**. Only missing-input rejection survived. Given the declared text-producing edge and port types, the repair re-emitted and compiled C++ byte-for-byte identical to the working source, restoring **4/4**. Reapplying repair to correct wiring left it unchanged. Declaring the input independent preserved the bad wire and scored 1/4. The repair refused missing, ambiguous and incompatible producer declarations. Its verified scope is correction of an existing file dependency when given explicit evidence. The word-count implementation came from the archived edited program. [Seeded challenge and control hashes](evidence.json)

### Controls and limits

The fresh suite was author-designed. The order-swap and before forms were discussed in advance, and several questions share sentence structure. The interpreter used existing FTS5 retrieval and local BGE embeddings, plus experimental C++ rules for clause boundaries, simple literals and file references. It held up on several short, structured phrasings. The historical result limits extrapolation to ordinary multi-sentence requests.

The first attempt to start the runner exposed a read-only symlink in the test harness's private brick directory. The harness copied the brick directory into writable scratch space before the scored run. Requests, expected outputs, thresholds and rankings were unchanged. The runner executed inside a network namespace with loopback only. A local transport supplied the selected or verified specification. No generative model ran. Arch lookup, compiler fix-its, learning, model editing and legacy wiring calls were disabled. BGE and UDPipe still ran locally. Hosted calls and generative tokens were zero. This run does not measure latency or savings against direct generation.

After scoring, a sensitivity check found that the three held fixtures happened to produce the same answers for the two count-binding requests. On an additional input of four distinct lines, the existing binaries produced the two different expected outputs. Another control intentionally submitted the “take two, then sort” binary for “sort, then take two.” It passed the development example and failed the discriminating held input. Both post-score checks are excluded from the totals. [Control observations](evidence.json)

The full experiment was then rerun in a new USB directory. The two portable evidence files were byte-identical, including the four-way scores, historical replay, PDF controls and post-score checks. SHA-256 `92e7d36790ec86e1c53154d2db5b18c0b6d39d15ac86223b703ecd307d527290`. [Clean replay](/run/media/whisper/UNLLM_CORPUS/unllm/experiments/boilerplate-B38-replay-mEkWde)

### Reproduce

With the release-101 corpus mounted and the native project tools built, run the following from this directory. The script uses a new work directory for the raw outputs. Optional environment overrides are listed in the script. The USB run contains the full candidate lists, source and binary artifacts, transport records, initial decisions, development checks and withheld observations. [Replay script](reproduce.sh) · [Original raw run](/run/media/whisper/UNLLM_CORPUS/unllm/experiments/boilerplate-B38-CEpRMO)

```sh
work=$(mktemp -d /run/media/whisper/UNLLM_CORPUS/unllm/experiments/boilerplate-B38-replay-XXXXXX)
./reproduce.sh "$work"
cmp evidence.json "$work/evidence.json"
```
