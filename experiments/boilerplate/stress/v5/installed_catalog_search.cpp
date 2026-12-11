#include "installed_catalog_search.h"
#include "catalog_output_obligations.h"
#include "catalog_collection_intent.h"
#include "catalog_predicate_intent.h"
#include "qualified_catalog_lexical.h"
#include "qualified_binding_view.h"
#include "standard_program_build.h"
#include "unllm/catalog_search_choice.h"
#include <QTemporaryDir>
#include <algorithm>
#include <chrono>
#include <iostream>

namespace v5 {
namespace {
using namespace qualified_catalog;
using WordSet = std::set<std::string>;

Columns words(std::string_view phrase) {
  Columns result;
  std::string word;
  for (const unsigned char ch : phrase) {
    if (std::isalnum(ch)) {
      word.push_back(static_cast<char>(std::tolower(ch)));
    } else if (!word.empty()) {
      result.push_back(std::move(word));
      word.clear();
    }
  }
  if (!word.empty()) result.push_back(std::move(word));
  return result;
}

// Human labels for wire types, shared across operators and dialects. These
// name representations; they do not expand any requested operation.
const std::map<std::string,std::string> &type_labels() {
  static const std::map<std::string,std::string> labels{
      {"lseg","line segment"}, {"line","line"}, {"point","point"}, {"circle","circle"}, {"box","box"},
      {"path","path"}, {"polygon","polygon"}, {"date","date"}, {"time","time"},
      {"timestamp","timestamp"}, {"timestamptz","timestamp with time zone"},
      {"timestamp with time zone","timestamp with time zone"},
      {"timestamp without time zone","timestamp"}, {"interval","interval"},
      {"int2","integer"}, {"int4","integer"}, {"int8","integer"}, {"bigint","integer"},
      {"integer","integer"}, {"smallint","integer"}, {"hugeint","integer"},
      {"float4","number"}, {"float8","number"}, {"double","number"}, {"real","number"}, {"number","number"},
      {"numeric","decimal"}, {"decimal","decimal"}, {"text","string"}, {"varchar","string"},
      {"string","string"}, {"bool","boolean"}, {"boolean","boolean"}, {"truth","boolean"},
      {"bytea","bytes"}, {"blob","bytes"}};
  return labels;
}

std::string human_type(const Json &type) {
  auto name = type.text();
  std::ranges::transform(name,name.begin(),[](unsigned char ch){return std::tolower(ch);});
  const auto found = type_labels().find(name);
  return found == type_labels().end() ? name : found->second;
}

bool is_number(const std::string &type) {
  return type=="integer" || type=="number" || type=="decimal";
}

struct Shape {
  std::vector<WordSet> operands, results;
  bool series{};
};

std::optional<std::string> collection_element(const std::string &type) {
  if (type=="list" || type=="vector" || type=="array" || type=="sequence") return std::string{};
  const auto bracket=type.find('[');
  if (bracket!=type.npos && type.ends_with(']')) return human_type(s(type.substr(0,bracket)));
  return std::nullopt;
}

Shape shape_of(const Json &signature) {
  Shape shape;
  shape.series = signature["kind"].text()=="aggregate";
  for (const auto &arg : signature["arguments"].items()) {
    WordSet slot;
    if (arg.is_object()) slot.insert(human_type(arg["type"]));
    else for (const auto &type : arg.items()) slot.insert(human_type(type));
    if (!slot.empty()) shape.operands.push_back(std::move(slot));
  }
  const auto result = signature["result"];
  if (result.is_object()) shape.results.push_back({human_type(result["type"])});
  else for (const auto &slot : signature["values"].items()) {
    WordSet types;
    for (const auto &type : slot.items()) types.insert(human_type(type));
    if (!types.empty()) shape.results.push_back(std::move(types));
  }
  return shape;
}

struct Intent {
  WordSet types;
  catalog_predicate::Intent predicate;
  std::vector<std::string> ordered_operands;
  int arity{};
  bool series{}, numeric_result{}, count_requested{}, empty_series{}, unresolved_relation{};
  Json uncertainties = Json::array();
};

bool ordered_types_match(const Shape &shape,const std::vector<std::string> &types) {
  if (shape.operands.size()!=types.size()) return false;
  for (std::size_t i=0;i<types.size();++i) {
    const auto &want=types[i];
    if (shape.operands[i].empty() || !std::ranges::all_of(shape.operands[i],[&](const auto &given) {
          if (!want.starts_with("list of ")) return want==given;
          const auto item=collection_element(given);
          return given.ends_with("[]") && item && *item==want.substr(8);
        }))
      return false;
  }
  return true;
}

Intent interpret(const Columns &tokens) {
  Intent result;
  const WordSet present(tokens.begin(), tokens.end());
  const auto sequence = [&](std::initializer_list<std::string_view> wanted) {
    return std::search(tokens.begin(),tokens.end(),wanted.begin(),wanted.end()) != tokens.end();
  };
  result.series = present.contains("series");
  result.count_requested = present.contains("count") || sequence({"how","many"});
  result.numeric_result = present.contains("distance") || result.count_requested || sequence({"day","number"});
  result.empty_series = result.series && present.contains("empty");
  for (std::size_t i=0; i<tokens.size(); ++i) {
    const auto &word = tokens[i];
    if (word=="line" && i+1<tokens.size() && (tokens[i+1]=="segment" || tokens[i+1]=="segments")) {
      result.types.insert("line segment");
      ++i;
    } else if (word=="timestamp" || word=="timestamps") {
      if (i+3<tokens.size() && tokens[i+1]=="with" && tokens[i+2]=="time" && tokens[i+3]=="zone") {
        result.types.insert("timestamp with time zone");
        i+=3;
      } else if (i+3<tokens.size() && tokens[i+1]=="without" && tokens[i+2]=="time" && tokens[i+3]=="zone") {
        result.types.insert("timestamp");
        i+=3;
      } else result.types.insert("timestamp");
    } else if (word=="whole" && i+1<tokens.size() && (tokens[i+1]=="number" || tokens[i+1]=="numbers")) {
      result.types.insert("integer");
      ++i;
    } else if (word=="integer" || word=="integers" || word=="date" || word=="dates" ||
               word=="point" || word=="points" || word=="string" || word=="strings" ||
               word=="circle" || word=="circles" || word=="polygon" || word=="polygons" ||
               word=="line" || word=="lines") {
      const auto plural = word.ends_with('s');
      result.types.insert(plural ? word.substr(0,word.size()-1) : word);
      if (!plural && i>0 && tokens[i-1]=="given") result.arity=1;
    }
  }
  if (result.types.size()==1 && present.contains("two")) result.arity=2;
  if (result.series && present.contains("one")) result.arity=1;
  if (result.types.size()>1) result.uncertainties.push(s("Confirm which types are operands and which type is the result."));
  if (sequence({"without","using"}) || present.contains("excluding") || present.contains("not") ||
      sequence({"no","common"})) {
    result.unresolved_relation=true;
    result.uncertainties.push(s("Confirm the exclusion or negative condition in the requested operation."));
  }
  if (result.empty_series) result.uncertainties.push(s("The requested empty-series case needs separate evidence."));
  return result;
}

bool content_term(const std::string &word) {
  static const WordSet context{"absolute","bounded","calendar","compute","data","date","dates","file","give","given",
      "input","integer","integers","line","nonempty","number","numbers","numeric","output","positive","result","segment",
      "segments","series","signed","string","strings","timestamp","timestamps","values","value","whole"};
  return !context.contains(word);
}

struct Candidate {
  Json hit, entry, descriptor, conflicts = Json::array(), matching_terms = Json::array();
  unsigned direct_rank{};
  int score{}, content_matches{}, typed_matches{};
  bool predicate_match{}, typed_recall{};
};

void check_intent(Candidate &candidate, const Intent &intent) {
  const auto shape = shape_of(candidate.descriptor["signature"]);
  if (shape.operands.empty() || shape.results.empty()) {
    candidate.conflicts.push(s("No reviewed typed signature is projected for this binding."));
    return;
  }
  if (intent.series && !shape.series)
    candidate.conflicts.push(s("The signature does not describe an aggregate over a series."));
  if (intent.empty_series && shape.series)
    candidate.conflicts.push(s("The checked aggregate wire requires nonempty series."));
  if (intent.arity > 0 && static_cast<int>(shape.operands.size()) != intent.arity)
    candidate.conflicts.push(s("The number of declared operands differs from the request."));
  if (!intent.ordered_operands.empty()) {
    if (ordered_types_match(shape,intent.ordered_operands))
      candidate.typed_matches+=intent.ordered_operands.size();
    else
      candidate.conflicts.push(s("The ordered list and scalar operand types differ from the request."));
  }
  for (const auto &type : intent.types) {
    const auto matching = std::ranges::count_if(shape.operands,[&](const auto &slot){return slot.contains(type);});
    if (matching==0 || (intent.types.size()==1 && intent.arity>0 && matching!=intent.arity))
      candidate.conflicts.push(s("The requested operand type does not match the signature: " + type));
    else ++candidate.typed_matches;
  }
  if (intent.numeric_result) {
    if (shape.results.size()==1 && std::ranges::all_of(shape.results.front(),is_number))
      ++candidate.typed_matches;
    else candidate.conflicts.push(s("The declared result does not satisfy a scalar numeric result."));
  }
  if (intent.count_requested) {
    const auto claim = words(candidate.hit["claim"].text());
    const WordSet claim_words(claim.begin(),claim.end());
    if (!claim_words.contains("count") && !claim_words.contains("number") &&
        !claim_words.contains("cardinality") && !claim_words.contains("length"))
      candidate.conflicts.push(s("The indexed claim does not describe a count."));
  }
  if (intent.series && shape.series) ++candidate.typed_matches;
}

Json review_candidate(const Package &pkg, sqlite3 *db, const Candidate &candidate,
                      const binding_admission::QualifiedBindingView &qualified, const Json &raw, bool collection) {
  const auto binding = candidate.entry["binding"], key = binding["key"];
  const auto name = required_text(key,"binding_id");
  const auto exact = qualified.select(db,raw,name,required_text(key,"from"),required_text(key,"to"),{"postconditions"});
  check(!exact.null() && canonical(exact["record"])==canonical(binding),"Search candidate has no observed qualified postcondition");
  const auto contract_path = required_text(candidate.entry,"contract");
  check(pkg.pin(contract_path)==binding["contract_sha256"].text(),"Search claim crosses its contract");
  const auto contract = pkg.json(contract_path);
  const auto scope_path = (fs::path(required_text(candidate.entry,"manifest")).parent_path()/"scope.json").generic_string();
  const auto scope_profile = pkg.manifest["files"].contains(scope_path) ? pkg.json(scope_path)["candidate"] : Json{};
  if (!candidate.descriptor.null() && !scope_profile.null()) {
    for (const auto *field : {"operation","standard_sha256","standard_anchor","signature","runtime","effects"})
      check(canonical(scope_profile["standard_program"][field])==canonical(candidate.descriptor[field]),
            "Candidate descriptor crosses the reviewed scope");
  }
  const auto port_rows = select(db,"SELECT direction,role_status,unit_status,cardinality_status,contract_hash "
                                    "FROM semantic_port WHERE provider=? AND binding=?",
                                  {required_text(key,"component_id"),name});
  auto physical_ports = Json::array();
  for (const auto &port : port_rows) {
    check(port[4]==binding["contract_sha256"].text(),"Candidate semantic-port record crosses its contract");
    physical_ports.push(object({{"direction",s(port[0])},{"role_status",s(port[1])},
        {"unit_status",s(port[2])},{"cardinality_status",s(port[3])}}));
  }
  auto result = object({{"binding",binding},{"operation",candidate.descriptor["operation"]},
      {"typed_signature",candidate.descriptor["signature"]},{"standard_anchor",candidate.descriptor["standard_anchor"]},
      {"standard_sha256",candidate.descriptor["standard_sha256"]},
      {"reviewed_scope",scope_profile["profile"]["scope"]},{"scope_sha256",pkg.manifest["files"][scope_path]},
      {"postcondition",contract["claims"]["postconditions"]},{"signed_source",contract["source"]},
      {"physical_ports",physical_ports},{"matching_terms",candidate.matching_terms},
      {"typed_matches",Json::number(candidate.typed_matches)},{"score",Json::number(candidate.score)}});
  if (collection) result.set("checked_claims",contract["claims"]);
  return result;
}

Json assess_outputs(const std::vector<catalog_output::Requirement> &requirements, const std::string &query,
                    const Json &candidate, const catalog_predicate::Intent &requested) {
  using catalog_output::Kind;
  const auto shape=shape_of(candidate["typed_signature"]);
  const auto postcondition=candidate["postcondition"];
  const auto claim=words(postcondition["detail"].text());
  const bool affirmative_claim=postcondition["status"].text()=="observed" &&
      std::ranges::none_of(claim,[](const auto &term){return term=="not" || term=="except";});
  auto assessments=Json::array();
  for (const auto &requirement : requirements) {
    auto status="unresolved";
    auto reason="The ordinary plan has no reviewed step covering this requirement.";
    if (requirement.kind==Kind::result_type || requirement.kind==Kind::collection) {
      const auto has_type=[&](const std::string &type) {
        if (requirement.kind==Kind::result_type)
          return requirement.detail=="number" ? is_number(type) : type==requirement.detail;
        const auto element=collection_element(type);
        return element && (requirement.detail=="collection" || *element==requirement.detail ||
                           (requirement.detail=="number" && is_number(*element)));
      };
      const bool matched=shape.results.size()==1 && !shape.results.front().empty() &&
                         std::ranges::all_of(shape.results.front(),has_type);
      status=matched ? "satisfied" : "unsatisfied";
      reason=matched ? "The reviewed result signature establishes the requested shape." :
                       "The reviewed result signature does not establish this output shape.";
    } else if (requirement.kind==Kind::outputs && shape.results.size()<2) {
      status="unsatisfied";
      reason="One declared output cannot supply the separately requested results.";
    } else if (requirement.kind==Kind::predicate && postcondition["status"].text()=="observed") {
      using catalog_predicate::Relation;
      const auto observed=catalog_predicate::read(postcondition["detail"].text(),true);
      if (requested.relation==Relation::all_included && !requested.ordered) {
        reason="Confirm which list must contain the other list's elements.";
      } else if ((requested.relation==Relation::prefix || requested.relation==Relation::suffix ||
                  requested.relation==Relation::substring) && !requested.ordered) {
        reason="Confirm the order of the two string operands.";
      } else if (requested.relation==Relation::ambiguous || observed.relation==Relation::none) {
        reason="The observed postcondition does not establish this relation.";
      } else {
        const bool matched=observed.relation==requested.relation &&
            (observed.relation!=Relation::all_included || observed.ordered);
        status=matched ? "satisfied" : "unsatisfied";
        reason=matched ? "The observed postcondition establishes the requested relation." :
                         "The observed postcondition establishes a different relation.";
      }
    } else if (requirement.kind==Kind::boundary_side && affirmative_claim) {
      const auto sides=catalog_output::boundary_sides(catalog_output::tokens(postcondition["detail"].text()));
      if (!sides.empty()) {
        const bool matched=sides.size()==1 && sides.contains(requirement.detail);
        status=matched ? "satisfied" : "unsatisfied";
        reason=matched ? "The observed postcondition establishes the requested side." :
                         "The observed postcondition acts on a different side or on both sides.";
      }
    } else if (requirement.kind==Kind::variant) {
      const bool matched=affirmative_claim && std::ranges::find(claim,requirement.detail)!=claim.end();
      status=matched ? "satisfied" : "unresolved";
      reason=matched ? "The observed postcondition names the requested variant." :
                       "The observed postcondition does not establish the requested variant.";
    }
    auto row=catalog_output::to_json(requirement,query);
    row.set("status",s(status));
    row.set("reason",s(reason));
    assessments.push(row);
  }
  return assessments;
}

Json assess_collection(const std::vector<catalog_output::Requirement> &requirements, const std::string &query,
                       const catalog_collection::Intent &intent, const Json &plan, bool confirmed) {
  using catalog_output::Kind;
  auto assessments=Json::array();
  for (const auto &requirement : requirements) {
    bool satisfied=false;
    if (!plan.null() && !intent.conflict) {
      switch (requirement.kind) {
      case Kind::predicate:
        satisfied=true;
        break;
      case Kind::ordering:
        satisfied=(intent.ordered || confirmed) && (requirement.detail=="order" || requirement.detail=="ordered");
        break;
      case Kind::multiplicity:
        satisfied=(intent.preserve || confirmed) &&
                  (requirement.detail=="preserve" || requirement.detail=="duplicates" ||
                   requirement.detail=="duplicate" || requirement.detail=="multiplicity");
        break;
      case Kind::collection:
        satisfied=!intent.count && (requirement.detail=="collection" || requirement.detail==intent.element);
        break;
      case Kind::result_type:
        satisfied=intent.count && (requirement.detail=="integer" || requirement.detail=="number");
        break;
      default:
        break;
      }
    }
    auto row=catalog_output::to_json(requirement,query);
    row.set("status",s(satisfied ? "satisfied" : "unresolved"));
    row.set("reason",s(satisfied ? "The checked per-element predicate and ordered projection cover this requirement." :
                                   "The ordinary projection cannot establish this requested relation, policy or result shape."));
    assessments.push(row);
  }
  return assessments;
}

Json typed_candidates(const Package &pkg, const std::string &manifest_pin,
                      const Json &observations, const std::string &query, std::string_view selection) {
  using catalog_predicate::Relation;
  using catalog_output::Kind;
  const auto tokens = words(query);
  auto intent = interpret(tokens);
  intent.predicate=catalog_predicate::read(query);
  const auto collection=catalog_collection::read(query);
  auto relation=intent.predicate.relation;
  if (collection.relation=="any_common") relation=Relation::any_common;
  if (collection.relation=="suffix") relation=Relation::suffix;
  if (collection.relation=="prefix") relation=Relation::prefix;
  const bool predicate=relation!=Relation::none && relation!=Relation::common_values;
  auto outputs=catalog_output::read(query,predicate && relation!=Relation::ambiguous);
  const bool needs_confirmation=collection.applies && !collection.conflict && !collection.relation.empty() &&
      (collection.count ? (!collection.first || !collection.preserve) :
                          (!collection.first || !collection.ordered || !collection.preserve));
  const bool can_confirm=collection.applies && !collection.count && !collection.conflict &&
      !collection.relation.empty() && (collection.ordered || collection.first);
  check(selection.empty() || (selection=="keep-first-occurrences" && can_confirm && needs_confirmation),
        "The answer does not apply to an unresolved first-list selection policy");
  const bool confirmed=!selection.empty();
  if (collection.applies) {
    outputs.push_back({Kind::predicate,collection.relation.empty() ? "unresolved element relation" : collection.relation,
                       collection.predicate_span.begin,collection.predicate_span.end});
    outputs.push_back({collection.count ? Kind::result_type : Kind::collection,
                       collection.count ? "integer" : collection.element.empty() ? "collection" : collection.element,
                       collection.result_span.begin,collection.result_span.end});
    outputs.push_back({Kind::multiplicity,"preserve",collection.duplicate_span.begin,collection.duplicate_span.end});
    if (!collection.count) outputs.push_back({Kind::ordering,"order",collection.ordinal_span.begin,collection.ordinal_span.end});
    if (relation!=Relation::none && !collection.relation.empty()) {
      intent.types.clear();
      intent.uncertainties=Json::array();
      intent.arity=2;
      intent.numeric_result=false;
      intent.count_requested=false;
      intent.ordered_operands=relation==Relation::any_common ?
          std::vector<std::string>{"list of integer","list of integer"} : std::vector<std::string>{"string","string"};
    }
    if (needs_confirmation && !confirmed)
      intent.uncertainties.push(s("Should the result keep each matching occurrence from the first list, in its original order?"));
    if (collection.relation.empty())
      intent.uncertainties.push(s("Which relation should select the elements from these list operands?"));
  } else if (relation!=Relation::none) {
      outputs.push_back({Kind::predicate,std::string(catalog_predicate::name(relation)),
                       intent.predicate.begin,intent.predicate.end});
    const auto result_kind=predicate ? Kind::result_type : Kind::collection;
    if (std::ranges::none_of(outputs,[&](const auto &requirement){return requirement.kind==result_kind;}))
      outputs.push_back({result_kind,predicate?"boolean":"collection",
                         intent.predicate.begin,intent.predicate.end});
    intent.types.clear();
    if (!intent.predicate.element.empty()) {
      const auto collection="list of "+intent.predicate.element;
      if (relation!=Relation::member) intent.ordered_operands={collection,collection};
      else if (!intent.predicate.scalar.empty()) intent.ordered_operands={collection,intent.predicate.scalar};
    } else if (relation==Relation::prefix || relation==Relation::suffix || relation==Relation::substring) {
      intent.ordered_operands={"string","string"};
    }
    intent.arity=2;
    if (intent.ordered_operands.empty())
      intent.uncertainties.push(s("Confirm the element types and whether each operand is a list or one value."));
  }
  auto authored=Json::array();
  for (const auto &requirement : outputs) authored.push(catalog_output::to_json(requirement,query));
  const auto rows = pkg.json("qualified-bindings.json")["records"];
  check(rows.is_array() && rows.size()<=2500,"Qualified catalog search inventory exceeds its budget");
  std::map<std::string,Json> lexical_identities;
  for (const auto &row : rows.items()) {
    const auto id = prefix(row["binding"]);
    check(lexical_identities.emplace(id,row).second,"Duplicate qualified lexical identity");
  }
  std::map<std::string,Json> descriptors;
  const auto projection = pkg.manifest["interfaces"]["standard_programs"];
  if (!projection.null()) {
    check(projection["version"].text()=="unllm.standard-program-bindings/1" &&
          projection["records"].text()=="standard-programs.json","Unsupported standard program projection");
    const auto document = pkg.json("standard-programs.json");
    check(document["schema"].text()==projection["version"].text() && document["bindings"].is_array() &&
          document["bindings"].size()<=2500,"Invalid standard program projection");
    for (const auto &row : document["bindings"].items())
      check(descriptors.emplace(required_text(row,"logical_id"),row).second,"Duplicate typed signature");
  }
  std::map<std::string,unsigned> direct_ranks;
  for (const auto &hit : observations["direct"].items())
    direct_ranks.emplace(required_text(hit,"url"),hit["rank"].integer());
  std::map<std::string,Candidate> found;
  const auto add = [&](const Json &hit) {
    const auto url = required_text(hit,"url");
    const auto slash = url.rfind('/');
    if (slash==url.npos) return;
    const auto entry = lexical_identities.find(url.substr(0,slash+1));
    if (entry==lexical_identities.end()) return;
    const auto binding = entry->second["binding"];
    if (binding["key"]["binding_id"].text()!=hit["title"].text()) return;
    const auto slot = descriptors.find(binding["logical_id"].text());
    const auto descriptor = slot==descriptors.end() ? Json{} : slot->second;
    if (!descriptor.null() && (descriptor["binding_sha256"].text()!=binding["binding_sha256"].text() ||
                              descriptor["contract_sha256"].text()!=binding["contract_sha256"].text())) return;
    Candidate candidate{hit,entry->second,descriptor};
    if (auto direct=direct_ranks.find(url); direct!=direct_ranks.end()) candidate.direct_rank=direct->second;
    for (const auto &term : hit["terms"].items()) {
      candidate.matching_terms.push(term);
      candidate.content_matches += content_term(term.text());
    }
    check_intent(candidate,intent);
    candidate.score=8*candidate.content_matches+4*candidate.typed_matches+
        static_cast<int>(candidate.matching_terms.size())+(candidate.direct_rank ? 8 : 0);
    found.insert_or_assign(url,std::move(candidate));
  };
  for (const auto &direct : observations["direct"].items()) add(direct);
  for (const auto &expanded : observations["bounded_union"].items()) add(expanded);
  // A literal query can miss a corresponding observed claim. Search the
  // signature-compatible slice without presenting it as a lexical match.
  constexpr std::size_t predicate_review_limit=64;
  std::size_t predicate_reviews=0;
  bool predicate_truncated=false;
  if (relation!=Relation::none && !intent.ordered_operands.empty()) {
    for (const auto &[url, entry] : lexical_identities) {
      const auto binding=entry["binding"];
      const auto position=descriptors.find(binding["logical_id"].text());
      if (position==descriptors.end()) continue;
      const auto &descriptor=position->second;
      const auto shape=shape_of(descriptor["signature"]);
      if (shape.series || !ordered_types_match(shape,intent.ordered_operands) ||
          descriptor["binding_sha256"].text()!=binding["binding_sha256"].text() ||
          descriptor["contract_sha256"].text()!=binding["contract_sha256"].text()) continue;
      if (predicate_reviews==predicate_review_limit) {
        predicate_truncated=true;
        break;
      }
      ++predicate_reviews;
      const auto path=required_text(entry,"contract");
      check(pkg.pin(path)==binding["contract_sha256"].text(),"Catalog predicate crosses its contract");
      const auto postcondition=pkg.json(path)["claims"]["postconditions"];
      if (postcondition["status"].text()!="observed") continue;
      const auto observed=catalog_predicate::read(postcondition["detail"].text(),true);
      if (observed.relation==Relation::none || observed.relation==Relation::ambiguous) continue;
      const bool compatible=observed.relation==relation && (relation!=Relation::all_included || observed.ordered);
      const auto existing=std::ranges::find_if(found,[&](const auto &item) {
        return item.second.entry["binding"]["logical_id"].text()==binding["logical_id"].text();
      });
      if (existing!=found.end()) {
        existing->second.predicate_match=compatible;
        existing->second.score+=compatible ? 32 : 0;
      } else {
        Candidate candidate{object({{"claim",postcondition["detail"]}}),entry,descriptor};
        candidate.typed_recall=true;
        candidate.predicate_match=compatible;
        check_intent(candidate,intent);
        candidate.score=candidate.typed_matches*4+(compatible ? 32 : 0);
        found.emplace(url+"#contract",std::move(candidate));
      }
    }
  }
  std::vector<const Candidate *> ranked;
  auto screened = Json::array();
  for (const auto &[url,candidate] : found) {
    if (candidate.conflicts.size() || (!candidate.typed_recall && !candidate.content_matches &&
                                      !candidate.direct_rank && !candidate.predicate_match)) {
      if (screened.size()<64) screened.push(object({{"binding",candidate.entry["binding"]},{"matching_terms",candidate.matching_terms},
          {"typed_signature",candidate.descriptor["signature"]},{"conflicts",candidate.conflicts},
          {"has_operation_word",b(candidate.content_matches!=0 || candidate.direct_rank!=0)}}));
    } else ranked.push_back(&candidate);
  }
  std::stable_sort(ranked.begin(),ranked.end(),[](auto *a,auto *b){return a->score>b->score;});
  PinnedDatabase db(pkg.root/"contracts.sqlite",pkg.pin("contracts.sqlite"));
  const binding_admission::QualifiedBindingView qualified(pkg);
  const auto raw = pkg.json("bundle/providers/contracts.json")["providers"];
  auto candidates = Json::array(), refused = Json::array(), operand_types = Json::array();
  bool has_choice = false, has_open_output = false;
  for (const auto &type : intent.types) operand_types.push(s(type));
  for (const auto &type : intent.ordered_operands) operand_types.push(s(type));
  for (std::size_t i=0; i<ranked.size() && i<8 && candidates.size()<5; ++i) {
    const auto &candidate = *ranked[i];
    try {
      const bool specific = candidate.direct_rank || candidate.content_matches >= 2 || candidate.typed_matches >= 2 ||
                            candidate.predicate_match;
      auto row = review_candidate(pkg,db.get(),candidate,qualified,raw,collection.applies);
      Json stream;
      if (collection.applies && !collection.relation.empty() && !collection.conflict &&
          (!needs_confirmation || confirmed))
        stream=standard_filter_projection(candidate.descriptor,row["checked_claims"],collection.relation,collection.count);
      const auto assessments=collection.applies ? assess_collection(outputs,query,collection,stream,confirmed) :
                                                  assess_outputs(outputs,query,row,intent.predicate);
      if (!stream.null()) row.set("stream_plan",stream);
      const bool complete=std::ranges::all_of(assessments.items(),[](const auto &check) {
        return check["status"].text()=="satisfied";
      });
      row.set("build_obligations",assessments);
      if (relation!=Relation::none) row.set("contract_recall",b(candidate.typed_recall));
      has_open_output |= !complete;
      if (complete && specific && !intent.unresolved_relation && intent.types.size()<=1 &&
          (relation==Relation::none || (!intent.ordered_operands.empty() && !predicate_truncated)) &&
          !intent.empty_series && row["typed_signature"].is_object() && row["scope_sha256"].is_string()) {
        const auto binding=row["binding"];
        row.set("build_specification",object({
            {"version",s(unllm::catalog_search_choice_version)},{"catalog_sha256",s(manifest_pin)},
            {"request",s(query)},{"request_sha256",s(sha256(query))},{"logical_id",binding["logical_id"]},
            {"binding_sha256",binding["binding_sha256"]},{"contract_sha256",binding["contract_sha256"]},
            {"obligations_sha256",s(sha256(canonical(assessments)))}}));
        if (confirmed) {
          auto spec=row["build_specification"];
          spec.set("selection_answer",s(std::string(selection)));
          row.set("build_specification",spec);
        }
        has_choice=true;
      }
      if (!specific) row.set("review_note",s("Confirm the specific operation or its variant in the published claim."));
      row.set("rank",n(candidates.size()+1));
      candidates.push(row);
    } catch (const std::exception &error) {
      refused.push(object({{"binding",candidate.entry["binding"]},{"reason",s(error.what())}}));
    }
  }
  if (!candidates.size() && !intent.uncertainties.size())
    intent.uncertainties.push(s("No qualified typed choice linked the requested operation and operand evidence. Clarify the operation or its data type."));
  else if (!has_choice && !intent.uncertainties.size())
    intent.uncertainties.push(s(has_open_output ? "Review the unmet output requirements before building." :
        "Review the published operation and confirm its intended variant before building."));
  return object({{"status",s(candidates.size()==0 ? "abstained" :
      intent.uncertainties.size() ? "clarify" : "review_choices")},
      {"intent",object({{"operand_types",operand_types},{"arity_hint",Json::number(intent.arity)},
          {"series",b(intent.series)},{"numeric_result",b(intent.numeric_result)},
          {"count_requested",b(intent.count_requested)}})},
      {"selection_option",s(can_confirm && needs_confirmation ? "keep-first-occurrences" : "")},
      {"questions",intent.uncertainties},{"authored_output_requirements",authored},{"candidates",candidates},
      {"screened",screened},{"refused_evidence",refused},
      {"predicate_review",object({{"contracts_read",n(predicate_reviews)},{"truncated",b(predicate_truncated)}})},
      {"promotion_count",n(0)},{"review_required",b(true)}});
}
Json catalog_review(const fs::path &package, const std::string &manifest_pin,
                    const std::string &query, bool literal, std::string_view selection = {}) {
  const auto start = std::chrono::steady_clock::now();
  check(!query.empty() && query.size()<=256 && query.find_first_of("\r\n\t")==query.npos,
        "Catalog query must be one nonempty line of at most 256 bytes");
  const Package pkg{package,pinned_json(package/"manifest.json",manifest_pin)};
  const auto view = pkg.manifest["interfaces"]["qualified_bindings"];
  check(view["version"].text()=="unllm.qualified-row-bindings/1" &&
      view["lexical_pack"].text()=="packs/qualified-bindings","Missing ordinary qualified lexical projection");
  const auto projection = pkg.json("cross-check.json");
  check(projection["query_library"].text()==UNLLM_QUALIFIED_CATALOG_SEARCH_SHA256,
        "Qualified catalog search reader differs from its projection");
  QTemporaryDir temp;
  check(temp.isValid(),"Cannot allocate private catalog index view");
  const Lexical lexical(pkg,fs::path(temp.path().toStdString())/"index");
  Json response;
  if (literal) {
    auto hits = Json::array();
    for (const auto &row : lexical.hits(query)) hits.push(row);
    response = object({{"status",s("literal")},{"literal_hits",hits}});
  } else {
    const auto observations = lexical.query(query);
    response = typed_candidates(pkg,manifest_pin,observations,query,selection);
    response.set("lexical",observations);
  }
  response.set("schema",s("unllm.installed-catalog-search/1"));
  response.set("catalog_sha256",s(manifest_pin));
  response.set("query",s(query));
  response.set("elapsed_ms",Json::number(std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now()-start).count()));
  return response;
}
} // namespace

int search_installed_catalog(const fs::path &package, const std::string &manifest_pin,
                             const std::string &query, bool literal, std::string_view selection) {
  std::cout << canonical(catalog_review(package,manifest_pin,query,literal,selection)) << '\n';
  return 0;
}

Json authorize_installed_catalog_choice(const fs::path &package, const std::string &manifest_pin,
                                        const Json &choice) {
  const auto answer=choice["selection_answer"];
  check((choice.size()==8 || (choice.size()==9 && answer.is_string() && !answer.text().empty())) && choice["version"].text()==unllm::catalog_search_choice_version &&
            choice["catalog_sha256"].text()==manifest_pin,
        "Catalog choice does not match the pinned generation");
  const auto request=required_text(choice,"request");
  const auto identity=required_text(choice,"logical_id");
  check(sha256(request)==choice["request_sha256"].text(),"Catalog choice request digest differs");
  const auto review=catalog_review(package,manifest_pin,request,false,answer.text());
  for (const auto &row : review["candidates"].items()) {
    if (row["binding"]["logical_id"].text()!=identity) continue;
    check(!row["build_specification"].null(),"Selected candidate leaves an installed request obligation unresolved");
    check(canonical(row["build_specification"])==canonical(choice),
          "Catalog choice differs from the reviewed identity or obligation evidence");
    auto goal=object({{"version",s(standard_goal_version)},{"operation",row["operation"]},
        {"standard_sha256",row["standard_sha256"]},{"signature",row["typed_signature"]}});
    if (const auto stream=row["stream_plan"]; !stream.null()) {
      goal=object({{"version",s(ordered_filter_goal_version)},{"predicate",goal},{"relation",stream["relation"]},
                   {"result",s(stream["result"].text()=="integer" ? "count" : "values")}});
    }
    validate_standard_goal(goal);
    return object({{"goal",goal},{"search_choice",choice},{"binding",row["binding"]},
        {"authored_output_requirements",review["authored_output_requirements"]},
        {"build_obligations",row["build_obligations"]},{"stream_plan",row["stream_plan"]}});
  }
  for (const auto &row : review["refused_evidence"].items())
    if (row["binding"]["logical_id"].text()==identity)
      throw std::runtime_error(row["reason"].text());
  throw std::runtime_error("Selected candidate is absent from the pinned catalog review");
}
} // namespace v5
