#pragma once

#include <string>
#include <vector>

namespace kr::platform {
struct InterfaceFont {
  std::string family;
  std::string label;
};

// Call off the UI thread. Platforms without native controls return no fonts.
[[nodiscard]] const std::vector<InterfaceFont>& InstalledInterfaceFonts();
}  // namespace kr::platform
