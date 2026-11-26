#include "source_words.h"
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/utext.h>
#include <unicode/utf8.h>

namespace unllm::native {
SourceWords::SourceWords(const std::string &source) : source_(source) {
  UErrorCode status = U_ZERO_ERROR;
  icu::LocalUTextPointer text(
      utext_openUTF8(nullptr, source.data(), source.size(), &status));
  icu::LocalUBreakIteratorPointer words(
      ubrk_open(UBRK_WORD, "en", nullptr, 0, &status));
  if (U_SUCCESS(status))
    ubrk_setUText(words.getAlias(), text.getAlias(), &status);
  if (U_FAILURE(status))
    throw std::runtime_error("Cannot index the English request");
  for (int32_t start = ubrk_first(words.getAlias()),
               end = ubrk_next(words.getAlias());
       end != UBRK_DONE; start = end, end = ubrk_next(words.getAlias())) {
    int32_t i = start;
    bool visible = false;
    while (i < end) {
      UChar32 ch;
      U8_NEXT(source.data(), i, end, ch);
      if (ch < 0)
        throw Unsupported("Invalid UTF-8 in request");
      if (!u_isUWhiteSpace(ch))
        visible = true;
    }
    if (visible)
      spans_.push_back({static_cast<size_t>(start), static_cast<size_t>(end)});
  }
}
SourceSpan SourceWords::resolve(const Json &ids) const {
  if (!ids.is_array() || ids.size() != 2 || !ids.at(0).is_integer() ||
      !ids.at(1).is_integer())
    throw Unsupported("Source reference needs two integer word IDs");
  const auto first = ids.at(0).integer(), last = ids.at(1).integer();
  if (first < 1 || last < first || static_cast<uint64_t>(last) > spans_.size())
    throw Unsupported(
        "Source word range is outside the indexed request or reversed");
  return {spans_.at(first - 1).begin, spans_.at(last - 1).end};
}
std::string SourceWords::text(SourceSpan span) const {
  return source_.substr(span.begin, span.end - span.begin);
}
Json SourceWords::table() const {
  auto list = Json::array();
  for (auto s : spans_) {
    auto item = Json::object();
    item.set("id", Json::number(list.size() + 1));
    item.set("text", Json::string(text(s)));
    item.set("byte_start", Json::number(s.begin));
    item.set("byte_end", Json::number(s.end));
    list.push(item);
  }
  return list;
}
} // namespace unllm::native
