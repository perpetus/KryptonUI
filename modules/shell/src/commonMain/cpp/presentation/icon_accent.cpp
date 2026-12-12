#include "krypton/ui/presentation/icon_accent.hpp"

#include "krypton/ui/core/contrast.hpp"
#include "krypton/ui/presentation/library.hpp"

namespace kr {
Color IconAccent(Color accent,
                 std::span<const Color> backgrounds,
                 float minimum_contrast) noexcept {
  if (!accent.a())
    return {};
  accent = accent.WithAlpha(255);
  const auto legible = [&](Color candidate) {
    const auto light = RelativeLuminance(candidate);
    for (const auto background : backgrounds) {
      if (Contrast(light, RelativeLuminance(background)) < minimum_contrast)
        return false;
    }
    return true;
  };
  if (legible(accent))
    return accent;
  const auto lighter = legible(ClampLightness(accent, 1, 1));
  const auto darker = legible(ClampLightness(accent, 0, 0));
  if (!(lighter || darker))
    return {};
  // Find the nearest qualifying lightness in each available direction.
  const auto limit = [&](bool lighten) {
    float low = 0, high = 1;
    Color result =
        ClampLightness(accent, lighten ? 1.f : 0.f, lighten ? 1.f : 0.f);
    for (int step = 0; step < 10; ++step) {
      const float mid = (low + high) * 0.5f;
      const auto candidate = lighten ? ClampLightness(accent, mid, 1.f)
                                     : ClampLightness(accent, 0.f, 1.f - mid);
      if (legible(candidate)) {
        high = mid;
        result = candidate;
      } else {
        low = mid;
      }
    }
    return result;
  };
  if (!lighter || !darker)
    return limit(lighter);
  const auto light = limit(true);
  const auto dark = limit(false);
  const auto source = RelativeLuminance(accent);
  return RelativeLuminance(light) - source < source - RelativeLuminance(dark)
             ? light
             : dark;
}
}  // namespace kr
