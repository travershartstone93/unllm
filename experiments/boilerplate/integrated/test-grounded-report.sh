#!/bin/bash
set -euo pipefail
bin=$1 root=$2 worker=$3 schema=$4 available=$5
here=$root/experiments/boilerplate/integrated
echo 'Group samples by unit. Print unit. Count the samples. Test the final reading below three.' > request.txt
jq '.providers += [{id:"measurements",brick:"B",from:"in:text/measurements",to:"rows",
    effect:"decode_measurements",header:"demo.hpp",call:"decode",args:["fields"],
    row_source:{description:"samples in order",fields:{unit:{meaning:"measurement unit",case:"lowercase"},reading:{meaning:"numeric reading"}}}}] |
    .outcomes.decode_measurements={parameters:{fields:"text"}}' "$schema" > goal-catalog
echo '{"input_type":"text/measurements","roles":[{"id":"r","output_type":"text/plain","content":"whole","multiple":false}]}' > goal-spec
echo '{"r":{"goal":{"version":1,"kind":"grouped_report","fields":[{"id":"u","name":"unit"},{"id":"n","name":"reading"}],
    "group_by":["u"],"select":[{"field":"u"}],"order_by":[],
    "having":[{"value":{"last":"n"},"comparison":"lt","literal":3}],
    "evidence":[{"path":"/group_by/0","quote":"Group samples by unit"},{"path":"/select/0","quote":"Print unit"},
    {"path":"/having/0","quote":"final reading below three"}]},"uncovered":[]}}' > role-goal
check() { "$bin" "$root" "$worker" "${1:-goal-catalog}" "$available" picks goal-spec route "${2:-role-goal}" "$here/cli-guarantees.json" request.txt; }
check | jq -e '.providers[0] | .status=="complete" and .grounding.source=="measurements" and
  .planned_operations[0].parameters.fields=="unit,reading" and .grounding.layout[1].column==1 and
  ([.grounding.evidence[]|select(.byte_end<=.byte_start)]|length)==0 and
  (.planned_operations|map(.outcome))==["decode_measurements","group_rows","select_group_row","filter_records","ordered_column"]' >/dev/null
jq '(.r.goal|= (del(.having) | .where=[{field:"n",comparison:"lt",literal:3}] |
  .evidence[2].path="/where/0"))' role-goal > prefilter
check goal-catalog prefilter | jq -e '.providers[0].planned_operations|map(.outcome)|
  .[0:3]==["decode_measurements","filter_records","group_rows"]' >/dev/null
for phase in before after; do
    if [[ $phase == before ]]; then
        jq '.r.goal.select += [{last:"n"}] |
            .r.goal.conditions=[{value:{field:"n"},comparison:"lt",literal:3}] |
            del(.r.goal.having) | .r.goal.evidence[2].path="/conditions/0" |
            .r.goal.evidence += [{path:"/select/1",quote:"final reading"}]' role-goal > unified
    else
        jq '.r.goal.conditions=.r.goal.having | del(.r.goal.having) |
           .r.goal.evidence[2].path="/conditions/0"' role-goal > unified
    fi
    check goal-catalog unified | jq -e --arg phase "$phase" '.providers[0].grounding.verified_row_expression |
        .kind=="project" and (if $phase=="before" then
           .input.kind=="representative" and .input.input.kind=="filter"
         else .input.kind=="filter" and .input.input.kind=="representative" end)' >/dev/null
done
for edit in '.r.goal.having=.r.goal.conditions' '.r.goal.conditions[0].value="n"' \
            '.r.goal.evidence[2].path="/having/0"'; do
    jq "$edit" unified > bad
    check goal-catalog bad | jq -e '.interpretation_errors.r!=null' >/dev/null
done
for change in 'del(.r.goal.evidence[0])' '.r.goal.evidence[0].quote="invented words"' \
    '.r.goal.evidence[0].path="/where/999"' '.r.goal.select[0]={"field":"absent"}' \
    '.r.operations=[]' '.r.goal.fields[1].id="u"' '.r.goal.fields={"invalid":"object"}'; do
    jq "$change" role-goal > bad
    check goal-catalog bad | jq -e '.providers==[] and (.interpretation_errors.r|type)=="string"' >/dev/null
done
# A uniquely anchored sibling resolves the repeated "unit" in the Print sentence.
# Without that anchor a repeated quote cannot discharge the clause on its own.
jq '.r.goal.select += [{last:"n"}] | .r.goal.evidence += [{path:"/select/1",quote:"unit"}]' role-goal > repeated
check goal-catalog repeated | jq -e '.providers[0].grounding.evidence[-1] |
  .located_by=="sibling_sentence" and .byte_start==29' >/dev/null
jq '.r.goal.evidence[1].quote="unit"' role-goal > repeated
check goal-catalog repeated | jq -e '.interpretation_errors.r|contains("occurrence")' >/dev/null
jq '.r.goal.evidence[1].occurrence=2' repeated > explicit
check goal-catalog explicit | jq -e '.providers[0].grounding.evidence[1].byte_start==29' >/dev/null
# Only a containing, unique source span for the same value can locate the
# repeated projection across sentences. A different winner cannot support it.
cp request.txt prior-request
echo 'Print the final reading.' >> request.txt
jq '.r.goal.select += [{last:"n"}] | .r.goal.evidence += [{path:"/select/1",quote:"final reading"}]' role-goal > bound
check goal-catalog bound | jq -e '.providers[0].grounding.evidence[-1].located_by=="same_expression_span"' >/dev/null
jq '.r.goal.select[1]={first:"n"}' bound > other
check goal-catalog other | jq -e '.interpretation_errors.r|contains("occurrence")' >/dev/null
jq '.r.goal.order_by=[{value:{last:"n"},direction:"asc"}] |
    .r.goal.evidence += [{path:"/order_by/0",quote:"Print the final reading."}]' bound > conflict
check goal-catalog conflict | jq -e '.interpretation_errors.r|contains("occurrence")' >/dev/null
mv prior-request request.txt
jq '.r.goal.fields[0].name="raw"' role-goal > missing
check goal-catalog missing | jq -e '.providers==[] and .unresolved_goals.r != null' >/dev/null
jq '.r.goal.fields[1].case="lowercase" | .r.goal.evidence += [{path:"/fields/1/case",quote:"reading below three"}]' role-goal > missing
check goal-catalog missing | jq -e '.providers==[] and .unresolved_goals.r != null' >/dev/null
jq '.providers|=map(select(.id!="measurements"))' goal-catalog > absent
check absent | jq -e '.unresolved_goals.r!=null and .interpretation_errors==null' >/dev/null
jq '.providers+=[(.providers[-1]|.id="measurements2" | .row_source.fields.unit.meaning="organizational unit")]' goal-catalog > ambiguous
check ambiguous | jq -e '.providers==[] and .clarifications.r!=null' >/dev/null
echo '{"r":{"operations":[{"outcome":"decode_measurements","parameters":{"fields":"unsupported"}}],"uncovered":[]}}' > invalid-selector
check goal-catalog invalid-selector | jq -e '.interpretation_errors.r|contains("Unsupported selector")' >/dev/null

# Matching MIME types must not bypass a semantic goal.
jq --slurpfile req role-goal '.roles[0].requirement=$req[0].r' goal-spec |
  jq --argjson proposal '[{"bindings":{"r":"adapter"}}]' --argjson selection '[{"bindings":{"r":"adapter"}}]' \
    --argjson adapters '[{"adapter":{"input_type":"text/measurements","output_type":"text/plain","content":"whole","multiple":false}}]' \
    -f "$here/route.jq" | jq -e '.rows[0].bound==false' >/dev/null

jq '.roles += [(.roles[0]|.id="second")]' goal-spec > two-spec
jq '.rows += [{role:"second",bound:false}]' route > two-route
jq --slurpfile missing missing '.second=$missing[0].r' role-goal > two-goals
"$bin" "$root" "$worker" goal-catalog "$available" picks two-spec two-route two-goals "$here/cli-guarantees.json" request.txt |
    jq -e '(.providers|length)==1 and .unresolved_goals.second!=null' >/dev/null

# Change only the requested basis for the representative row. The custom
# reader knows each field's domain and supplies original row order.
jq '(.providers[]|select(.id=="measurements").row_source.fields) |=
    (.reading.domain="integer" | .unit.domain="text")' goal-catalog > typed-source
printf '%s\n' 'Group samples by unit. Print the chosen reading. Pick the earliest sample in the file. For the alternative, use the highest reading. The secondary column is the unit.' > request.txt
jq '.r.goal.select=[{chosen:"n"}] | del(.r.goal.having) |
  .r.goal.evidence=[{path:"/group_by/0",quote:"Group samples by unit"},{path:"/select/0",quote:"Print the chosen reading"}] |
  .r.goal.winner={first_in_file:"earliest sample in the file"}' role-goal > choose
check typed-source choose | jq -e '.providers[0] |
  .grounding.winner.criterion=="first_in_file" and (.grounding.winner|has("rank_field")|not) and
  (.planned_operations[] | select(.outcome=="select_group_row").parameters.order_by)==""' >/dev/null
jq '.r.goal.winner={highest_integer:"highest reading"}' choose > ranked
check typed-source ranked | jq -e '.providers[0] |
  .grounding.winner.rank_field=="n" and .grounding.winner.domain_evidence=="reader contract" and
  (.planned_operations[] | select(.outcome=="select_group_row").parameters.order_by)=="1:num:desc"' >/dev/null
jq '.r.goal.winner={lowest_integer:"the unit."}' ranked > bad
check typed-source bad | jq -e '.interpretation_errors.r|contains("integer field")' >/dev/null
jq '.r.goal.winner={lowest_integer:"earliest sample"}' ranked > bad
check typed-source bad | jq -e '.clarifications.r|contains("integer field")' >/dev/null
jq '.r.goal.winner={highest_integer:"made-up quote"}' ranked > bad
check typed-source bad | jq -e '.interpretation_errors.r|contains("Missing source quote")' >/dev/null
jq '.r.goal.select[0]={last:"n"}' ranked > bad
check typed-source bad | jq -e '.interpretation_errors.r|contains("Conflicting row")' >/dev/null
# An untyped direct layout supplies no numeric evidence. An integer on a
# different column, or a shared identifier suffix, cannot authorize the rank.
check goal-catalog ranked | jq -e '.clarifications.r|contains("signed integer")' >/dev/null
echo 'Fields in order are unit (integer), reading (text).' >> request.txt
check goal-catalog ranked | jq -e '.interpretation_errors.r|contains("integer field")' >/dev/null
echo 'Choose unreadings by priority.' >> request.txt
jq '.r.goal.winner={highest_integer:"unreadings"}' ranked > bad
check typed-source bad | jq -e '.clarifications.r|contains("integer field")' >/dev/null
echo 'The permitted reading is first in line. The peak reading (integer) is archived.' > request.txt
echo 'Group samples by unit. Print the chosen reading. Use the highest reading.' >> request.txt
jq '.providers[] |= if .id=="measurements" then .row_source.fields["peak reading"]={meaning:"peak value"} else . end' goal-catalog > compound-source
jq '.r.goal.fields += [{id:"other",name:"peak reading"}]' ranked > compound
check compound-source compound | jq -e '.clarifications.r|contains("signed integer")' >/dev/null
jq '.r.goal.evidence += [{path:"/winner/highest_integer",quote:"Use the highest reading."}]' ranked > leaf
check typed-source leaf | jq -e '.providers[0].grounding.winner |
   .quote=="highest reading" and .byte_end-.byte_start==(.quote|utf8bytelength)' >/dev/null
jq '.r.goal.evidence[-1].quote="Print the chosen reading"' leaf > bad
check typed-source bad | jq -e '.interpretation_errors.r|contains("Conflicting winner evidence")' >/dev/null

# Short-form clauses retain the source phrase for every projected column.
# A malformed second output must fail the entire response.
jq -n '{
 input_type:"text/tab-separated-values", outputs:[{
 text:"Work document codes", output_type:"text/plain",uncovered:[],row_report:{
 fields:["work","document","state"],group_by:{fields:["work"],quote:"for each work"},
 winner:{first_in_file:"first document"},select:{fields:["work","document"],quote:"work and document"},
 having:[{field:"state",comparison:"eq",literal:"ok",quote:"state is ok"}],
 order_by:[{field:"work",direction:"asc",quote:"alphabetical work order"}]}}]}' > short
jq -e -L "$here" 'include "interpret-shape"; report_envelope | .roles[0].requirement.goal |
  .select==[{field:"work"},{chosen:"document"}] and .having[0].value=={chosen:"state"} and
  ([.evidence[]|select(.path|startswith("/select/"))|.quote]==["work and document","work and document"])' short >/dev/null
for mutation in '.outputs += [(.outputs[0]|del(.row_report.select.quote))]' \
    '.outputs[0].row_report.unhandled=true' '.outputs[0].goal={}' '.outputs[0].row_report.where=null'; do
    jq "$mutation" short > malformed
    if jq -e -L "$here" 'include "interpret-shape";report_envelope' malformed >/dev/null 2>&1; then
        echo "Accepted malformed row report: $mutation" >&2
        exit 1
    fi
done

# Group statistics, their filters and their ordering can use the same value.
# Their arguments refer to the source layout even when output order differs.
jq '.outputs[0].row_report |= (del(.winner,.having) |
  .fields=["document","work","pages"] |
  .select.fields=["work",{count_distinct:"document"},{min:"pages"},{count:"*"}] |
  .order_by[0].field={min:"pages"} |
  .having=[{field:{sum:"pages"},comparison:"gt",literal:3,quote:"more than three pages"}])' short > measures
jq -e -L "$here" 'include "interpret-shape"; report_envelope | .roles[0].requirement.goal |
  (has("winner")|not) and (.fields|map(.name))==["document","work","pages"] and
  .select==[{field:"work"},{count_distinct:"document"},{min:"pages"},{count:"*"}] and
  .order_by[0].value=={min:"pages"} and .having[0].value=={sum:"pages"}' measures >/dev/null
for mutation in '.select.fields=["work","pages"]' '.select.fields=[{min:"computed_min"}]' \
    '.select.fields=[{min:"pages",max:"pages"}]' '.select.fields=[{count:"pages"}]' \
    '.group_by.fields=["unknown"]' '.order_by[0].field={unknown:"document"}' \
    '.having[0].field={sum:["pages"]}'; do
    jq ".outputs[0].row_report |= ($mutation)" measures > malformed
    if jq -e -L "$here" 'include "interpret-shape";report_envelope' malformed >/dev/null 2>&1; then
        echo "Accepted invalid group statistic: $mutation" >&2
        exit 1
    fi
done

# Typical winner phrases name both the returned label and its numerical score.
# The declared domains can distinguish them; two integers or an unknown
# co-candidate must remain ambiguous.
echo 'Choose the unit with the highest reading.' >> request.txt
jq '.r.goal.winner={highest_integer:"the unit with the highest reading"}' ranked > broad
check typed-source broad | jq -e '.providers[0].grounding.winner.rank_field=="n"' >/dev/null
jq '(.providers[]|select(.id=="measurements").row_source.fields.unit.domain)="integer"' typed-source > two-integers
check two-integers broad | jq -e '.clarifications.r|contains("integer fields")' >/dev/null
jq 'del(.providers[]|select(.id=="measurements").row_source.fields.unit.domain)' typed-source > one-unknown
check one-unknown broad | jq -e '.clarifications.r|contains("integer ranking")' >/dev/null

echo 'For each unit choose its last reading. Keep its last reading only if it is under three. Print the chosen reading.' > request.txt
jq '.r.goal.group_by=["u"]|.r.goal.select=[{chosen:"n"}]|.r.goal.winner={last_in_file:"last reading"}|
    .r.goal.having=[{value:{chosen:"n"},comparison:"lt",literal:3}]|
    .r.goal.evidence=[{path:"/group_by/0",quote:"For each unit"},{path:"/select/0",quote:"Print the chosen reading"},
                      {path:"/having/0",quote:"under three"}]' choose > repeated-winner
check typed-source repeated-winner | jq -e '.providers[0].grounding.winner.located_by=="chosen_value_sentence"' >/dev/null
jq 'del(.r.goal.having) | .r.goal.evidence |= map(select(.path!="/having/0"))' repeated-winner > ambiguous-winner
check typed-source ambiguous-winner | jq -e '.interpretation_errors.r |contains("occurrence")' >/dev/null

# Two tests on the same integer field can have different owners in one report.
# UTF-8 before the quotes exercises the source offsets passed to ICU.
echo 'Résumé. For each unit take the last reading below 9. Output that reading only if it exceeds 2. Print the chosen reading.' > request.txt
jq '.r.goal |= (del(.having) | .winner={last_in_file:"last reading"} |
    .predicates=[{field:"n",comparison:"lt",literal:9,subject:"last reading below 9",test:"below 9",if_best_fails:"use_alternative"},
                 {field:"n",comparison:"gt",literal:2,subject:"that reading",test:"exceeds 2",if_best_fails:"omit_group"}] |
    .evidence=[{path:"/group_by/0",quote:"For each unit"},{path:"/select/0",quote:"Output that reading"},
               {path:"/predicates/0",quote:"the last reading below 9"},{path:"/predicates/1",quote:"only if it exceeds 2"}])' repeated-winner > scoped
check typed-source scoped | jq -e '.providers[0] |
    (.grounding.predicate_scopes|map(.target))==["input_row","chosen_row"] and
    (.planned_operations|map(.outcome)|map(select(.=="filter_records" or .=="select_group_row")))==["filter_records","select_group_row","filter_records"]' >/dev/null
for mutation in '.predicates[0].if_best_fails="omit_group"' '.predicates[1].if_best_fails="use_alternative"' \
                '.predicates[1].subject="hat reading"' '.predicates[1].test="exceeds 7"' \
                '.evidence[1].quote="Print the chosen reading"' '.where=[{field:"n",comparison:"gt",literal:1}]'; do
    jq ".r.goal |= ($mutation)" scoped > bad
    check typed-source bad | jq -e '.providers==[] and ((.interpretation_errors.r // .clarifications.r)|type=="string")' >/dev/null
done
# Input evidence in a prior sentence cannot supply the subject of a later guard.
jq '.r.goal.predicates[1].subject="last reading"' scoped > bad
check typed-source bad | jq -e '.providers==[]' >/dev/null
# A representative test in either old spelling cannot bypass the scoped handoff.
jq -e -L "$here" 'include "interpret-shape"; report_envelope | valid_report_handoff({
  group_report:{first:true,grounded:true,inputs:["text/tab-separated-values"],predicate_scope:true}})|not' short >/dev/null
jq -ne -L "$here" 'include "interpret-shape";
    ({select:[{first:"x"}],having:[{value:{first:"y"}}]}|has_unscoped_row_test) and
    ({select:[{sum:"x"}],having:[{value:{sum:"x"}}]}|has_unscoped_row_test|not)' >/dev/null

# The winner and eligible set may be adjacent phrases with a partitive relation.
# An unrelated verb or sentence boundary between the same phrases is insufficient.
echo 'For each unit find the highest reading among samples below 9. Print the chosen reading.' > request.txt
jq '.r.goal |= (.winner={highest_integer:"highest reading"} | .predicates=.predicates[:1] |
     .predicates[0].subject="samples below 9" | .evidence[1].quote="Print the chosen reading" |
     .evidence=.evidence[:3] | .evidence[2].quote="samples below 9")' scoped > partitive
check typed-source partitive | jq -e '.providers[0].grounding.predicate_scopes[0] |
    .target=="input_row" and .set_relation=="among"' >/dev/null
sed -i 's/ among /, then report /' request.txt
check typed-source partitive | jq -e '.providers==[] and .clarifications.r!=null' >/dev/null

# A determiner can be inside the winner citation and outside the subject.
echo 'For each unit choose its last reading below 9. Print the chosen reading.' > request.txt
jq '.r.goal |= (.winner={last_in_file:"its last reading below 9"} |
   .predicates[0].subject="last reading below 9" | .evidence[2].quote="its last reading below 9")' partitive > article
check typed-source article | jq -e '.providers[0].grounding.predicate_scopes[0].target=="input_row"' >/dev/null
jq '.r.goal.predicates[0].subject="reading below 9"' article > bad
check typed-source bad | jq -e '.providers==[]' >/dev/null
# The letters "it" in "its" are not the separate projected pronoun "it".
echo 'For each unit choose its last reading. Return it only if its value exceeds 2.' > request.txt
jq '.r.goal |= (del(.having) | .winner={last_in_file:"last reading"} |
   .predicates=[{field:"n",comparison:"gt",literal:2,subject:"it",test:"value exceeds 2",if_best_fails:"omit_group"}] |
   .evidence=[{path:"/group_by/0",quote:"For each unit"},{path:"/select/0",quote:"Return it"},
              {path:"/predicates/0",quote:"only if its value exceeds 2"}])' repeated-winner > possessive
check typed-source possessive | jq -e '.providers[0].grounding.predicate_scopes[0].target=="chosen_row"' >/dev/null

# Source IDs count ICU segments. Repeated words at different byte offsets retain
# their identity, including after a multibyte character.
echo 'Café. For each unit choose the last reading below three. Print the chosen reading. Ignore reading below three.' > request.txt
"$bin" source-words request.txt > words.json
jq -e '.[0]=={id:1,text:"Café",byte_start:0,byte_end:5} and .[1].text=="." and .[19].text=="below"' words.json >/dev/null
jq '.r.goal |= (.winner={last_in_file:[8,9]} |
    .predicates=[{field:"n",comparison:"lt",literal:3,subject:[8,11],test:[10,11],if_best_fails:"use_alternative"}] |
    .evidence=[{path:"/group_by/0",quote:[3,5]},{path:"/select/0",quote:[13,16]},
               {path:"/predicates/0",quote:[8,11]}])' article > indexed
check typed-source indexed | jq -e '.providers[0].grounding as $g |
    $g.winner.byte_start==32 and $g.winner.word_range==[8,9] and
    ($g.predicate_scopes[0] | .target=="input_row" and .subject_bytes==[32,56]
     and .test_bytes==[45,56] and .test_words==[10,11])' >/dev/null
for change in '.predicates[0].test=[20,21]' '.predicates[0].test=[9,9]' '.predicates[0].subject=[19,21]' \
    '.predicates[0].test=[11,10]' '.predicates[0].test=[0,11]' '.predicates[0].test=[10,99]' \
    '.predicates[0].test=[10.5,11]' '.predicates[0].literal=4' '.evidence[0].occurrence=1' \
    '.winner.last_in_file=[0,9]' '.predicates[0].if_best_fails="omit_group"'; do
    jq ".r.goal |= ($change)" indexed > bad
    check typed-source bad | jq -e '.providers==[] and ((.interpretation_errors.r // .clarifications.r)|type=="string")' >/dev/null
done
# An explicit evidence record cannot move an indexed winner to another instance
# of the same wording later in the request.
jq '.r.goal.winner={last_in_file:[9,9]} | .r.goal.evidence += [{path:"/winner",quote:[19,19]}]' indexed > bad
check typed-source bad | jq -e '.interpretation_errors.r|contains("different occurrence")' >/dev/null
jq '.outputs[0].row_report|=(del(.having)|
    .predicates=[{field:"state",comparison:"eq",literal:"ok",if_best_fails:"omit_group",subject:[7,8],test:[10,12]}])' short |
    jq -e -L "$here" 'include "interpret-shape";report_envelope|.roles[0].requirement.goal |
      (.evidence|map(select(.path=="/predicates/0").quote))==[[7,12]] and .predicates[0].test==[10,12]' >/dev/null
# A clipped eligibility quote can still identify its noun phrase if the same
# subject contains the indexed test and the winner. A different occurrence
# of the same words cannot supply that proof.
jq '.r.goal.evidence[2].quote="below three" | .r.goal.evidence[2].occurrence=1 |
    .r.goal.predicates[0].subject="last reading below three"' indexed > clipped-index
check typed-source clipped-index | jq -e '.providers[0].grounding.predicate_scopes[0].target=="input_row"' >/dev/null
jq '.r.goal.evidence[2].occurrence=2 | .r.goal.predicates[0].test=[20,21]' clipped-index > bad
check typed-source bad | jq -e '.providers==[]' >/dev/null
# A serialized pair is unambiguous only when it is not a literal source quote.
jq -ne -L "$here" 'include "interpret-shape";
   ("[9,10]" | decode_test_id("marked open"))==[9,10] and
   ("[9,10]" | decode_test_id("match the literal [9,10]"))=="[9,10]" and
   ("[10,9]" | decode_test_id("marked open"))=="[10,9]" and
   ("[9,10] trailing" | decode_test_id("marked open"))=="[9,10] trailing"' >/dev/null


# Separate primary and tie evidence survives normalization and reaches the
# executable plan. A position criterion has no ties of its own.
echo 'Group samples by unit. Print the chosen reading. Use the highest reading. On equal readings keep the last entry.' > request.txt
jq '.r.goal += {tie_breaker:"last_in_file"} |
    .r.goal.evidence += [{path:"/tie_breaker",quote:"last entry"}]' ranked > tied
check typed-source tied | jq -e '.providers[0].grounding as $g |
  $g.winner.criterion=="highest_integer" and $g.winner.tie_breaker.criterion=="last_in_file" and
  $g.winner.tie_breaker.quote=="last entry" and
  any($g.verified_row_expression|..|objects; .which=="at_max" and .ties=="latest")' >/dev/null
for change in 'del(.winner)' '.winner={first_in_file:"last entry"}' '.tie_breaker="alphabetical"' \
    '.evidence |= map(select(.path!="/tie_breaker"))' '.evidence += [.evidence[-1]]' \
    '.evidence[-1].quote="highest reading"'; do
    jq ".r.goal |= ($change)" tied > bad
    check typed-source bad | jq -e '.providers==[]' >/dev/null
done
jq '.outputs[0].row_report |= (.winner={lowest_integer:"least cost"} |
   .tie_breaker={last_in_file:[11,14]} | del(.having))' short > tie-short
jq -e -L "$here" 'include "interpret-shape";report_envelope|.roles[0].requirement.goal |
   .winner=={lowest_integer:"least cost"} and .tie_breaker=="last_in_file" and
   any(.evidence[]; .=={path:"/tie_breaker",quote:[11,14]})' tie-short >/dev/null
for change in '.winner={last_in_file:"last record"}' 'del(.winner)' '.tie_breaker={}' \
    '.tie_breaker={lowest_integer:"price"}' '.tie_breaker={last_in_file:"last",first_in_file:"first"}'; do
    jq ".outputs[0].row_report |= ($change)" tie-short > bad
    if jq -e -L "$here" 'include "interpret-shape";report_envelope' bad >/dev/null 2>&1; then
        echo "Accepted invalid tie-breaker: $change" >&2; exit 1
    fi
done
# A copied type prefix can identify the ranking column in a positional file.
# The same spelling in a JSON object names a literal property.
echo 'Group samples by unit. Print the chosen reading. Pick the highest reading. Columns: unit, int reading.' > request.txt
jq '.r.goal.fields[1].name="int reading"' ranked > positional
for format in text/tab-separated-values application/json; do
    jq --arg format "$format" '.input_type=$format' goal-spec > direct-spec
    "$bin" "$root" "$worker" goal-catalog "$available" picks direct-spec route positional "$here/cli-guarantees.json" request.txt > direct-result
    if [[ $format == application/json ]]; then
        jq -e '.providers==[] and .clarifications.r!=null' direct-result >/dev/null
    else
        jq -e '.providers[0].grounding.winner | .rank_name=="reading" and .rank_field=="n"' direct-result >/dev/null
    fi
done
# Two positional columns with the same shortened name remain ambiguous;
# a type prefix absent from the English cannot invent numeric provenance.
jq '.input_type="text/tab-separated-values"' goal-spec > direct-spec
jq '.r.goal.fields += [{id:"extra",name:"integer reading"}]' positional > colliding
echo 'There is also an integer reading.' >> request.txt
"$bin" "$root" "$worker" goal-catalog "$available" picks direct-spec route colliding "$here/cli-guarantees.json" request.txt |
  jq -e '.providers==[] and .clarifications.r!=null' >/dev/null
echo 'Group samples by unit. Print the chosen reading. Pick the highest reading. Columns: unit, reading.' > request.txt
"$bin" "$root" "$worker" goal-catalog "$available" picks direct-spec route positional "$here/cli-guarantees.json" request.txt |
  jq -e '.providers==[]' >/dev/null

# The named numeric field survives a winner quote also mentioning the selected
# item. A different cited numeric field and a file-position winner cannot use it.
echo 'Group samples by unit. Print the chosen reading. Choose the unit with highest reading. Only consider readings below three.' > request.txt
jq '.r.goal |= (.winner={highest_integer:"the unit with highest reading"} | .ranking_field="n" |
  .predicates=[{field:"n",comparison:"lt",literal:3,population:"candidates",if_best_fails:"use_alternative"}] |
  .evidence += [{path:"/predicates/0",quote:"Only consider readings below three"}])' ranked > population
check typed-source population | jq -e '.providers[0].grounding as $g |
  $g.winner.rank_field=="n" and $g.winner.binding=="cited_field" and
  ($g.predicate_scopes[0]|.requires_contrast and .target=="input_row")' >/dev/null
for change in '.ranking_field="u"' '.ranking_field="absent"' '.winner={first_in_file:"highest reading"}' \
    '.predicates[0].if_best_fails="omit_group"' '.predicates[0].literal=4'; do
    jq ".r.goal |= ($change)" population > bad
    check typed-source bad | jq -e '.providers==[]' >/dev/null
done
jq '.outputs[0].uncovered=["preserve this obligation"] | .uncovered=.outputs[0].uncovered | del(.outputs[0].uncovered)' short > misplaced
jq -e -L "$here" 'include "interpret-shape"; report_envelope |
    .roles[0].requirement.uncovered==["preserve this obligation"]' misplaced >/dev/null
for change in '.outputs += .outputs' '.outputs[0].uncovered=[]' '.uncovered=null'; do
    jq "$change" misplaced | jq -e -L "$here" 'include "interpret-shape"; [report_envelope]|length==0' >/dev/null
done

# Preserve the original evidence and obligations while deriving a population
# from a refused legacy answer. A different role's successful plan stays intact.
jq '{failed:.r,working:.r}' scoped > scoped-roles
echo '{"clarifications":{"failed":"ambiguous scope"}}' > scope-issues
jq --slurpfile emission scope-issues -f "$here/population-handoff.jq" scoped-roles > recovered
jq -e --slurpfile original scoped-roles '.working==$original[0].working and
  .failed.goal.evidence==$original[0].failed.goal.evidence and
  .failed.uncovered==$original[0].failed.uncovered and
  ([.failed.goal.predicates[].population]==["candidates","winner"])' recovered >/dev/null
# An implicitly resolved rank has the same typed identity as an explicit one.
jq 'del(.r.goal.ranking_field)' population > inferred
check typed-source inferred | jq -e '.providers[0].grounding.winner |
  .rank_field=="n" and .field_resolution=="unique_valid_reference"' >/dev/null

if [[ ${TEST_RANK_REFERENCES:-0} == 1 ]]; then
    jq '(.providers[]|select(.id=="measurements").row_source.fields).sample={domain:"text",meaning:"sample identifier"}' typed-source > rank-reader
    jq '.r.goal |= (.fields += [{id:"s",name:"sample"}] | .select=[{chosen:"s"}] |
        .tie_breaker="last_in_file" | .evidence=[
          {path:"/group_by/0",quote:"each unit"},{path:"/select/0",quote:"Print the chosen sample"},
          {path:"/tie_breaker",quote:"last sample in file order"}])' ranked > repeated
    main='For each unit, choose the sample with the highest reading across all records.'
    tie='Among records tied for that highest reading, use the last sample in file order.'
    write_request() { echo "Résumé. $1 $2 Print the chosen sample." > request.txt; }
    for order in primary-first tie-first; do
        if [[ $order == primary-first ]]; then write_request "$main" "$tie"; else write_request "$tie" "$main"; fi
        check rank-reader repeated > actual
        jq -e --arg order "$order" '.providers[0].grounding.winner |
          .located_by=="rank_and_tie_sentences" and .rank_field=="n" and
          ((.byte_start<.tie_reference_start)==($order=="primary-first"))' actual >/dev/null
        python3 - <<'PY'
import json
from pathlib import Path
r=json.loads(Path("actual").read_text())["providers"][0]["grounding"]["winner"]
source=Path("request.txt").read_bytes()
assert source[r["byte_start"]:r["byte_end"]]==source[r["tie_reference_start"]:r["tie_reference_end"]]==b"highest reading"
PY
    done
    "$bin" source-words request.txt > word-ids
    jq --slurpfile w word-ids '(.r.goal.evidence[]|select(.path=="/group_by/0").quote)=
      [($w[0][]|select(.text=="each").id),($w[0][]|select(.text=="unit").id)]' repeated > indexed
    check rank-reader indexed | jq -e '.providers[0].grounding.winner.located_by=="rank_and_tie_sentences"' >/dev/null
    # Explicit offsets continue to work on installations without the parser.
    jq '.r.goal.evidence += [{path:"/winner",quote:"highest reading",occurrence:2}]' repeated > specific
    UDPIPE_MODEL= check rank-reader specific | jq -e '.providers[0].grounding.winner.occurrence==2' >/dev/null
    UDPIPE_MODEL= check rank-reader repeated | jq -e '.providers==[]' >/dev/null
    for change in '.tie_breaker="first_in_file"' '.winner={lowest_integer:"highest reading"}' \
        '.winner={highest_integer:"reading"}' '.ranking_field="u"'; do
        jq ".r.goal |= ($change)" repeated > bad
        check rank-reader bad | jq -e '.providers==[]' >/dev/null
    done
    for alternative in "${main/across all records/among failed samples}" \
        "${main/choose/do not choose}" "${main/reading across/reading or lowest cost across}"; do
        write_request "$alternative" "$tie"
        check rank-reader repeated | jq -e '.providers==[]' >/dev/null
    done
    for alternative in "${tie/reading,/reading of rejected samples,}" \
        "${tie/Among records/Among rejected records}" "${tie/Among records/Among invoices}" \
        "${tie/tied for that/ranked against the}" "$tie There is another highest reading."; do
        write_request "$main" "$alternative"
        check rank-reader repeated | jq -e '.providers==[]' >/dev/null
    done
fi

# B64 stays isolated during the V5 transition. Exercise its ordinary planner
# entry point with a qualified group reference and nominated tie population.
# Enable explicitly to reproduce the open positive-control failure (see B64).
if [[ ${TEST_RANK_REFERENCES:-0} == 1 && ${TEST_RANK_CONSENSUS:-0} == 1 ]]; then
    (
        export UNLLM_COMPARE_RANK_READINGS=1
        ranked_rule='For each unit, select the sample with the highest reading across all records in that unit.'
        on_tie='If multiple samples tie for the highest reading, take the last sample in file order.'
        source_request() { echo "$1 $2 Print the chosen sample. ${3:-}" > request.txt; }
        source_request "$ranked_rule" "$on_tie"
        check rank-reader repeated | jq -e '.providers[0].grounding as $g |
           ($g.winner.compared_occurrences|length)==2 and $g.winner.rank_field=="n" and
           $g.verified_row_expression!=null' >/dev/null
        source_request "$on_tie" "$ranked_rule"
        check rank-reader repeated | jq -e '.providers[0].grounding.winner |
          .compared_occurrences[0][0]>.compared_occurrences[1][0]' >/dev/null
        for extra in 'Ignore samples that failed inspection.' 'Sort by reading.'; do
            source_request "$ranked_rule" "$on_tie" "$extra"
            check rank-reader repeated | jq -e '.providers==[] and .clarifications.r!=null' >/dev/null
        done
        for conflict in "${on_tie/multiple samples/rejected samples}" "${on_tie/multiple samples/invoices}" \
                        "${on_tie/file order/calendar order}"; do
            source_request "$ranked_rule" "$conflict"
            check rank-reader repeated | jq -e '.providers==[]' >/dev/null
        done
    )
fi
