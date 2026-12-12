#pragma once

#include <optional>
#include <string_view>

#include "krypton/ui/model/model.hpp"

namespace kr {
[[nodiscard]] std::optional<MenuIcon> HostMenuGlyphRole(std::string_view glyph);
}  // namespace kr
