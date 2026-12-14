#pragma once

#include <ctime>
#include <string>

#include "krypton/ui/model/library_history.hpp"

namespace kr {
struct UiTextView;

[[nodiscard]] LibraryTimeRange LibraryRange(LibraryWhen when) noexcept;
[[nodiscard]] std::int64_t LibraryDay(const std::tm& local) noexcept;
[[nodiscard]] std::string LibraryDayLabel(const std::tm& local,
                                          std::int64_t days_ago,
                                          UiTextView text);
}  // namespace kr
