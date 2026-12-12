#pragma once

#include <span>

#include "krypton/ui/core/color.hpp"

namespace kr {
[[nodiscard]] Color IconAccent(Color accent,
                               std::span<const Color> backgrounds,
                               float minimum_contrast) noexcept;
}  // namespace kr
