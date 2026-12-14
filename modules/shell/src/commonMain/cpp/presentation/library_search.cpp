#include "krypton/ui/presentation/library_search.hpp"

#include <algorithm>

#include "krypton/ui/model/library.hpp"
#include "krypton/ui/model/ui_text.hpp"

namespace kr {
bool LibraryHasLocalSearch(LibrarySection section) noexcept {
  return section == LibrarySection::kMedia ||
         section == LibrarySection::kDownloads ||
         section == LibrarySection::kBoosts ||
         section == LibrarySection::kRouting;
}

UiText LibrarySearchPlaceholder(LibrarySection section) noexcept {
  switch (section) {
    case LibrarySection::kDownloads:
      return UiText::kLibrarySearchDownloads;
    case LibrarySection::kBoosts:
      return UiText::kLibrarySearchBoosts;
    case LibrarySection::kRouting:
      return UiText::kLibrarySearchRoutes;
    case LibrarySection::kHistory:
      return UiText::kLibrarySearchHistory;
    case LibrarySection::kMedia:
      return UiText::kLibrarySearchMedia;
    case LibrarySection::kSpaces:
      return UiText::kCount;
  }
  return UiText::kCount;
}

bool LibrarySearchMatches(std::string_view text,
                          std::string_view query) noexcept {
  if (query.empty())
    return true;
  constexpr auto fold = [](unsigned char c) {
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
  };
  return std::search(text.begin(), text.end(), query.begin(), query.end(),
                     [&](unsigned char a, unsigned char b) {
                       return fold(a) == fold(b);
                     }) != text.end();
}
}  // namespace kr
