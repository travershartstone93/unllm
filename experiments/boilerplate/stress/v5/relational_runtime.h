#pragma once

namespace v5 {
// Runtime primitives for lowered row plans. Column indices, operation order,
// range bounds, reduction and projection are supplied by the typed planner.
inline constexpr char relational_runtime[] = R"cpp(
#include <QDate>
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace row_report {
using Integer = std::int64_t;
using Cell = std::variant<std::monostate, std::string, Integer>;
using Row = std::vector<Cell>;
using Rows = std::vector<Row>;

struct Decoder {
  enum Kind { ascii_identifier, gregorian_date, signed_decimal_int32 };
  Kind kind;
  std::string extra;
  int first_year;
  int last_year;
  bool discard_impossible;
};

static Cell decode(const std::string &text, const Decoder &decoder) {
  if (decoder.kind == Decoder::signed_decimal_int32) {
    std::int32_t value = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
      throw std::runtime_error("Invalid signed decimal int32");
    return Integer(value);
  }
  if (decoder.kind == Decoder::ascii_identifier) {
    const auto allowed = [&](unsigned char c) {
      return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
             (c >= '0' && c <= '9') || decoder.extra.find(c) != std::string::npos;
    };
    if (text.empty() || !std::all_of(text.begin(), text.end(), allowed))
      throw std::runtime_error("Invalid ASCII row field");
    return text;
  }
  if (text.size() != 10 || text[4] != '-' || text[7] != '-')
    throw std::runtime_error("Invalid date layout");
  const auto digits = [&](std::size_t begin, std::size_t end) {
    int value = 0;
    for (std::size_t i = begin; i < end; ++i) {
      if (text[i] < '0' || text[i] > '9') throw std::runtime_error("Invalid date layout");
      value = value * 10 + text[i] - '0';
    }
    return value;
  };
  const auto year = digits(0, 4);
  if (year < decoder.first_year || year > decoder.last_year)
    throw std::runtime_error("Date outside the declared years");
  const QDate date(year, digits(5, 7), digits(8, 10));
  if (date.isValid()) return Integer(date.toJulianDay());
  if (decoder.discard_impossible) return {};
  throw std::runtime_error("Invalid required Gregorian date");
}

static Rows split_rows(const std::vector<std::string> &lines, std::size_t first,
                       const std::vector<Decoder> &columns) {
  Rows result;
  for (std::size_t index = first; index < lines.size(); ++index) {
    const auto &line = lines[index];
    Row row;
    std::size_t begin = 0;
    for (std::size_t field = 0; field < columns.size(); ++field) {
      const auto end = line.find('\t', begin);
      if ((end == std::string::npos) != (field + 1 == columns.size()))
        throw std::runtime_error("Wrong number of tab-separated fields");
      row.push_back(decode(line.substr(begin, end - begin), columns[field]));
      if (end != std::string::npos) begin = end + 1;
    }
    if (std::none_of(row.begin(), row.end(), [](const Cell &value) { return !value.index(); }))
      result.push_back(std::move(row));
  }
  return result;
}

static void day_difference(Rows &rows, std::size_t field, const Cell &reference) {
  for (auto &row : rows)
    row.emplace_back(std::get<Integer>(row.at(field)) - std::get<Integer>(reference));
}

static void normalize_ascii_key(Rows &rows, std::size_t field) {
  const auto input_width = rows.empty() ? 0 : rows.front().size();
  for (auto &row : rows) {
    const auto *text = std::get_if<std::string>(&row.at(field));
    if (!text) continue;
    const auto first = text->find_first_not_of(' ');
    if (first == std::string::npos) continue;
    auto key = text->substr(first, text->find_last_not_of(' ') - first + 1);
    for (auto &c : key)
      if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    row.emplace_back(std::move(key));
  }
  rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row &row) {
    return row.size() == input_width;
  }), rows.end());
}

static void filter_integer(Rows &rows, std::size_t field, Integer low, Integer high) {
  rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row &row) {
    const auto n = std::get<Integer>(row.at(field));
    return n < low || n > high;
  }), rows.end());
}

template<class State, class Update, class Finish>
static void reduce(Rows &rows, std::size_t key, std::size_t value, Update update, Finish finish) {
  std::map<Cell, State> groups;
  for (const auto &row : rows) update(groups[row.at(key)], row.at(value));
  rows.clear();
  for (const auto &[group, state] : groups) rows.push_back({group, finish(state)});
}

static void reduce_min(Rows &rows, std::size_t key, std::size_t value) {
  reduce<Cell>(rows, key, value, [](Cell &current, const Cell &next) {
    if (!current.index() || next < current) current = next;
  }, [](const Cell &current) { return current; });
}

static void reduce_count_distinct(Rows &rows, std::size_t key, std::size_t value) {
  reduce<std::set<Cell>>(rows, key, value, [](std::set<Cell> &current, const Cell &next) {
    current.insert(next);
  }, [](const std::set<Cell> &current) { return Integer(current.size()); });
}

static void reduce_sum_int32(Rows &rows, std::size_t key, std::size_t value) {
  reduce<Integer>(rows, key, value, [](Integer &current, const Cell &next) {
    const auto delta = std::get<Integer>(next);
    if ((delta > 0 && current > std::numeric_limits<Integer>::max() - delta) ||
        (delta < 0 && current < std::numeric_limits<Integer>::min() - delta))
      throw std::runtime_error("Integer reduction overflow");
    current += delta;
  }, [](Integer current) {
    if (current < std::numeric_limits<std::int32_t>::min() ||
        current > std::numeric_limits<std::int32_t>::max())
      throw std::runtime_error("Net delta outside signed int32");
    return current;
  });
}

static void sort_rows(Rows &rows, const std::vector<std::size_t> &fields) {
  std::stable_sort(rows.begin(), rows.end(), [&](const Row &left, const Row &right) {
    for (const auto field : fields) {
      if (left.at(field) != right.at(field)) return left.at(field) < right.at(field);
    }
    return false;
  });
}

static void render_ascii_tsv(std::ostream &sink, const Rows &rows,
                             const std::vector<std::size_t> &fields) {
  for (const auto &row : rows) {
    bool first = true;
    for (const auto field : fields) {
      if (!first) sink.put('\t');
      first = false;
      const auto &value = row.at(field);
      if (const auto *text = std::get_if<std::string>(&value)) {
        if (std::any_of(text->begin(), text->end(), [](unsigned char c) {
              return c < 32 || c > 126;
            }))
          throw std::runtime_error("Text cannot be rendered as an ASCII TSV field");
        sink.write(text->data(), text->size());
      } else {
        const auto rendered = std::to_string(std::get<Integer>(value));
        sink.write(rendered.data(), rendered.size());
      }
    }
    sink.put('\n');
  }
}

static void write_ascii_tsv(const char *path, const Rows &rows,
                            const std::vector<std::size_t> &fields) {
  std::ofstream sink;
  sink.exceptions(std::ios::badbit | std::ios::failbit);
  sink.open(path, std::ios::binary | std::ios::trunc);
  render_ascii_tsv(sink, rows, fields);
  sink.close();
}
} // namespace row_report
)cpp";
} // namespace v5
