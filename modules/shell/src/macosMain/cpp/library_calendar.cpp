#include "krypton/ui/platform/library_calendar.hpp"

namespace kr::platform {
bool LocalCalendar(std::time_t seconds, std::tm& local) noexcept {
  return ::localtime_r(&seconds, &local) != nullptr;
}
}  // namespace kr::platform
