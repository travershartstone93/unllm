#pragma once

#include "binding_qualification.h"
#include <charconv>
#include <map>

namespace v5 {

inline unsigned word_result_bits(const Json &declaration) {
  const auto type = declaration["result"].text();
  if (type == "bool") return 1;
  if (type == "unsigned int") return 32;
  if (type == "unsigned long" || type == "unsigned long long") return 64;
  return 0;
}

inline bool word_projection_shape(const Json &candidate) {
  const auto profile = candidate["profile"], declaration = candidate["declaration"];
  const auto args = declaration["args"];
  const auto arg = args.at(0).text();
  return profile["id"].text() == "native-abi-batch" && profile["method"].text() == "bits" &&
      profile["breadth"].dump() == "64" && !profile["policy"].flag(true) &&
      args.is_array() && args.size() == 1 && (arg == "unsigned long" || arg == "unsigned long long") &&
      !declaration["variadic"].flag(true) && word_result_bits(declaration) != 0;
}

inline std::uint64_t observed_word(const Json &value) {
  const auto text = value.text();
  std::uint64_t number{};
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
  check(value.is_string() && error == std::errc{} && end == text.data() + text.size() &&
        std::to_string(number) == text, "Native word observation requires one canonical uint64 decimal string");
  return number;
}

inline std::string verify_word_projection(const Json &candidate, const Json &contract,
                                          const Json &direct, const Json &integration) {
  const auto declaration = candidate["declaration"], profile = candidate["profile"];
  const auto face = contract["interface"], claims = contract["claims"], source = contract["source"];
  const auto meaning = required_text(profile, "meaning"), symbol = required_text(declaration, "symbol");
  const auto bits = word_result_bits(declaration);
  check(word_projection_shape(candidate) &&
        declaration["signature"].text() == declaration["result"].text() + " (" + declaration["args"].at(0).text() + ")" &&
        declaration["member"].text() == "usr/include/stdbit.h" &&
        candidate["runtime_id"].text() == "libc.so.6" && candidate["family"].text() == "glibc" &&
        declaration["archive_sha256"].text() == source["archive_sha256"].text() &&
        candidate["adapter_sha256"].text() == source["implementation_sha256"].text() &&
        claims["upstream_usage"]["detail"].text() == symbol &&
        candidate["description"].text() == claims["postconditions"]["detail"].text() &&
        canonical(candidate["manual"]) == canonical(declaration["selected_manual"]) &&
        face["callable"].text() == "brick_miner::" + required_text(candidate, "wrapper") &&
        face["semantic_input"].text() == "JSON array of bounded bits call arguments" &&
        face["semantic_output"].text() == "ordered JSON array of native bits results" &&
        claims["preconditions"]["status"].text() == "declared" &&
        claims["preconditions"]["evidence"].dump() == R"(["scope.json"])" &&
        claims["preconditions"]["detail"].text() ==
          "A bounded JSON array of invocation arguments. " + required_text(profile, "scope"),
        "Native word declaration, ABI, semantics or retained adapter differs");

  const auto cases = direct["cases"], standalone = direct["observations"],
             ordinary = integration["observations"], native = candidate["native_cases"];
  check(cases.is_array() && cases.size() == 1 && canonical(candidate["cases"]) == canonical(cases) &&
        standalone.is_array() && standalone.size() == 1 && ordinary.is_array() && ordinary.size() == 1 &&
        native.is_array() && native.size() >= 8, "Missing finite native word witnesses");
  const auto probe = cases.at(0);
  const auto bytes = required_text(probe, "bytes");
  const auto input = Json::parse(bytes), expected = probe["expected"];
  check(input.is_array() && expected.is_array() && input.size() == native.size() && expected.size() == native.size(),
        "Native word witness shape differs from the approved invocation batch");
  for (const auto &observation : {standalone.at(0), ordinary.at(0)}) {
    check(observation["exit"].integer(-1) == 0 && observation["input_sha256"].text() == sha256(bytes) &&
          observation["native_cases"].integer(-1) == static_cast<std::int64_t>(native.size()) &&
          observation["native_mismatches"].is_array() && observation["native_mismatches"].size() == 0 &&
          canonical(observation["value"]) == canonical(expected),
          "Native ordinary or standalone outcome differs from the independent reference");
  }
  std::map<std::uint64_t, std::uint64_t> witnesses;
  for (std::size_t i = 0; i < native.size(); ++i) {
    const auto test = native.at(i), args = input.at(i);
    check(args.is_array() && args.size() == 1 && canonical(args) == canonical(test["args"]) &&
          canonical(test["expected"]) == canonical(expected.at(i)) &&
          test["proof"]["kind"].text() == "independent_model_of_pinned_manual",
          "Native word case differs from its pinned manual-derived witness");
    const auto value = observed_word(args.at(0)), result = observed_word(expected.at(i));
    check((bits == 64 || result < (std::uint64_t{1} << bits)) && witnesses.emplace(value, result).second,
          "Native word result exceeds its declared return type or repeats a witness");
  }
  constexpr auto top = std::uint64_t{1} << 63;
  constexpr auto maximum = UINT64_MAX;
  const auto matches = [&](std::uint64_t word, std::uint64_t result) {
    return witnesses.contains(word) && witnesses.at(word) == result;
  };
  check(witnesses.contains(0) && witnesses.contains(1) && witnesses.contains(top) &&
        witnesses.contains(top + 1) && witnesses.contains(maximum), "Missing unsigned boundary coverage");
  if (meaning == "bit_ceil")
    check(matches(0, 1) && matches(top, top) && matches(top + 1, 0) && matches(maximum, 0),
          "Native word ceiling does not prove zero on overflow");
  if (meaning.starts_with("bit_first_")) {
    const bool leading = meaning.starts_with("bit_first_leading_");
    const bool ones = meaning.ends_with("_one");
    check(matches(ones ? 0 : maximum, 0) &&
          matches(ones ? 1 : maximum - 1, leading ? 64 : 1),
          "Native bit position does not prove the searched end, one-based index and zero sentinel");
  }
  if (meaning == "bit_width")
    check(matches(0, 0) && matches(1, 1) && matches(maximum, 64),
          "Native bit width does not prove the zero and full-width result");
  if (meaning == "bit_count_zeros")
    check(matches(0, 64) && matches(1, 63) && matches(maximum, 0),
          "Native zero-bit count does not prove whole-word coverage");
  return meaning;
}

} // namespace v5
