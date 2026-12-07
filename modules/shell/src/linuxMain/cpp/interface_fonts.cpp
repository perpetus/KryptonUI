#include "krypton/ui/platform/interface_fonts.hpp"

namespace kr::platform {
const std::vector<InterfaceFont>& InstalledInterfaceFonts() {
  static const std::vector<InterfaceFont> fonts;
  return fonts;
}
}  // namespace kr::platform
