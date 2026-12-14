#include "krypton/ui/platform/library_calendar.hpp"

namespace kr::platform {
bool LocalCalendar(std::time_t seconds, std::tm& local) noexcept {
#ifdef _WIN32
  return ::localtime_s(&local, &seconds) == 0;
#else
  return ::localtime_r(&seconds, &local) != nullptr;
#endif
}
}  // namespace kr::platform
