#pragma once

#include <algorithm>
#include <cmath>
#include <span>

#include "krypton/ui/model/model.hpp"

namespace kr {
struct SeamlessToolbarPalette {
  bool dark;
  Color ink;
  Color field;
  Color hover;
  Color pressed;
  friend bool operator==(const SeamlessToolbarPalette&,
                         const SeamlessToolbarPalette&) = default;
};

[[nodiscard]] SeamlessToolbarPalette PageToolbarPalette(Color page) noexcept;

// Keep room for the address field before filling the extension row.
[[nodiscard]] inline float ToolbarAddressReserve(
    const design::Tokens& tokens = design::kTokens) noexcept {
  const auto& spacing = tokens.spacing;
  return 2 *
         (spacing.button_size + spacing.field_padding + spacing.urlbar_margin);
}

[[nodiscard]] inline std::size_t ToolbarExtensionCapacity(
    float toolbar_width,
    float fixed_controls,
    std::size_t action_count,
    const design::Tokens& tokens = design::kTokens) noexcept {
  const auto& spacing = tokens.spacing;
  const float extent = spacing.button_size + 2 * spacing.button_margin;
  if (!std::isfinite(toolbar_width) || !std::isfinite(fixed_controls) ||
      extent <= 0)
    return 0;
  return static_cast<std::size_t>(std::clamp(
      (toolbar_width - fixed_controls - ToolbarAddressReserve(tokens)) / extent,
      0.0f, static_cast<float>(action_count)));
}

// Reserve a native button target for the input and one for site information.
// The remaining actions overflow into the host's unified site-data menu.
[[nodiscard]] inline std::size_t AddressActionCapacity(
    float field_width,
    bool single_sidebar = false) noexcept {
  const auto& t = design::kTokens.spacing;
  const float extent = t.button_size + 2 * t.button_margin;
  if (!std::isfinite(field_width) || extent <= 0)
    return 0;
  const float padding =
      single_sidebar ? design::kTokens.single_sidebar.address_outer_padding
                     : t.field_padding;
  const float reserved_text =
      single_sidebar ? design::kTokens.single_sidebar.extension_text_reserve
                     : extent;
  const float available = field_width - 2 * padding - extent - reserved_text;
  return available > 0 ? static_cast<std::size_t>(available / extent) : 0;
}

inline void PlaceAddressActions(std::span<const ActionKind> kinds,
                                std::size_t capacity,
                                std::span<std::uint8_t> visible,
                                bool single_sidebar = false) noexcept {
  std::ranges::fill(visible, std::uint8_t{0});
  capacity = std::max(capacity,
                      static_cast<std::size_t>(
                          std::ranges::count(kinds, ActionKind::kSiteTools) +
                          std::ranges::count(kinds, ActionKind::kCopyLink) +
                          std::ranges::count(kinds, ActionKind::kTranslate)));
  const auto priority = [single_sidebar](ActionKind kind) {
    if (kind == ActionKind::kSiteTools)
      return -3;
    if (kind == ActionKind::kTranslate)
      return -2;
    if (kind == ActionKind::kZoomReset)
      return single_sidebar ? 3 : -1;
    if (kind == ActionKind::kCopyLink)
      return 0;
    return kind == ActionKind::kSiteSetting ? 0
           : kind == ActionKind::kPage      ? 1
                                            : 2;
  };
  std::size_t placed = 0;
  for (int rank = -3; rank != 3 && placed < capacity; ++rank)
    for (std::size_t i = 0;
         i < std::min(kinds.size(), visible.size()) && placed < capacity; ++i)
      if (priority(kinds[i]) == rank) {
        visible[i] = 1;
        ++placed;
      }
}
}  // namespace kr
