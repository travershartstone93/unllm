#include "unllm/symbolic/sentences.h"
#include "unllm/symbolic/common.h"

#include <limits>
#include <unicode/ubrk.h>
#include <unicode/utext.h>

namespace unllm::native {
std::vector<std::size_t> sentence_ends(std::string_view source) {
  if (source.size() > std::numeric_limits<int32_t>::max())
    throw ResourceLimit("Sentence index exceeds its UTF-8 size limit");
  UErrorCode status = U_ZERO_ERROR;
  icu::LocalUTextPointer text(
      utext_openUTF8(nullptr, source.data(), source.size(), &status));
  icu::LocalUBreakIteratorPointer sentences(
      ubrk_open(UBRK_SENTENCE, "en", nullptr, 0, &status));
  if (U_SUCCESS(status))
    ubrk_setUText(sentences.getAlias(), text.getAlias(), &status);
  if (U_FAILURE(status))
    throw std::runtime_error("Cannot locate sentence boundaries");
  std::vector<std::size_t> ends;
  for (auto end = ubrk_next(sentences.getAlias()); end != UBRK_DONE;
       end = ubrk_next(sentences.getAlias()))
    ends.push_back(static_cast<std::size_t>(end));
  return ends;
}
} // namespace unllm::native
