#include "krypton/ui/platform/library_calendar.hpp"

namespace kr::platform {
bool LocalCalendar(std::time_t seconds, std::tm& local) noexcept {
  return ::localtime_s(&local, &seconds) == 0;
}
}  // namespace kr::platform
