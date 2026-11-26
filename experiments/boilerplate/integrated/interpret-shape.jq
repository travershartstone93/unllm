# A grouped report describes output values separately from the source layout.
def row_clause_keys($keys): type=="object" and (keys_unsorted-$keys)==[];
def row_text: type=="string" and length>0;
def word_range: type=="array" and length==2 and all(.[]; type=="number" and floor==. and .>=1) and .[0]<=.[1];
# Some transports return a JSON pair encoded as a string. An actual quote
# from the request always keeps its original meaning.
def decode_test_id($request):
  if type!="string" then . else . as $text |
    if ($request|contains($text)) then . else
      (try fromjson catch null) as $pair |
      if ($pair|word_range) then $pair else $text end
    end
  end;
def indexed_tests($request):
  if $request=="" or (.outputs|type)!="array" then . else
    .outputs |= map(reduce ("row_report","goal") as $form (.;
      if (.[$form].predicates|type)=="array" then
        .[$form].predicates |= map(if type=="object" and has("test") then
          .test |= decode_test_id($request) else . end)
      else . end))
  end;
def row_citation: row_text or word_range;
def row_fields: type=="array" and length>0 and all(.[];row_text);
def row_field_clause: row_clause_keys(["fields","quote"]) and (.fields|row_fields) and (.quote|row_citation);
def row_test: row_clause_keys(["field","comparison","literal","quote"]) and has("field")
  and (.comparison|IN("eq","ne","lt","le","gt","ge")) and has("literal") and (.quote|row_citation);
def population_predicate:
  row_clause_keys(["field","comparison","literal","population","if_best_fails","quote","literal_quote"]) and
  (.field|row_text) and (.comparison|IN("eq","ne","lt","le","gt","ge")) and
  (.literal|type=="string" or type=="number") and (.quote|row_citation) and
  ((has("literal_quote")|not) or (.literal_quote|row_citation)) and
  ((.population=="candidates" and .if_best_fails=="use_alternative") or
   (.population=="winner" and .if_best_fails=="omit_group"));
def row_predicate: if has("population") then population_predicate else row_clause_keys(["field","comparison","literal","quote","subject","test","if_best_fails"])
  and (.field|row_text) and (.comparison|IN("eq","ne","lt","le","gt","ge")) and has("literal")
  and (.subject|row_citation) and (.test|row_citation)
  and (if has("quote") then .quote|row_citation else (.subject|word_range) and (.test|word_range) end) and (.if_best_fails|IN("use_alternative","omit_group")) end;
def row_sort: row_clause_keys(["field","type","direction","quote"]) and has("field")
  and (.direction|IN("asc","desc")) and ((has("type")|not) or (.type|IN("int","text"))) and (.quote|row_citation);
# Strings keep the original representative-row shorthand. A group reduction
# names its input explicitly and survives normalization as a typed expression.
def report_value($report):
  . as $value | $report.fields as $columns |
  if row_text then
    if ($report.group_by.fields|index($value))!=null then {field:$value}
    elif ($report|has("winner")) and ($columns|index($value))!=null then {chosen:$value}
    else error("Output field needs a group key, a winner, or an aggregate") end
  elif type=="object" and length==1 then
    to_entries[0] as $e |
    if ($e.key=="count" and $e.value=="*") or
       (($e.key|IN("min","max","sum","count_distinct")) and ($e.value|row_text) and ($columns|index($e.value))!=null)
    then $value else error("Invalid report aggregate or source field") end
  else error("Invalid report value") end;
def row_spans($section; $quotes):
  $quotes|to_entries[]|{path:("/"+$section+"/"+(.key|tostring)),quote:.value};
def row_report_goal:
  select(row_clause_keys(["fields","group_by","winner","ranking_field","tie_breaker","select","where","having","order_by","header","predicates"])
    and (.fields|row_fields) and (.group_by|row_field_clause)
    and ((.group_by.fields - .fields)|length==0)
    and (.select|row_clause_keys(["fields","quote"]) and (.fields|type=="array" and length>0) and (.quote|row_citation))
    and (if has("winner") then .winner|type=="object" and length==1 else true end)
    and (if has("ranking_field") then (.winner|has("lowest_integer") or has("highest_integer")) and (.ranking_field as $f|.fields|index($f)!=null) else true end)
    and (if has("tie_breaker") then
          (.winner|type=="object" and (has("lowest_integer") or has("highest_integer"))) and
          (.tie_breaker|type=="object" and length==1 and
            (to_entries[0]|(.key|IN("first_in_file","last_in_file")) and (.value|row_citation)))
         else true end)
    and (if has("where") then .where|type=="array" and all(.[]; row_test and (.field|row_text)) else true end)
    and (if has("having") then .having|type=="array" and all(.[];row_test) else true end)
    and (if has("predicates") then (has("where") or has("having")|not) and
         (.predicates|type=="array" and all(.[];row_predicate)) else true end)
    and (.order_by|type=="array" and all(.[];row_sort))
    and (if has("header") then .header|row_clause_keys(["value","quote"]) and (.value|IN("absent","present")) and (.quote|row_citation) else true end)) |
  . as $r |
  {version:1,kind:"grouped_report",fields:[.fields[]|{id:.,name:.}],group_by:.group_by.fields,
   select:[.select.fields[]|report_value($r)],
   where:[.where[]?|del(.quote)],
   having:[.having[]?|{value:(.field|report_value($r)),comparison,literal}],
   order_by:[.order_by[]?|(. + {value:(.field|report_value($r))} |del(.quote,.field))],
   evidence:[row_spans("group_by";[.group_by.fields[]|$r.group_by.quote]),
             row_spans("select";[.select.fields[]|$r.select.quote]),
             row_spans("where";[.where[]?.quote]),row_spans("having";[.having[]?.quote]),
             row_spans("predicates";[.predicates[]? | .quote //
               [([.subject[0],.test[0]]|min),([.subject[1],.test[1]]|max)]]),
             (.predicates // [] | to_entries[] | select(.value|has("literal_quote")) | {path:("/predicates/"+(.key|tostring)+"/literal"),quote:.value.literal_quote}),
             row_spans("order_by";[.order_by[]?.quote]),
             (if has("tie_breaker") then {path:"/tie_breaker",quote:(.tie_breaker|to_entries[0].value)} else empty end),
             (if has("header") then {path:"/header",quote:.header.quote} else empty end)]}
  + (if $r|has("winner") then {winner:$r.winner} else {} end)
  + (if $r|has("ranking_field") then {ranking_field:$r.ranking_field} else {} end)
  + (if $r|has("tie_breaker") then {tie_breaker:($r.tie_breaker|keys[0])} else {} end)
  + (if $r|has("predicates") then {predicates:[$r.predicates[] | del(.quote,.literal_quote)]} else {} end)
  + (if $r|has("header") then {header:$r.header.value} else {} end);

def valid_cli_roles:
  type=="object" and (.input_type|type=="string") and (.roles|type=="array" and length>0) and
  (.roles|map(.id)|unique|length)==(.roles|length) and all(.roles[];
  (.id|type=="string" and test("^[a-zA-Z0-9_-]+$")) and (.text|type=="string" and length>0) and
  (.output_type|type=="string") and (.multiple|type=="boolean") and
  (.content|IN("whole","text","embedded_images","pages","metadata","audio","video","other")));

# The report grammar guarantees a CLI with one regular file per destination.
# Materialize that envelope here so the model supplies only requested decisions.
def report_envelope:
  # A single destination uniquely owns a misplaced list. Preserve every
  # obligation, and reject conflicting declarations or multiple destinations.
  if has("uncovered") and (.outputs|type=="array" and length==1) and
     (.outputs[0]|type=="object") and
     ((.outputs[0]|has("uncovered")|not) or .uncovered==.outputs[0].uncovered)
    then .outputs[0].uncovered=.uncovered | del(.uncovered) else . end |
  if (.outputs|type)=="array" then
    .outputs |= map(if type=="object" and has("row_report") then
      if has("goal") then error("Use one report form per output") else
        (.row_report|row_report_goal // error("Invalid row report")) as $goal |
        del(.row_report) | .goal=$goal
      end else . end)
  else . end |
  select((keys - ["input_type","outputs"])==[] and (.input_type|type=="string") and
    (.outputs|type=="array" and length>0) and all(.outputs[];
      type=="object" and (keys - ["text","output_type","goal","uncovered"])==[] and
      (.text|type=="string" and length>0) and (.output_type|IN("text/plain","application/json")) and
      (.goal|type=="object") and (.uncovered|type=="array" and all(.[];type=="string" and length>0)))) |
  {artifact:{kind:"cli"},input_type,roles:[.outputs|to_entries[] |
     {id:("r"+((.key+1)|tostring)),text:.value.text,output_type:.value.output_type,
      multiple:false,content:"whole",requirement:{goal:.value.goal,uncovered:.value.uncovered,runtime:[]}}],
   responsibilities:[.outputs|to_entries[] | {id:("a"+((.key+1)|tostring)),text:.value.text}]};

# Previously supplied programs can still be replayed. Fresh translations describe
# grouped results without prescribing their physical grouping implementation.
# In the scoped pilot a legacy representative predicate cannot skip the evidence check.
# Aggregate-only goals and previously recorded handoffs keep their usual contract.
def has_unscoped_row_test:
  ([(.where,.having,.conditions) | arrays | .[]] | length > 0) and
  (has("winner") or any([.select,.having,.conditions,.order_by] | .. | objects;
      has("first") or has("last") or has("at_min") or has("at_max") or has("chosen")));
def valid_report_handoff($vocab):
  . as $spec | $vocab.group_report as $contract |
  if any(.roles[]?; . as $r | ($spec.requirements[$r.id] // $r.requirement // {}) | has("goal")) then
    $contract.first == true and $contract.grounded == true and
    .artifact.kind=="cli" and valid_cli_roles and
    ($contract.inputs | index($spec.input_type)) != null and
    all(.roles[]; . as $r | ($spec.requirements[$r.id] // $r.requirement // {}) |
      (.goal.version == 1 and .goal.kind == "grouped_report") and
      ($contract.predicate_scope != true or (.goal|has_unscoped_row_test|not)) and
      ((keys - ["goal","runtime","uncovered"])|length==0) and
      (.uncovered|type=="array") and (.runtime==null or (.runtime|type=="array")))
  elif $contract.first == true and $contract.grounded == true then false
  elif $contract == null then true
  elif ($contract.inputs|index($spec.input_type)) == null then ($contract.first!=true)
  else all(.roles[]; . as $role |
    ($spec.requirements[$role.id] // $role.requirement // {}) as $req |
    (($contract.first!=true) or (($req.report|type)=="object" and
      (($req.runtime == null) or ($req.runtime|type)=="array") and ($req.uncovered|type)=="array" and
      ($req|has("operations") or has("outcome")|not))) and
    all(($req.operations[]?.outcome, $req.outcome) | strings;
        . as $name | ($contract.planner_operations|index($name))==null))
  end;
