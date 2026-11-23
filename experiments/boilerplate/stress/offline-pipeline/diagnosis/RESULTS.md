# B39 · What prevents the interpreter from constructing a complete plan?

**The historical failures point first to distinguishing a program step from a description of its inputs, outputs or conditions.** Six of the nine CLI requests produced the wrong number of steps. Five assigned the wrong output format. These groups overlap. Multi-field binding was a separate, reproducible limitation on three requests. The tenth historical request needed a header, outside the experimental interpreter's CLI grammar. These are measurements of the B38 experimental interpreter. [Protocol](PROTOCOL.md) · [Per-request evidence](evidence.json)

## Nine historical command-line programs

We searched the archived candidate pool using four scoring conditions. A hypothetical perfect binder can supply every reference parameter, including to incomplete options the generator originally discarded. A hypothetical perfect ordering step can permute a candidate's existing operations within its output. Both preserve membership, input and output formats, and the number of operations. This diagnostic asks whether the saved reference structure can be recovered. It never sends reference information back into a fresh interpretation.

| Information supplied during scoring | Requests whose exact reference structure is reachable |
|---|---:|
| Original candidate pool | 1/9 |
| Perfect parameter values | 1/9 |
| Perfect operation order | 2/9 |
| Both | 2/9 |

Seven reference CLIs require a single named operation. Two require multiple operations. On finance, inventory and sensors the interpreter recognized the relevant operation among its clause options but could not produce any of the three full parameter dictionaries (4, 7 and 7 fields). The current binder attempts an assignment only when the operation has a single field. Supplying every field still leaves too many operations in each of those plans. On inventory, the parser split “SKU and on-hand integer quantity” at “and,” treating a description of two columns as separate steps. On URI reversal it removed the sentence beginning “Write the URIs in reverse order” while trying to extract the output format. The required name survived initial retrieval but disappeared from the clause's five choices.

| Request | Generated steps | Reference steps | Output format correct | Other evidence |
|---|---:|---:|:---:|---|
| URI byte lengths | 3 | 1 | No | Turned “destination” into its own operation slot |
| Reverse nested groups | 3 | 2 | No | Treated “empty groups” as a step |
| Build waves | 1 | 1 | Yes | Correct first choice |
| Payment reconciliation | 3 | 1 | No | Four unbound parameters |
| Gzip recovery | 4 | 1 | No | Treated validation and file arguments as steps |
| Inventory alerts | 3 | 1 | Yes | Seven unbound parameters |
| Name cleanup | 3 | 3 | Yes | Already had a behaviorally correct candidate at rank 13 |
| Sensor alerts | 2 | 1 | Yes | Seven unbound parameters |
| Reverse URI list | 1 | 1 | No | Lost the requested action during clause extraction |

The added exact match under perfect ordering was name cleanup. We compiled and exercised all three archived candidates with the right operations and ports, and also reran the verified reference. The original suite had three checks. Two additional inputs frozen before this replay included whitespace-only records and values whose sort order changes after trimming.

| Existing candidate | Original checks | Additional checks |
|---|---:|---:|
| Saved reference, trim → discard empty → sort | 3/3 | 2/2 |
| Rank 11, discard empty → trim → sort | 3/3 | 0/2 |
| Rank 12, sort → trim → discard empty | 2/3 | 1/2 |
| Rank 13, trim → sort → discard empty | 3/3 | 2/2 |

Once lines are trimmed, removing empty strings commutes with sorting the surviving strings. Rank 13 therefore already implemented the requested semantics. Rank 11 leaves empty output records when a whitespace-only line is trimmed. The historical suite missed that error. These were offline diagnostic replays of lower-ranked candidates. The B38 historical fresh delivery score remains 1/10.

## Sixteen paired probes

We supplied the frozen B38 parser with the correct operation name, or the correct unordered pair of names. Each pair changed the requested values or reversed the required order. Binding received credit for a complete parameter dictionary in any clause option. Ordering was scored on the highest-ranked plan containing precisely the two supplied operations, once each. These author-designed diagnostics isolate specific abilities. They do not measure autonomous delivery.

| Probe family | Result | What happened |
|---|---:|---|
| Single count or quoted substring | 4/4 | Bound the requested value in both directions of each contrast |
| Multi-field alert or payment reconciliation | 0/4 | Returned empty parameter dictionaries, including when columns and thresholds were explicit |
| Explicit “then” or fronted “before” | 4/4 | Constructed both operations and put them in the correct order for each direction |
| Two sentences or “must precede” | 0/4 | Constructed only one operation slot in each request, so no complete ordering could be selected |

Only two historical CLIs need multiple named operations. The paired probes add evidence about specific phrasings while leaving the real-world prevalence of binding and ordering failures unknown. Zero hosted calls and zero generative model calls were required. The probe parser used the local BGE embedding model. The executable replays used the normal local pickers and UDPipe.

**Engineering priority.** Preserve the meaning-bearing spans across sentences, identify the operation being requested, and attach column declarations, thresholds, resets, output types and error conditions to that operation. Use inventory, sensors and finance to test binding to a single operation. A separate milestone tests whether two actions expressed in different sentences become two connected operations, using filename extraction and duplicate removal in both orders. [Milestones and acceptance criteria](../../../../../docs/CPP_BOILERPLATE_PILOT.md#next-milestones-for-offline-english-interpretation) Score the complete candidate pool and actual delivery independently, keeping the historical ten requests as a fixed comparison. [Frozen probes](probes.json) · [Reproduction script](reproduce.sh)

To rerun, invoke `reproduce.sh B38_RUN NEW_OUTPUT_DIRECTORY` from this directory with the B38 corpus mounted. The directory for new output must already exist. The scorer uses the archived interpreter binary and runs the integrated compiler and behavioral checks in a network namespace. [B39 raw traces](/run/media/whisper/UNLLM_CORPUS/unllm/experiments/boilerplate-B39-1QAn7m)

A second run against the independent B38 replay produced byte-identical B39 evidence. [Repeat run](/run/media/whisper/UNLLM_CORPUS/unllm/experiments/boilerplate-B39-replay-Q6fctv)
