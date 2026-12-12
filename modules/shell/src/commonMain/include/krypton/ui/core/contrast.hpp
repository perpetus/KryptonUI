#pragma once

#include "krypton/ui/core/color.hpp"

namespace kr {
[[nodiscard]] inline float RelativeLuminance(Color color) noexcept {
  const auto linear = [](std::uint8_t channel) {
    const float srgb = channel / 255.f;
    return srgb <= 0.04045f ? srgb / 12.92f
                            : std::pow((srgb + 0.055f) / 1.055f, 2.4f);
  };
  return 0.2126f * linear(color.r()) + 0.7152f * linear(color.g()) +
         0.0722f * linear(color.b());
}

[[nodiscard]] constexpr float Contrast(float first, float second) noexcept {
  return (std::max(first, second) + 0.05f) / (std::min(first, second) + 0.05f);
}
}  // namespace kr
