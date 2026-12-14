#pragma once

#include <cstdint>
#include <ctime>

namespace kr::platform {
// Converts a Unix timestamp using the system's local calendar.
[[nodiscard]] bool LocalCalendar(std::time_t seconds, std::tm& local) noexcept;
}  // namespace kr::platform
