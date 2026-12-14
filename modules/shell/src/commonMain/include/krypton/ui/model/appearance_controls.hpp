#pragma once

#include <cstdint>

namespace kr {

enum class CornerStyle : std::uint32_t { kRounded, kSquare, kSubtle, kRound };
enum class RowHeight : std::uint32_t { kRegular, kCompact, kSpacious };
enum class ReduceMotion : std::uint32_t { kSystem, kAlways, kNever };
enum class AnimationSpeed : std::uint32_t { kStandard, kSlow, kQuick };

struct AppearanceControls {
  CornerStyle corners = CornerStyle::kRounded;
  RowHeight rows = RowHeight::kRegular;
  ReduceMotion reduce_motion = ReduceMotion::kSystem;
  AnimationSpeed animation_speed = AnimationSpeed::kStandard;
  std::uint32_t font_size = 0;
  std::uint32_t opacity = 0;
  bool available = false;
  friend bool operator==(AppearanceControls, AppearanceControls) = default;
};

inline constexpr std::uint32_t kMinimumInterfaceFont = 11;
inline constexpr std::uint32_t kMaximumInterfaceFont = 20;
inline constexpr std::uint32_t kMinimumChromeOpacity = 30;
inline constexpr std::uint32_t kMaximumChromeOpacity = 100;

[[nodiscard]] float ResolveRadius(float radius, CornerStyle style) noexcept;
[[nodiscard]] float ResolveRowHeight(float height, RowHeight style) noexcept;
[[nodiscard]] float ResolveMotionScale(AnimationSpeed speed) noexcept;
[[nodiscard]] std::uint32_t DefaultChromeOpacity() noexcept;

[[nodiscard]] constexpr std::uint32_t ClampAppearanceValue(
    std::uint32_t value,
    std::uint32_t minimum,
    std::uint32_t maximum) {
  if (!value)
    return 0;
  if (value < minimum)
    return minimum;
  return value > maximum ? maximum : value;
}

}  // namespace kr
