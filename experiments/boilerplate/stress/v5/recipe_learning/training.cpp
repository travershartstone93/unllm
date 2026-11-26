#include "../transfer_support.h"
#include "ir.h"

#include <iostream>
#include <set>

namespace {
using namespace v5;
using unllm::algorithm::Node;
using unllm::algorithm::Op;
using unllm::algorithm::Type;

std::string_view checked_operator(const Node &node) {
  check(node.type == Type::integer && node.operands.size() == 2,
        "Expected a binary integer operation");
  switch (node.op) {
  case Op::add:
    return "checked_add_i64";
  case Op::sub:
    return "checked_sub_i64";
  case Op::mul:
    return "checked_mul_i64";
  default:
    throw Unsupported("Recipe grammar permits checked add, sub and mul");
  }
}

bool reads(const Node &n, int slot) {
  return n.op == Op::read && n.slot == slot;
}

std::string literal(const Node &node) {
  check(node.op == Op::literal && node.type == Type::integer,
        "Expected an integer literal");
  return "i64_" + std::to_string(node.literal);
}

// The inner binder is the element. State is confined to the outer update.
std::string element_term(const Node &node, int element) {
  if (reads(node, element))
    return "$0";
  if (node.op == Op::literal)
    return literal(node);
  const auto op = checked_operator(node);
  const auto left = element_term(node.operands[0], element);
  const auto right = element_term(node.operands[1], element);
  return "(" + std::string(op) + " " + left + " " + right + ")";
}

std::string projection(const Json &ir) {
  const auto program = unllm::algorithm::decode(ir);
  check(program.functions.size() == 1, "Training projection has one function");
  const auto &fn = program.functions.front();
  check(fn.parameters == 1 && fn.slots.front() == Type::sequence &&
            fn.result == Type::sequence && fn.body.size() == 3,
        "Training projection takes an integer sequence and emits a scan");
  const auto &state = fn.body[0], &output = fn.body[1], &loop = fn.body[2];
  check(state.op == Op::assign && output.op == Op::assign &&
            state.operands[0].op == Op::literal &&
            output.operands[0].op == Op::empty &&
            reads(fn.output, output.slot) && loop.op == Op::each &&
            reads(loop.operands[0], 0) && loop.body.size() == 2,
        "Expected one locally initialized ordered scan");
  const auto &update = loop.body[0], &append = loop.body[1];
  check(update.op == Op::assign && update.slot == state.slot &&
            append.op == Op::assign && append.slot == output.slot &&
            append.operands[0].op == Op::append &&
            reads(append.operands[0].operands[0], output.slot) &&
            reads(append.operands[0].operands[1], state.slot),
        "Expected an inclusive scan that appends the updated state");

  const auto &step = update.operands[0];
  const auto op = checked_operator(step);
  check(reads(step.operands[0], state.slot),
        "Expected state as the left operand");
  const auto term = element_term(step.operands[1], loop.slot);
  return "(inclusive_scan_i64 " + literal(state.operands[0]) + " (lam (lam (" +
         std::string(op) + " $1 " + term + "))))";
}

std::string pinned_input(const fs::path &base, const Json &ref) {
  fields_only(ref, {"path", "sha256"});
  const auto relative = fs::path(required_text(ref, "path"));
  check(relative.is_relative(), "Absolute training source");
  const auto path = fs::canonical(base / relative);
  const auto scoped = path.lexically_relative(base);
  check(!scoped.empty() && *scoped.begin() != "..",
        "Training source escaped its root");
  auto bytes = read_file(path);
  check(sha256(bytes) == required_text(ref, "sha256"),
        "Training source pin mismatch at " + relative.string());
  return bytes;
}

void export_training(const fs::path &corpus, const Json &sources,
                     const fs::path &out) {
  fields_only(sources, {"schema", "sources"});
  check(sources["schema"].text() == "unllm.recipe-training-sources/1",
        "Unknown training manifest version");
  const auto listed = sources["sources"];
  check(listed.is_array() && listed.size() > 0 && listed.size() <= 32,
        "Expected 1 to 32 reviewed training sources");
  const auto repo = fs::canonical(UNLLM_SOURCE_DIR);
  std::set<std::string> ids, admitted_forms;
  auto programs = Json::array();
  auto lineage = Json::array();
  for (const auto &entry : listed.items()) {
    fields_only(entry, {"id", "program", "selector", "ir_sha256", "evidence"});
    check(ids.insert(required_text(entry, "id")).second, "Duplicate source ID");
    const auto artifact = Json::parse(pinned_input(corpus, entry["program"]));
    const auto selector = required_text(entry, "selector");
    check(selector == "root" || selector == "ir", "Unknown IR selector");
    const auto ir = selector == "root" ? artifact : artifact["ir"];
    check(digest(ir) == required_text(entry, "ir_sha256"),
          "Typed IR pin mismatch");
    check(Json::parse(pinned_input(repo, entry["evidence"])).is_object(),
          "Expected a pinned verification receipt");

    const auto form = projection(ir);
    const bool admitted = admitted_forms.insert(form).second;
    if (admitted)
      programs.push(Json::string(form));
    auto row = entry.clone();
    row.set("form_sha256", Json::string(sha256(form)));
    row.set("admitted", Json::boolean(admitted));
    lineage.push(row);
  }

  auto metadata = Json::parse(R"({
    "schema":"unllm.recipe-training-projection/1",
    "signature":"ints->ints",
    "input_bound":64,
    "arithmetic":"checked signed 64-bit, preserving operand order",
    "effect":"no external effects; overflow rejects evaluation",
    "ownership":"local accumulator and output created for each call",
    "scope":"inclusive scan with one state update per element and no escaping state",
    "status":"offline discovery input"
  })");
  metadata.set("sources_sha256", Json::string(digest(sources)));
  metadata.set("programs", Json::number(programs.size()));
  metadata.set("lineage", lineage);
  check(fs::create_directory(out), "Use a fresh training export directory");
  save(out / "programs.json", canonical(programs) + "\n");
  save(out / "training.json", canonical(metadata) + "\n");
}
} // namespace

int main(int argc, char **argv) try {
  using namespace v5;
  check(argc == 5,
        "Usage: v5-recipe-training CORPUS_ROOT SOURCES SHA256 NEW_DIR");
  const auto manifest = read_file(argv[2], 65536);
  check(sha256(manifest) == argv[3], "Training manifest pin mismatch");
  export_training(fs::canonical(argv[1]), Json::parse(manifest), argv[4]);
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
