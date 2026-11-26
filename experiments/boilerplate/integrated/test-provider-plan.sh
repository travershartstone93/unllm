#!/bin/bash
# Change the catalog while keeping the executable, requirement and source files fixed.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
bin=$(realpath "$1") root=$(realpath "$2") worker=$(realpath "$3")
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cd "$work"
cat > catalog <<'JSON'
{"types":{"words":"std::vector<std::string>","numbers":"std::vector<int>"},
 "outcomes":{"word_lengths":{"parameters":{}}},
 "providers":[
 {"id":"parse","brick":"A","from":"in:text/plain","to":"words","header":"demo.hpp","call":"read_words"},
 {"id":"sizes","brick":"B","effect":"word_lengths","from":"words","to":"numbers","header":"demo.hpp","call":"sizes"},
 {"id":"wrong","brick":"D","effect":"word_offsets","from":"words","to":"numbers","header":"demo.hpp","call":"wrong"},
 {"id":"save","brick":"C","from":"numbers","to":"out:text/plain","header":"demo.hpp","call":"save"}]}
JSON
echo '[{"id":"D"},{"id":"B"},{"id":"A"},{"id":"C"}]' > available
echo '[{"id":"D"}]' > picks
echo '{"input_type":"text/plain","roles":[{"id":"r","output_type":"text/plain","content":"whole","multiple":false}]}' > spec
echo '{"rows":[{"role":"r","bound":false}]}' > route
echo '{"r":{"outcome":"word_lengths","parameters":{},"uncovered":[]}}' > goal
plan() { "$bin" "$root" "$worker" "$1" "$2" picks spec route goal; }
plan catalog available > full
jq -e '.providers[0] | .status=="complete" and .bricks==["A","B","C"] and .plan.proof.wire_derivation!=null and .typed_gaps==[]' full >/dev/null
jq '.providers|=reverse' catalog > reversed
plan reversed available | jq -e --slurpfile f full '.providers[0].source==$f[0].providers[0].source' >/dev/null
cat > provider_types.hpp <<'CPP'
#pragma once
#include <string>
#include <vector>
CPP
cat > demo.hpp <<'CPP'
#pragma once
#include "provider_types.hpp"
#include <fstream>
inline std::vector<std::string> read_words(const char* path) {
    std::ifstream in(path); std::vector<std::string> result;
    for (std::string s; in >> s;) result.push_back(s);
    return result;
}
inline std::vector<int> sizes(const std::vector<std::string>& words) {
    std::vector<int> result;
    for (const auto& word : words) result.push_back(static_cast<int>(word.size()));
    return result;
}
inline void save(const std::vector<int>& values, const char* path) {
    std::ofstream out(path);
    for (int v : values) out << v << '\n';
}
CPP
jq -r '.providers[0].source' full > component.hpp
printf '%s\n' '#include "component.hpp"' 'int main(){component_0("words","lengths");}' > main.cpp
c++ -std=c++17 main.cpp -o demo
echo 'a red train' > words
./demo
diff -u <(printf '1\n3\n5\n') lengths
echo '[{"id":"B"},{"id":"D"}]' > partial
plan catalog partial | jq -e '.providers[0] | .status=="partial" and .bricks==["B"] and
 (.plan.steps|map(.provider))==[null,"sizes",null] and (.typed_gaps|map([.from,.to]))==[["in:text/plain","words"],["numbers","out:text/plain"]]' >/dev/null
echo '[{"id":"A"},{"id":"C"},{"id":"D"}]' > unavailable
plan catalog unavailable | jq -e '.providers==[] and (.gaps.r|contains("word_lengths"))' >/dev/null
# An unrecognized runtime claim is open evidence on otherwise usable wiring.
jq '.r.runtime=["atomic_write"]' goal > with-claim
"$bin" "$root" "$worker" catalog available picks spec route with-claim |
    jq -e --slurpfile f full '.providers[0] | .source==$f[0].providers[0].source and .status=="partial"
      and .typed_gaps==[] and .runtime==[] and (.uncovered[0]|contains("atomic_write"))' >/dev/null
# A repeated observable has independent parameters and order, even with identical ports.
cat >> demo.hpp <<'CPP'
inline std::vector<int> affine(std::vector<int> values,int factor,int offset) {
    for(auto& value:values) value=factor*value+offset;
    return values;
}
CPP
jq '.outcomes.affine={parameters:{factor:"integer",offset:"integer"}} |
    .providers += [{id:"aff",brick:"B",effect:"affine",from:"numbers",to:"numbers",header:"demo.hpp",call:"affine",args:["factor","offset"]}]' catalog > multi
cat > goal <<'JSON'
{"r":{"operations":[{"outcome":"word_lengths","parameters":{}},{"outcome":"affine","parameters":{"factor":2,"offset":3}},{"outcome":"affine","parameters":{"factor":1,"offset":-5}}],"uncovered":[]}}
JSON
plan multi available > composed
jq -e '.providers[0]|.typed_gaps==[] and (.plan.steps|length)==5' composed >/dev/null
jq -r '.providers[0].source' composed > component.hpp
c++ -std=c++17 main.cpp -o demo
./demo
diff -u <(printf '0\n4\n8\n') lengths
jq '.r.operations[1].outcome="absent"' goal > bad-goal
"$bin" "$root" "$worker" multi available picks spec route bad-goal | jq -e '.providers==[] and (.gaps.r|contains("absent"))' >/dev/null

# A mined string enum is a quoted value in C++, unlike the legacy dispatcher tags.
# Exercise the same public metadata through vocabulary generation and native planning.
mkdir -p bundle/{providers,headers} components bricks
jq '.providers[1] += {effect:"select_group_row",call:"brick_miner::records::select_group_row",
                       args:["which","order_by","result_order"],header:"select.hpp"} |
    .outcomes={select_group_row:{meaning:"Choose one member",parameters:{which:"text",order_by:"text",result_order:"text"}}} |
    .base_outcomes=[] | .entry_outcomes={"text/plain":[]} | .format_terms={"fixture":"text/plain"}' catalog > bundle/providers/contracts.json
echo fixture > request.txt
"$here/vocabulary.sh" bundle/providers/contracts.json request.txt > vocabulary
jq -e '.profile=="sequence" and .outcomes.select_group_row.parameters.which.enum==["first","last"]
       and (.outcomes|has("group_rows")|not)' vocabulary >/dev/null
jq --slurpfile row_contracts "$here/row-outcomes.json" -f "$here/public-contracts.jq" bundle/providers/contracts.json > constrained
echo '{"r":{"outcome":"select_group_row","parameters":{"which":"first","order_by":"+02:num:desc,1:text:asc","result_order":"group"},"uncovered":[]}}' > goal
plan constrained available > components/emission.json
jq -e '.providers[0].source|contains("std::string(\"first\", 5)")' components/emission.json >/dev/null
for term in 'wrong' '1:num:ascending' '1:text:asc,' '-1:num:asc' '18446744073709551616:num:asc'; do
    jq --arg term "$term" '.r.parameters.order_by=$term' goal > invalid
    "$bin" "$root" "$worker" constrained available picks spec route invalid |
        jq -e '.providers==[] and (.interpretation_errors.r|contains("select_group_row.order_by"))' >/dev/null
done
jq '.r.parameters.which="max"' goal > invalid
"$bin" "$root" "$worker" constrained available picks spec route invalid |
    jq -e '.providers==[] and (.interpretation_errors.r|contains("select_group_row.which"))' >/dev/null

# The selected provider includes a shared header that was never picked.
# Have the preprocessor follow a macro include and a second hop across roots.
echo '[]' > components/helpers.json
cp provider_types.hpp bundle/providers/
cp demo.hpp bundle/providers/
printf '#define DETAIL "shared.hpp"\n#include DETAIL\n' > bundle/headers/select.hpp
mkdir -p bundle/providers/detail
echo '#include "detail/leaf.h"' > bundle/headers/shared.hpp
echo 'struct Dependency {};' > bundle/providers/detail/leaf.h
echo '#error unrelated header' > bundle/headers/unrelated.hpp
"$here/stage-headers.sh" "$work/bundle"
echo '#include "select.hpp"' | c++ -std=c++17 -Ibricks -x c++ -fsyntax-only -
[[ ! -e bricks/unrelated.hpp ]]

# The interpreter supplies only result fields. Exercise the normal native entry
# point and check field remapping across a reduction that discards source columns.
cat > report-catalog <<'JSON'
{"types":{"rows":"rows_t","row_groups":"groups_t","strings":"texts_t"},
 "outcomes":{
   "group_rows":{"parameters":{"keys":"text","group_order":"text"}},
   "select_group_row":{"parameters":{"which":"text","order_by":"text","result_order":"text"}},
   "annotate_group_measure":{"parameters":{"column":"column","keys":"text","measure":"text","value":"text"}},
   "aggregate_groups":{"parameters":{"measure":"text","value_column":"column","result_order":"text"}},
   "report_fields":{"parameters":{"fields":"text"}}},
 "providers":[]}
JSON
jq '.providers = ([["in:text/tab-separated-values","rows",null],["rows","row_groups","group_rows"],
 ["row_groups","rows","aggregate_groups"],["rows","rows","annotate_group_measure"],
 ["rows","strings","report_fields"],["strings","out:text/plain",null]] | to_entries |
 map({id:("p"+(.key|tostring)),brick:"B",from:.value[0],to:.value[1],effect:.value[2],
      call:"fn",header:"demo.hpp",args:[]}))' report-catalog > constrained
echo '{"input_type":"text/tab-separated-values","roles":[{"id":"r","output_type":"text/plain","content":"whole","multiple":false}]}' > spec
echo '{"r":{"report":{"columns":["value","unit","account"],"group_by":["account"],
      "select":[{"max":"value"},"account",{"count_distinct":"unit"}],
      "order_by":[{"value":"account","direction":"desc"}]},"uncovered":[]}}' > goal
plan constrained available | jq -e '.providers[0] |
  .status=="complete" and
  (.planned_operations|map(.outcome))==["annotate_group_measure","group_rows","aggregate_groups","report_fields"] and
  .planned_operations[1].parameters=={"keys":"2,3","group_order":"desc"} and
  .planned_operations[3].parameters.fields=="1,0,2"' >/dev/null
for edit in '.r.report.select=["unknown"]' '.r.report.filter={"equals":1}' '.r.operations=[{"outcome":"group_rows"}]'; do
    jq "$edit" goal > invalid
    "$bin" "$root" "$worker" constrained available picks spec route invalid |
        jq -e '.providers==[] and (.interpretation_errors.r|type=="string")' >/dev/null
done

# A grouped-report-only prompt cannot accept a legacy physical plan as a fresh answer.
echo '{"group_report":{"first":true,"inputs":["text/tab-separated-values"],"planner_operations":["group_rows"]}}' > intake
jq --slurpfile goal goal '.roles[0].requirement=$goal[0].r' spec > translated
jq -e -L "$here" --slurpfile vocab intake 'include "interpret-shape"; valid_report_handoff($vocab[0])' translated >/dev/null
jq '.roles[0].requirement={operations:[{outcome:"group_rows"}],runtime:[],uncovered:[]}' spec |
    jq -e -L "$here" --slurpfile vocab intake 'include "interpret-shape"; valid_report_handoff($vocab[0])|not' >/dev/null

# Report intake uses format evidence and contains no operation dictionary.
# The general pass is reached after an explicit deferral.
jq '.format_terms.tsv="text/tab-separated-values" | .public_sequence=["group_rows"] |
    .outcomes.group_rows={meaning:"Group records",parameters:{keys:"text"}}' bundle/providers/contracts.json > enriched
mv enriched bundle/providers/contracts.json
echo 'a headerless TSV input' > request.txt
unset BRICK_GROUNDED_REPORT BRICK_ROW_CHOICE BRICK_PREDICATE_SCOPE BRICK_SOURCE_WORDS BRICK_REPORT_VALUES BRICK_RANK_TIES
export BRICK_PROVIDER_PLANNER="$bin"
"$here/provider-prompt.sh" bundle > prompt
jq -e '.group_report.first and .group_report.grounded and .group_report.predicate_scope and
    .group_report.source_words and .outcomes=={}' vocabulary.json >/dev/null
grep -Fq 'tie_breaker' prompt
grep -Fq 'count_distinct' prompt
test -s source-words.json
BRICK_GROUNDED_REPORT=1 BRICK_ROW_CHOICE=1 BRICK_PREDICATE_SCOPE=1 BRICK_SOURCE_WORDS=1 \
    BRICK_REPORT_VALUES=1 BRICK_RANK_TIES=1 "$here/provider-prompt.sh" bundle > explicit-prompt
cmp prompt explicit-prompt
BRICK_GROUNDED_REPORT=0 "$here/provider-prompt.sh" bundle > legacy-prompt
jq -e '.group_report.first and (.group_report.grounded|not)' vocabulary.json >/dev/null
grep -Fq '{"general":true}' legacy-prompt
"$here/provider-prompt.sh" bundle general > general-prompt
jq -e '.group_report.first==false' vocabulary.json >/dev/null
# The reference dictionary must not look like a runtime object to copy into a role.
jq -Rn -e --slurpfile guarantees "$here/cli-guarantees.json" '
    [inputs | fromjson? | objects] as $examples |
    [$examples[] | select(has("runtime_guarantees")) | .runtime_guarantees] ==
        [($guarantees[0] | to_entries | map({id:.key,description:.value}))] and
    all($examples[]; (.runtime | type) != "object")
' general-prompt >/dev/null

# Group conditions operate on emitted group values, including unprinted values.
# Keep the released bundle out of this native planner test.
jq '.types += {rows:"rows_t",row_groups:"groups_t",strings:"texts_t"} |
    .outcomes += {filter_records:{parameters:{column:"column",type:"text",comparison:"text",value:"text"}},
        ordered_column:{parameters:{column:"column"}},rank_records:{parameters:{keys:"text",order_by:"text"}}} |
    .providers += ([["row_groups","rows","select_group_row"],["rows","rows","filter_records"],
        ["rows","strings","ordered_column"],["rows","rows","rank_records"]] |
        map({id:. [2],brick:"B",from:. [0],to:. [1],effect:. [2],call:"fn",header:"demo.hpp",args:[]}))' constrained > condition-catalog
cat > goal <<'JSON'
{"r":{"report":{"columns":["label","reading"],"group_by":["label"],"select":["label"],
  "order_by":[{"value":"label","direction":"asc"}],
  "having":[{"value":{"last":"reading"},"comparison":"lt","literal":3},
            {"value":"label","comparison":"ne","literal":"x"}]},"uncovered":[]}}
JSON
plan condition-catalog available > conditioned
jq -e '.providers[0] | .status=="complete" and
    (.planned_operations|map(.outcome))==["group_rows","select_group_row","filter_records","filter_records","ordered_column"] and
    .planned_operations[1].parameters.which=="last" and
    .planned_operations[2].parameters=={column:1,comparison:"lt",type:"int",value:"3"} and
    .planned_operations[3].parameters=={column:0,comparison:"ne",type:"text",value:"x"}' conditioned >/dev/null

# Exercise the planned order on repeated observations with a SQLite oracle.
# An early filter would incorrectly retain "a" and "x" would survive a lost second predicate.
python3 - <<'PY'
import json
import sqlite3
ops = json.load(open("conditioned"))["providers"][0]["planned_operations"]
db = sqlite3.connect(":memory:")
db.execute("create table readings(label text, reading text)")
db.executemany("insert into readings values (?,?)", [("a", "1"), ("b", "11"), ("a", "10"), ("b", "2"), ("x", "-1")])
query = "select rowid as pos, label as c0, reading as c1 from readings"
for op in ops:
    effect, p = op["outcome"], op["parameters"]
    if effect == "group_rows":
        key = "c" + p["keys"]
    elif effect == "select_group_row":
        assert p["which"] == "last"
        query = f"select * from (select *,row_number() over(partition by {key} order by pos desc) n from ({query})) where n=1"
    elif effect == "filter_records":
        col = f"c{p['column']}"
        if p["type"] == "int":
            col = f"cast({col} as integer)"
        literal = db.execute("select quote(?)", (int(p["value"]) if p["type"] == "int" else p["value"],)).fetchone()[0]
        operator = {"lt":"<", "ne":"<>"}[p["comparison"]]
        query = f"select * from ({query}) where {col} {operator} {literal}"
    else:
        assert effect == "ordered_column"
        query = f"select c{p['column']} from ({query}) order by {key}"
assert db.execute(query).fetchall() == [("b",)]
PY

# A condition-only source position needs a numbered column for filter_records.
jq '.r.report.having=[{value:{last_position:true},comparison:"ge",literal:2}]' goal > with-position
"$bin" "$root" "$worker" condition-catalog available picks spec route with-position |
    jq -e '.providers[0] | .status=="complete" and
       (.planned_operations|map(.outcome))==["rank_records","annotate_group_measure","group_rows","select_group_row","filter_records","ordered_column"]
       and .planned_operations[1].parameters.measure=="max" and .planned_operations[4].parameters.column==3' >/dev/null

# After a collapsing aggregate, field numbers refer to the reduced row layout.
jq '.r.report.select=["label"] | .r.report.having=[{value:{count:"*"},comparison:"gt",literal:1}]' goal > with-count
"$bin" "$root" "$worker" condition-catalog available picks spec route with-count |
    jq -e '.providers[0] | .status=="complete" and
       (.planned_operations|map(.outcome))==["group_rows","aggregate_groups","filter_records","ordered_column"]
       and .planned_operations[2].parameters.column==1' >/dev/null

jq 'del(.r.report.having)' goal > original-report
jq '.r.report.having=[]' goal > empty-conditions
for doc in original-report empty-conditions; do
    "$bin" "$root" "$worker" condition-catalog available picks spec route "$doc" |
        jq -e '.providers[0] | select(.status=="complete") | .planned_operations' > "$doc.ops"
done
cmp original-report.ops empty-conditions.ops

for edit in '.r.report.having=null' '.r.report.having={}' '.r.report.having[0].comparison="contains"' \
        '.r.report.having[0].literal=false' '.r.report.having[0].literal=0.5' \
        'del(.r.report.having[0].literal)' '.r.report.having[0].value="missing"' \
        '.r.report.having[0].extra=1'; do
    jq "$edit" goal > invalid
    "$bin" "$root" "$worker" condition-catalog available picks spec route invalid |
        jq -e '.providers==[] and (.interpretation_errors.r|type=="string")' >/dev/null
done

bash "$here/test-projection-repair.sh" "$bin"

# Use the same primitive catalog for native grounded and legacy reports.
bash "$here/test-grounded-report.sh" "$bin" "$root" "$worker" condition-catalog available

mkdir population-comparison-test
(cd population-comparison-test && bash "$here/test-population-comparison.sh")
