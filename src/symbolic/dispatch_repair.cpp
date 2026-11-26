#include "dispatch_repair.h"
#include <algorithm>
#include <charconv>
#include <memory>
#include <sstream>

namespace unllm::native {
namespace {
namespace fs = std::filesystem;

Json find_node(const Json &tree, const auto &match) {
  if (match(tree))
    return tree;
  for (const auto &child : tree["inner"].items())
    if (auto found = find_node(child, match); !found.null())
      return found;
  return {};
}

Json declaration(const fs::path &repo, const fs::path &source,
                 const std::string &name, Deadline deadline) {
  const auto result = Process({"/usr/bin/clang++", "-std=c++20", "-fsyntax-only",
                              "-I", (repo / "include").string(), "-Xclang",
                              "-ast-dump=json", "-Xclang", "-ast-dump-filter",
                              "-Xclang", name, source.string()},
                             repo.string(), 4 * 1024 * 1024).finish(deadline);
  if (result.exit_code != 0)
    return {};
  std::unique_ptr<json_tokener, decltype(&json_tokener_free)> parser(
      json_tokener_new_ex(256), &json_tokener_free);
  if (!parser)
    throw std::runtime_error("Cannot allocate dispatch AST reader");
  // Clang may print multiple JSON documents for a substring filter.
  Json match;
  for (std::size_t offset = result.out.find_first_not_of(" \t\r\n");
       offset != std::string::npos;) {
    json_tokener_reset(parser.get());
    Json node(json_tokener_parse_ex(parser.get(), result.out.data() + offset,
                                    static_cast<int>(result.out.size() - offset)));
    const auto consumed = json_tokener_get_parse_end(parser.get());
    if (!consumed || json_tokener_get_error(parser.get()) != json_tokener_success)
      return {};
    offset = result.out.find_first_not_of(" \t\r\n", offset + consumed);
    if (node["kind"].text() != "FunctionDecl" || node["name"].text() != name ||
        node["loc"]["file"].text() != source.string())
      continue;
    auto children = node["inner"].items();
    if (std::none_of(children.begin(), children.end(), [](const Json &child) {
          return child["kind"].text() == "CompoundStmt";
        }))
      continue;
    if (!match.null())
      return {};
    match = node;
  }
  return match;
}

Json transparent(Json expr) {
  for (;;) {
    const auto kind = expr["kind"].text();
    if (expr["inner"].size() != 1 ||
        (kind != "ImplicitCastExpr" && kind != "ExprWithCleanups" &&
         kind != "CXXBindTemporaryExpr" && kind != "MaterializeTemporaryExpr" &&
         kind != "ParenExpr" && kind != "CXXFunctionalCastExpr"))
      return expr;
    expr = expr["inner"].at(0);
  }
}

bool reads(const Json &expr, const Json &decl) {
  const auto node = transparent(expr);
  return node["kind"].text() == "DeclRefExpr" &&
         node["referencedDecl"]["id"].text() == decl["id"].text();
}

bool calls(const Json &tree, const std::string &callee) {
  const auto children = tree["inner"].items();
  if (children.empty())
    return false;
  const auto reference = transparent(children.front());
  const auto target = reference["referencedDecl"];
  return reference["kind"].text() == "DeclRefExpr" &&
         target["kind"].text() == "FunctionDecl" &&
         target["name"].text() == callee;
}

int positional_index(Json expr, const Json &argv) {
  expr = transparent(expr);
  if (expr["kind"].text() == "CXXConstructExpr") {
    const auto arguments = expr["inner"].items();
    if (arguments.empty() ||
        std::any_of(arguments.begin() + 1, arguments.end(), [](const Json &value) {
          return value["kind"].text() != "CXXDefaultArgExpr";
        }))
      return -1;
    expr = transparent(arguments.front());
  }
  const auto children = expr["inner"];
  if (expr["kind"].text() != "ArraySubscriptExpr" || children.size() != 2 ||
      !reads(children.at(0), argv))
    return -1;
  const auto index = transparent(children.at(1));
  if (index["kind"].text() != "IntegerLiteral")
    return -1;
  const auto digits = index["value"].text();
  int number = -1;
  const auto end = digits.data() + digits.size();
  const auto parsed = std::from_chars(digits.data(), end, number);
  return parsed.ec == std::errc{} && parsed.ptr == end ? number : -1;
}

Json argument_one(const Json &statement, const Json &argv) {
  if (statement["kind"].text() != "DeclStmt" || statement["inner"].size() != 1)
    return {};
  const auto variable = statement["inner"].at(0);
  if (variable["kind"].text() != "VarDecl" || variable["inner"].size() != 1 ||
      !dispatch_identifier(variable["name"].text()) ||
      variable["type"]["qualType"].text() != "const std::string")
    return {};
  return positional_index(variable["inner"].at(0), argv) == 1 ? variable : Json{};
}

std::string compared_command(const Json &expr, const Json &selector) {
  const auto parts = expr["inner"];
  if (expr["kind"].text() != "CXXOperatorCallExpr" || parts.size() != 3 ||
      !calls(expr, "operator=="))
    return {};
  const auto literal_node = reads(parts.at(1), selector) ? transparent(parts.at(2)) :
                            reads(parts.at(2), selector) ? transparent(parts.at(1)) :
                                                          Json{};
  if (literal_node["kind"].text() != "StringLiteral")
    return {};
  const auto literal = literal_node["value"].text();
  if (literal.size() < 3 || literal.front() != '"' || literal.back() != '"')
    return {};
  auto command = literal.substr(1, literal.size() - 2);
  return dispatch_identifier(command) ? command : std::string{};
}

bool arity_test(const Json &condition, const Json &argc) {
  const auto op = condition["opcode"].text();
  const auto parts = condition["inner"];
  return condition["kind"].text() == "BinaryOperator" &&
         (op == "==" || op == ">=" || op == ">") && parts.size() == 2 &&
         reads(parts.at(0), argc) &&
         transparent(parts.at(1))["kind"].text() == "IntegerLiteral";
}

std::string sibling_command(const Json &branch, const Json &selector,
                            const Json &argc, const Json &argv) {
  const auto parts = branch["inner"];
  if (branch["kind"].text() != "IfStmt" || parts.size() != 2)
    return {};
  const auto condition = parts.at(0);
  const auto operands = condition["inner"];
  if (condition["kind"].text() != "BinaryOperator" ||
      condition["opcode"].text() != "&&" || operands.size() != 2)
    return {};
  for (const auto i : {0, 1}) {
    const auto command = compared_command(operands.at(i), selector);
    if (command.empty() || !arity_test(operands.at(1 - i), argc))
      continue;
    auto exit = parts.at(1);
    if (exit["kind"].text() == "CompoundStmt" && exit["inner"].size())
      exit = exit["inner"].at(exit["inner"].size() - 1);
    if (exit["kind"].text() != "ReturnStmt" || exit["inner"].size() != 1)
      continue;
    const auto returned = transparent(exit["inner"].at(0));
    const auto invocation = returned["inner"].items();
    if (returned["kind"].text() == "CallExpr" && calls(returned, command) &&
        std::any_of(invocation.begin() + 1, invocation.end(), [&](const Json &arg) {
          return positional_index(arg, argv) >= 2;
        }))
      return command;
  }
  return {};
}

std::optional<int> fixed_arity(const Json &handler) {
  const auto type_name = handler["type"]["qualType"].text();
  if (!type_name.starts_with("int (") || type_name.find("...") != type_name.npos)
    return {};
  int arguments = 0;
  for (const auto &node : handler["inner"].items()) {
    if (node["kind"].text() != "ParmVarDecl")
      continue;
    const auto type = node["type"]["qualType"].text();
    if (type != "const std::string &" && type != "std::string" &&
        type != "const char *")
      return {};
    if (node.contains("init") || ++arguments > 8)
      return {};
  }
  return arguments;
}

bool documented(const Json &usage, const std::string &tool, const std::string &command,
                int arity) {
  int descriptions = 0;
  const auto conflict = find_node(usage, [&](const Json &node) {
    if (node["kind"].text() != "StringLiteral")
      return false;
    const auto bytes = Json::parse(node["value"].text()).text();
    std::istringstream lines(bytes);
    for (std::string line; std::getline(lines, line);) {
      std::istringstream words(line);
      std::string program, verb;
      if (!(words >> program >> verb) || program != tool || verb != command)
        continue;
      ++descriptions;
      int fields = 0;
      for (std::string field; words >> field; ++fields)
        if (field.find_first_of("[]|") != field.npos || field.find("...") != field.npos ||
            field.starts_with("-"))
          return true;
      if (fields != arity)
        return true;
    }
    return false;
  });
  return conflict.null() && descriptions == 1;
}
} // namespace

bool dispatch_identifier(const std::string &value) {
  return !value.empty() && value.size() <= 64 &&
         value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") ==
             std::string::npos &&
         (value.front() < '0' || value.front() > '9');
}

std::optional<std::string>
repair_missing_dispatch(const Json &probe, const fs::path &repo, const fs::path &source,
                        const std::string &original, Deadline deadline, Json &evidence) {
  auto stop = [&](const char *outcome) -> std::optional<std::string> {
    evidence.set("outcome", Json::string(outcome));
    return {};
  };
  const auto tool = required_text(probe, "tool"), command = required_text(probe, "command");
  if (!dispatch_identifier(tool) || !dispatch_identifier(command))
    return stop("unsupported_tool_or_subcommand");
  const auto main = declaration(repo, source, "main", deadline);
  Json body;
  std::vector<Json> parameters;
  for (const auto &child : main["inner"].items()) {
    if (child["kind"].text() == "ParmVarDecl")
      parameters.push_back(child);
    else if (child["kind"].text() == "CompoundStmt")
      body = child;
  }
  if (body.null() || parameters.size() != 2 ||
      parameters[0]["type"]["qualType"].text() != "int" ||
      parameters[1]["type"]["qualType"].text() != "char **" ||
      !dispatch_identifier(parameters[0]["name"].text()) ||
      !dispatch_identifier(parameters[1]["name"].text()))
    return stop("unsupported_main_dispatch_layout");
  if (!find_node(body, [&](const Json &node) {
        return node["kind"].text() == "StringLiteral" &&
               node["value"].text() == "\"" + command + "\"";
      }).null())
    return stop("dispatch_key_present_in_main");
  if (!find_node(body, [&](const Json &node) {
        return node["kind"].text() == "CallExpr" && calls(node, command);
      }).null())
    return stop("handler_already_called_by_main");

  const auto arity = fixed_arity(declaration(repo, source, command, deadline));
  if (!arity)
    return stop("no_unique_fixed_arity_handler");
  try {
    if (!documented(declaration(repo, source, "usage", deadline), tool, command, *arity))
      return stop("handler_arity_not_corroborated_by_usage");
  } catch (const std::runtime_error &) {
    return stop("usage_literal_unavailable");
  }

  Json selected, insertion;
  std::string sibling;
  for (const auto &statement : body["inner"].items()) {
    if (selected.null())
      selected = argument_one(statement, parameters[1]);
    else {
      sibling = sibling_command(statement, selected, parameters[0], parameters[1]);
      if (!sibling.empty()) {
        insertion = statement["range"]["begin"];
        break;
      }
      return stop("unexpected_dispatch_setup_after_selector");
    }
  }
  if (!insertion["offset"].is_integer())
    return stop("no_source_traced_sibling_dispatch");
  const auto offset = insertion["offset"].integer();
  if (offset < 0 || static_cast<std::size_t>(offset) >= original.size() ||
      original.substr(offset, 2) != "if")
    return stop("invalid_dispatch_insertion");
  const auto newline = original.rfind('\n', offset);
  const auto begin = newline == original.npos ? 0 : newline + 1;
  const auto indent = original.substr(begin, offset - begin);
  if (indent.find_first_not_of(" \t") != indent.npos)
    return stop("unsupported_sibling_indentation");
  const auto selector = selected["name"].text(), argc = parameters[0]["name"].text(),
             argv = parameters[1]["name"].text();
  std::string code = indent + "if (" + selector + " == \"" + command +
                     "\" && " + argc + " == " + std::to_string(*arity + 2) +
                     ") return " + command + "(";
  for (int i = 0; i < *arity; ++i) {
    if (i)
      code += ", ";
    code += argv + "[" + std::to_string(i + 2) + "]";
  }
  std::string edited = original;
  edited.insert(begin, code + ");\n");
  evidence.set("outcome", Json::string("source_candidate"));
  evidence.set("source_traced_sibling", Json::string(sibling));
  evidence.set("handler", Json::string(command));
  evidence.set("documented_positional_arguments", Json::number(*arity));
  evidence.set("source_insertion_byte", Json::number(begin));
  return edited;
}

bool binds_documented_dispatch(const std::string &command, const fs::path &repo,
                               const fs::path &source, const fs::path &edited,
                               Deadline deadline) {
  if (!dispatch_identifier(command))
    return false;
  // Match the declaration at the call site rather than the spelling of the
  // callee. A same-named local callable or external overload is ineligible.
  const auto matcher =
      "match callExpr(isExpansionInMainFile(),hasAncestor(functionDecl(hasName(\"main\"),"
      "isExpansionInMainFile())),callee(functionDecl(hasName(\"" + command +
      "\"),isDefinition(),isExpansionInMainFile()))).bind(\"handler\")";
  const auto result = Process({"/usr/bin/clang-query", "-c=set bind-root false",
                              "-c=" + matcher, edited.string(), "--", "-std=c++20",
                              "-I" + (repo / "include").string(), "-iquote",
                              source.parent_path().string()},
                             repo.string(), 128 * 1024).finish(deadline);
  return result.exit_code == 0 && result.out.ends_with("\n1 match.\n");
}
} // namespace unllm::native
