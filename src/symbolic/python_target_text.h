#pragma once
// Source fragments emitted only into user-requested Python target programs.
#include <array>
#include <string_view>
#include <utility>
namespace unllm::native::python_target {
using ParserFiles =
    std::array<std::pair<std::string_view, std::string_view>, 3>;
std::string_view parserGrammarHash();
ParserFiles parserFiles();
const char *streamPrelude();
const char *calculatorExpression();
const char *calculatorWidgets();
const char *behaviourWidgets();
} // namespace unllm::native::python_target
