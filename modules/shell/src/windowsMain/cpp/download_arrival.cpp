// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
// The download icon follows a curved path into the Library.
#include "download_arrival.hpp"

#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "native_appearance.hpp"
#include "native_theme.hpp"

namespace kr::win {
namespace {
constexpr auto& kArrival = kTokens.download_arrival;

float Curve(float t, float first, float second) {
  const auto inv = 1 - t;
  return 3 * inv * inv * t * first + 3 * inv * t * t * second + t * t * t;
}

// CSS eases the whole sequence. Composition's easing is per segment, so map
// the keyframe positions back to time and interpolate linearly between them.
float KeyframeTime(float progress) {
  if (progress == 0 || progress == 1)
    return progress;
  float low = 0, high = 1;
  for (int i = 0; i < 16; ++i) {
    const auto mid = (low + high) / 2;
    if (Curve(mid, kArrival.easing[1], kArrival.easing[3]) < progress)
      low = mid;
    else
      high = mid;
  }
  return Curve((low + high) / 2, kArrival.easing[0], kArrival.easing[2]);
}
}  // namespace

DownloadArrival::~DownloadArrival() {
  Stop();
}

void DownloadArrival::Ensure() {
  if (visual_)
    return;
  surface_.Ensure();
  outer_ = controls::Border();
  outer_.Width(kArrival.size);
  outer_.Height(kArrival.size);
  SetChromeCorners(outer_, UniformCorners(kArrival.size / 2));
  outer_.Padding(UniformThickness(kArrival.ring));
  outer_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  outer_.VerticalAlignment(xaml::VerticalAlignment::Top);
  inner_ = controls::Border();
  SetChromeCorners(inner_, UniformCorners(kArrival.size / 2 - kArrival.ring));
  arrow_ = Glyph(L"\uE896", kArrival.size * kArrival.icon_ratio);
  arrow_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  arrow_.VerticalAlignment(xaml::VerticalAlignment::Center);
  arrow_.IsTextScaleFactorEnabled(false);
  inner_.Child(arrow_);
  outer_.Child(inner_);
  surface_.Root().Children().Append(outer_);
  xaml::Hosting::ElementCompositionPreview::SetIsTranslationEnabled(outer_,
                                                                    true);
  visual_ = xaml::Hosting::ElementCompositionPreview::GetElementVisual(outer_);
  visual_.CenterPoint({kArrival.size / 2, kArrival.size / 2, 0});
  visual_.Opacity(0);
}

void DownloadArrival::Play(Rect client,
                           Point from,
                           Point to,
                           float scale,
                           xaml::ElementTheme theme,
                           Brushes& brushes,
                           const NativeMotion& motion,
                           Color accent) {
  if (client.empty() || !motion.Enabled(brushes.high_contrast()))
    return;
  batch_.Cancel();
  Ensure();
  outer_.Background(brushes.hover);
  inner_.Background(brushes.overlay);
  arrow_.Foreground(brushes.For(accent));

  const auto dx = to.x - from.x;
  const auto dy = to.y - from.y;
  const auto above = std::min(from.y, to.y) - client.y;
  const auto below = client.bottom() - std::max(from.y, to.y);
  const auto direction = below > above ? 1.0f : -1.0f;
  const auto height =
      direction *
      std::min({std::hypot(dx, dy) * kArrival.height_ratio, kArrival.max_height,
                std::max(above, below) * kArrival.clearance_ratio});
  const Point origin{from.x - client.x - kArrival.size / 2,
                     from.y - client.y - kArrival.size / 2};
  const auto compositor = visual_.Compositor();
  const auto linear = compositor.CreateLinearEasingFunction();
  const auto translation = compositor.CreateVector3KeyFrameAnimation();
  const auto sizing = compositor.CreateVector3KeyFrameAnimation();
  const auto opacity = compositor.CreateScalarKeyFrameAnimation();
  const auto rotation = compositor.CreateScalarKeyFrameAnimation();
  const auto duration = Ms(motion.Duration(kArrival.duration_ms));
  translation.Duration(duration);
  sizing.Duration(duration);
  opacity.Duration(duration);
  rotation.Duration(duration);
  float angle = 0;
  const auto steps = static_cast<int>(kArrival.steps);
  for (int step = 0; step <= steps; ++step) {
    const auto progress = static_cast<float>(step) / static_cast<float>(steps);
    const auto t = KeyframeTime(progress);
    const auto remaining = 1 - progress;
    const auto eased = progress < .5f ? 2 * progress * progress
                                      : 1 - 2 * remaining * remaining;
    const auto arc = 4 * eased * (1 - eased);
    const auto size =
        progress < .5f
            ? std::lerp(kArrival.scale_start, kArrival.scale_peak, 2 * progress)
            : std::lerp(kArrival.scale_peak, kArrival.scale_end,
                        2 * progress - 1);
    const auto alpha = progress < .3f ? .3f + progress * 2
                       : progress < .98f
                           ? std::min(1.0f, .9f + (progress - .3f) / 6)
                           : 10 * remaining;
    if (step) {
      const auto tangent = std::atan2(dy + 4 * height * (1 - 2 * eased), dx);
      angle = std::lerp(angle, tangent * 180 / std::numbers::pi_v<float>,
                        kArrival.rotation_follow);
    }
    translation.InsertKeyFrame(
        t, {origin.x + dx * eased, origin.y + dy * eased + height * arc, 0},
        linear);
    sizing.InsertKeyFrame(t, {size, size, 1}, linear);
    opacity.InsertKeyFrame(t, alpha, linear);
    rotation.InsertKeyFrame(t, angle, linear);
  }
  surface_.Show(client, scale, theme);
  batch_.Begin(compositor);
  visual_.StartAnimation(L"Translation", translation);
  visual_.StartAnimation(L"Scale", sizing);
  visual_.StartAnimation(L"Opacity", opacity);
  visual_.StartAnimation(L"RotationAngleInDegrees", rotation);
  batch_.End([this] { Stop(); });
}

void DownloadArrival::Stop() noexcept {
  batch_.Cancel();
  try {
    if (visual_) {
      visual_.StopAnimation(L"Translation");
      visual_.StopAnimation(L"Scale");
      visual_.StopAnimation(L"Opacity");
      visual_.StopAnimation(L"RotationAngleInDegrees");
      visual_.Opacity(0);
    }
  } catch (...) {
    // The compositor may have closed with the window.
  }
  surface_.Hide();
}
}  // namespace kr::win
