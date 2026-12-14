#include <utility>

#include "krypton/ui/design/appearance_controls.generated.hpp"
#include "krypton/ui/presentation/settings.hpp"

namespace kr {
namespace {
constexpr const auto& kAppearance =
    design::kAppearanceControlsTokens.appearance_controls;
}  // namespace

float ResolveRadius(float radius, CornerStyle style) noexcept {
  switch (style) {
    case CornerStyle::kSquare:
      return radius * kAppearance.square_radius_scale;
    case CornerStyle::kSubtle:
      return radius * kAppearance.subtle_radius_scale;
    case CornerStyle::kRound:
      return radius * kAppearance.round_radius_scale;
    case CornerStyle::kRounded:
      return radius;
  }
  return radius;
}

float ResolveRowHeight(float height, RowHeight style) noexcept {
  switch (style) {
    case RowHeight::kCompact:
      return height + kAppearance.compact_row_delta;
    case RowHeight::kSpacious:
      return height + kAppearance.spacious_row_delta;
    case RowHeight::kRegular:
      return height;
  }
  return height;
}

float ResolveMotionScale(AnimationSpeed speed) noexcept {
  switch (speed) {
    case AnimationSpeed::kQuick:
      return kAppearance.quick_motion_scale;
    case AnimationSpeed::kSlow:
      return kAppearance.slow_motion_scale;
    case AnimationSpeed::kStandard:
      return 1.0f;
  }
  return 1.0f;
}

std::uint32_t DefaultChromeOpacity() noexcept {
  return static_cast<std::uint32_t>(kAppearance.default_opacity_percent);
}

Result<AppearancePrefs> EditAppearanceControls(AppearancePrefs prefs,
                                               AppearanceEdit edit) noexcept {
  auto& value = prefs.customization;
  if (!value.available)
    return Fail(ErrorCode::kUnsupported,
                "Appearance customization is unavailable");
  switch (edit.option) {
    case AppearanceOption::kCornerStyle:
      if (edit.value > std::to_underlying(CornerStyle::kRound))
        break;
      value.corners = static_cast<CornerStyle>(edit.value);
      return prefs;
    case AppearanceOption::kRowHeight:
      if (edit.value > std::to_underlying(RowHeight::kSpacious))
        break;
      value.rows = static_cast<RowHeight>(edit.value);
      return prefs;
    case AppearanceOption::kReduceMotion:
      if (edit.value > std::to_underlying(ReduceMotion::kNever))
        break;
      value.reduce_motion = static_cast<ReduceMotion>(edit.value);
      return prefs;
    case AppearanceOption::kAnimationSpeed:
      if (edit.value > std::to_underlying(AnimationSpeed::kQuick))
        break;
      value.animation_speed = static_cast<AnimationSpeed>(edit.value);
      return prefs;
    case AppearanceOption::kInterfaceFontSize:
      value.font_size = ClampAppearanceValue(edit.value, kMinimumInterfaceFont,
                                             kMaximumInterfaceFont);
      return prefs;
    case AppearanceOption::kChromeOpacity:
      if (prefs.window_material != WindowMaterialKind::kAcrylic)
        break;
      value.opacity = ClampAppearanceValue(edit.value, kMinimumChromeOpacity,
                                           kMaximumChromeOpacity);
      return prefs;
    default:
      break;
  }
  return Fail(ErrorCode::kInvalidArgument, "Invalid appearance customization");
}

}  // namespace kr
