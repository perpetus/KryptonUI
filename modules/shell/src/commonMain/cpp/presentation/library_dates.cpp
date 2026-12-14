#include "krypton/ui/presentation/library_dates.hpp"

#include <chrono>

#include "krypton/ui/model/ui_text.hpp"
#include "krypton/ui/platform/library_calendar.hpp"

namespace kr {
LibraryTimeRange LibraryRange(LibraryWhen when) noexcept {
  if (when == LibraryWhen::kAnyTime)
    return {};
  std::tm date{};
  if (!platform::LocalCalendar(std::time(nullptr), date))
    return {};
  date.tm_hour = date.tm_min = date.tm_sec = 0;
  date.tm_isdst = -1;
  auto tomorrow = date;
  ++tomorrow.tm_mday;
  if (when == LibraryWhen::kLast7Days)
    date.tm_mday -= 6;
  else if (when == LibraryWhen::kLast30Days)
    date.tm_mday -= 29;
  const auto start = std::mktime(&date);
  const auto end = std::mktime(&tomorrow);
  return start < 0 || end <= start
             ? LibraryTimeRange{}
             : LibraryTimeRange{static_cast<std::int64_t>(start) * 1000,
                                static_cast<std::int64_t>(end) * 1000};
}

std::int64_t LibraryDay(const std::tm& date) noexcept {
  using namespace std::chrono;
  return sys_days{year{date.tm_year + 1900} /
                  static_cast<unsigned>(date.tm_mon + 1) /
                  static_cast<unsigned>(date.tm_mday)}
      .time_since_epoch()
      .count();
}

std::string LibraryDayLabel(const std::tm& date,
                            std::int64_t days_ago,
                            UiTextView text) {
  if (days_ago == 0)
    return std::string(text[UiText::kLibraryToday]);
  if (days_ago == 1)
    return std::string(text[UiText::kLibraryYesterday]);
  if (days_ago > 1 && days_ago < 7) {
    std::string label(text[UiText::kLibraryDaysAgo]);
    if (const auto at = label.find("{days}"); at != std::string::npos)
      label.replace(at, sizeof("{days}") - 1, std::to_string(days_ago));
    return label;
  }
  char medium[96];
  const auto written =
      std::strftime(medium, sizeof(medium), "%b %d, %Y", &date);
  return std::string(medium, written);
}
}  // namespace kr
