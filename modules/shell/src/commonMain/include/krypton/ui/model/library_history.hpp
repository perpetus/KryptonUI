#pragma once

#include <cstdint>
#include <string>

namespace kr {
enum class HistorySource : std::uint32_t { kHistory, kArchive };
enum class HistorySort : std::uint32_t {
  kDate,
  kSite,
  kMostVisited,
  kLastVisited
};
enum class LibraryWhen : std::uint32_t {
  kAnyTime,
  kToday,
  kLast7Days,
  kLast30Days
};
enum class DownloadFileGroup : std::uint32_t {
  kOther,
  kImage,
  kVideo,
  kAudio,
  kDocument,
  kArchive,
  kApp
};
enum class LibraryFilter : std::uint8_t {
  kWhen,
  kHistorySort,
  kHistorySource,
  kDownloadGroup,
  kMediaFolder,
  kClearSite
};

struct LibraryTimeRange {
  std::int64_t start = 0, end = 0;

  [[nodiscard]] bool Contains(std::int64_t time) const noexcept {
    return !start || (time >= start && (!end || time < end));
  }
};

struct LibraryHistoryState {
  std::uint64_t generation = 0;
  std::string site;
  HistorySource source = HistorySource::kHistory;
  HistorySort sort = HistorySort::kDate;
  LibraryTimeRange range;
  bool query_pending = false, loading = false, paging = false;
  bool has_more = false, failed = false;
};

struct LibraryCapabilities {
  bool history = false;
  bool boosts = false;
  bool move_spaces = false;
  bool move_tabs = false;
  bool edit_spaces = false;
  bool edit_themes = false;
};
}  // namespace kr
