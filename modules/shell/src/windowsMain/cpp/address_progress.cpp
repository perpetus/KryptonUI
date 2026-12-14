#include "address_progress.hpp"

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <span>
#include <string>
#include <tuple>
#include <utility>

#include "krypton/ui/platform/platform.hpp"
#include "native_appearance.hpp"

namespace kr::win {
namespace hosting = xaml::Hosting;

namespace {
Color Opacity(Color color, float opacity) {
  return color.WithAlpha(static_cast<std::uint8_t>(
      std::lround(color.a() * std::clamp(opacity, 0.0f, 1.0f))));
}

}  // namespace

AddressProgress::AddressProgress(controls::Grid root,
                                 const NativeMotion& motion)
    : root_(std::move(root)), motion_(motion) {
  root_.IsHitTestVisible(false);
  root_.FlowDirection(xaml::FlowDirection::LeftToRight);
  root_.Visibility(xaml::Visibility::Collapsed);
  xaml::Automation::AutomationProperties::SetAccessibilityView(
      root_, xaml::Automation::Peers::AccessibilityView::Raw);
}

AddressProgress::~AddressProgress() {
  lifetime_.reset();
  clip_sized_.revoke();
  text_sized_.revoke();
  try {
    Stop();
    TextStop();
    if (visual_)
      hosting::ElementCompositionPreview::SetElementChildVisual(root_, nullptr);
    if (text_shine_)
      hosting::ElementCompositionPreview::SetElementChildVisual(text_, nullptr);
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kError,
                              "Address progress could not close");
  }
}

void AddressProgress::Bind(const composition::CompositionObject& object,
                           std::wstring_view property,
                           std::wstring_view expression) {
  auto animation =
      compositor_.CreateExpressionAnimation(winrt::hstring(expression));
  animation.SetReferenceParameter(L"m", metrics_);
  animation.SetReferenceParameter(L"host", host_);
  object.StartAnimation(winrt::hstring(property), animation);
}

bool AddressProgress::Ensure() noexcept {
  if (initialized_)
    return true;
  try {
    Initialize();
    initialized_ = true;
    return true;
  } catch (const winrt::hresult_error& error) {
    std::array<char, 96> message{};
    std::snprintf(message.data(), message.size(),
                  "Address progress setup failed: 0x%08X",
                  static_cast<unsigned int>(error.code().value));
    platform::WriteDefaultLog(LogLevel::kError, message.data());
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kError,
                              "Address progress setup failed");
  }
  palette_ready_ = false;
  clip_sized_.revoke();
  text_sized_.revoke();
  Hide();
  return false;
}

void AddressProgress::AttachText(controls::TextBlock text,
                                 xaml::Media::SolidColorBrush text_brush,
                                 xaml::Media::SolidColorBrush muted_brush) {
  text_ = std::move(text);
  text_brush_ = std::move(text_brush);
  muted_brush_ = std::move(muted_brush);
}

void AddressProgress::UpdateClip() noexcept {
  if (!clip_)
    return;
  try {
    const float width = std::max(0.0f, static_cast<float>(root_.ActualWidth()));
    const float height =
        std::max(0.0f, static_cast<float>(root_.ActualHeight()));
    const auto corner =
        static_cast<float>(ChromeRadius(root_, kTokens.radius.pill));
    const winrt::Windows::Foundation::Numerics::float2 radius{
        std::min(corner, width / 2), std::min(corner, height / 2)};
    clip_.Right(width);
    clip_.Bottom(height);
    clip_.TopLeftRadius(radius);
    clip_.TopRightRadius(radius);
    clip_.BottomLeftRadius(radius);
    clip_.BottomRightRadius(radius);
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kError,
                              "Address progress clip could not update");
  }
}

void AddressProgress::Initialize() {
  gradients_available_ = false;
  const auto& t = kTokens.loading_progress;
  host_ = hosting::ElementCompositionPreview::GetElementVisual(root_);
  compositor_ = host_.Compositor();
  metrics_ = compositor_.CreatePropertySet();
  metrics_.InsertScalar(L"Progress", 0);
  metrics_.InsertScalar(L"Shimmer", 0);
  metrics_.InsertScalar(
      L"Radius", static_cast<float>(ChromeRadius(root_, kTokens.radius.pill)));
  metrics_.InsertScalar(L"Bar", t.bar_height);
  metrics_.InsertScalar(L"WaveStart", t.wave_start);
  metrics_.InsertScalar(L"WaveEnd", t.wave_end);
  metrics_.InsertScalar(L"WaveWidth", t.wave_width);
  metrics_.InsertScalar(L"FrontRadiusX", t.highlight_radius_x);
  metrics_.InsertScalar(L"FrontRadiusY", t.highlight_radius_y);

  visual_ = compositor_.CreateContainerVisual();
  visual_.RelativeSizeAdjustment({1, 1});
  visual_.Opacity(0);
  Bind(visual_, L"CenterPoint", L"Vector3(host.Size.X / 2, 0, 0)");
  clip_ = compositor_.CreateRectangleClip();
  clip_.Left(0);
  clip_.Top(0);
  UpdateClip();
  visual_.Clip(clip_);
  const std::weak_ptr<int> weak = lifetime_;
  clip_sized_ = root_.SizeChanged(winrt::auto_revoke,
                                  [this, weak](auto&&, auto&&) noexcept {
                                    if (weak.expired())
                                      return;
                                    UpdateClip();
                                    PlaceText();
                                  });

  fill_host_ = compositor_.CreateContainerVisual();
  Bind(fill_host_, L"Size",
       L"Vector2(Max(0, host.Size.X * Clamp(m.Progress, 0, 1)), "
       L"Min(host.Size.Y, m.Bar))");
  Bind(fill_host_, L"Offset", L"Vector3(0, Max(0, host.Size.Y - m.Bar), 0)");
  fill_host_.Clip(compositor_.CreateInsetClip());

  fallback_brush_ = compositor_.CreateColorBrush();
  fallback_ = compositor_.CreateSpriteVisual();
  fallback_.Brush(fallback_brush_);
  fallback_.RelativeSizeAdjustment({1, 1});
  fallback_.Opacity(t.line_opacity);
  fill_host_.Children().InsertAtTop(fallback_);

  try {
    fill_brush_ = compositor_.CreateLinearGradientBrush();
    fill_brush_.MappingMode(composition::CompositionMappingMode::Absolute);
    Bind(fill_brush_, L"StartPoint", L"Vector2(0, host.Size.Y)");
    Bind(fill_brush_, L"EndPoint",
         L"Vector2(Max(m.Bar, host.Size.X * Clamp(m.Progress, 0, 1)), "
         L"host.Size.Y)");
    for (auto& stop : fill_stops_) {
      stop = compositor_.CreateColorGradientStop();
      fill_brush_.ColorStops().Append(stop);
    }
    fill_stops_[1].Offset(1);

    shimmer_brush_ = compositor_.CreateLinearGradientBrush();
    shimmer_brush_.MappingMode(composition::CompositionMappingMode::Relative);
    for (std::size_t i = 0; i < shimmer_stops_.size(); ++i) {
      shimmer_stops_[i] = compositor_.CreateColorGradientStop();
      shimmer_stops_[i].Offset(t.wave_gradient_positions[i]);
      shimmer_brush_.ColorStops().Append(shimmer_stops_[i]);
    }
    Bind(shimmer_brush_, L"StartPoint",
         L"Vector2(m.WaveStart + (m.WaveEnd - m.WaveStart) * m.Shimmer, 0.5)");
    Bind(shimmer_brush_, L"EndPoint",
         L"Vector2(m.WaveStart + (m.WaveEnd - m.WaveStart) * m.Shimmer + "
         L"m.WaveWidth, 0.5)");

    // One recovered radial falloff shapes both full-capsule light layers.
    radial_mask_ = compositor_.CreateRadialGradientBrush();
    radial_mask_.MappingMode(composition::CompositionMappingMode::Absolute);
    for (std::size_t i = 0; i < t.mask_gradient_positions.size(); ++i)
      radial_mask_.ColorStops().Append(compositor_.CreateColorGradientStop(
          t.mask_gradient_positions[i],
          NativeColor(
              Opacity(Color{t.mask_color}, t.mask_gradient_opacity[i]))));
    Bind(radial_mask_, L"EllipseCenter",
         L"Vector2(host.Size.X * Clamp(m.Progress, 0, 1), host.Size.Y)");
    Bind(radial_mask_, L"EllipseRadius",
         L"Vector2(Max(host.Size.X * Clamp(m.Progress, 0, 1) * m.FrontRadiusX, "
         L"host.Size.Y * m.FrontRadiusY), Max(m.Bar, host.Size.Y))");
    radial_mask_.GradientOriginOffset({0, 0});

    const auto glow_brush = compositor_.CreateMaskBrush();
    glow_brush.Source(fill_brush_);
    glow_brush.Mask(radial_mask_);
    glow_ = compositor_.CreateSpriteVisual();
    glow_.RelativeSizeAdjustment({1, 1});
    glow_.Brush(glow_brush);

    const auto glow_shimmer_brush = compositor_.CreateMaskBrush();
    glow_shimmer_brush.Source(shimmer_brush_);
    glow_shimmer_brush.Mask(radial_mask_);
    glow_shimmer_ = compositor_.CreateSpriteVisual();
    glow_shimmer_.RelativeSizeAdjustment({1, 1});
    glow_shimmer_.Brush(glow_shimmer_brush);

    fill_ = compositor_.CreateSpriteVisual();
    fill_.RelativeSizeAdjustment({1, 1});
    fill_.Brush(fill_brush_);
    fill_.Opacity(t.line_opacity);
    shimmer_ = compositor_.CreateSpriteVisual();
    shimmer_.RelativeSizeAdjustment({1, 1});
    shimmer_.Brush(shimmer_brush_);
    shimmer_.Opacity(t.line_opacity);
    for (const auto& part : {glow_, glow_shimmer_, fill_, shimmer_})
      part.IsHitTestVisible(false);

    // The soft light is clipped only by the outer capsule. Only the edge
    // copies have progress-width bounds; a second progress clip cuts the glow.
    visual_.Children().InsertAtTop(glow_);
    visual_.Children().InsertAtTop(glow_shimmer_);
    fill_host_.Children().InsertAtTop(fill_);
    fill_host_.Children().InsertAtTop(shimmer_);
    gradients_available_ = true;
  } catch (...) {
    for (const auto& part : {glow_, glow_shimmer_, fill_, shimmer_})
      if (part)
        part.IsVisible(false);
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Address loading uses the solid accent fallback");
  }
  visual_.Children().InsertAtTop(fill_host_);

  const auto& progress = t.progress_bezier;
  progress_easing_ = compositor_.CreateCubicBezierEasingFunction(
      {progress[0], progress[1]}, {progress[2], progress[3]});
  const auto& fade = t.fade_bezier;
  fade_easing_ = compositor_.CreateCubicBezierEasingFunction(
      {fade[0], fade[1]}, {fade[2], fade[3]});
  progress_animation_ = compositor_.CreateScalarKeyFrameAnimation();
  progress_animation_.InsertExpressionKeyFrame(0, L"this.StartingValue");
  progress_animation_.InsertKeyFrame(1, 1, progress_easing_);
  progress_animation_.Duration(Ms(motion_.Duration(t.progress_duration_ms)));
  progress_animation_.StopBehavior(
      composition::AnimationStopBehavior::SetToFinalValue);
  fade_animation_ = compositor_.CreateScalarKeyFrameAnimation();
  fade_animation_.InsertExpressionKeyFrame(0, L"this.StartingValue");
  fade_animation_.InsertKeyFrame(1, 1, fade_easing_);
  fade_animation_.Duration(Ms(motion_.Duration(t.fade_duration_ms)));
  fade_animation_.StopBehavior(
      composition::AnimationStopBehavior::SetToFinalValue);
  shimmer_animation_ = compositor_.CreateScalarKeyFrameAnimation();
  shimmer_animation_.InsertKeyFrame(0, 0);
  shimmer_animation_.InsertKeyFrame(1, 1,
                                    compositor_.CreateLinearEasingFunction());
  shimmer_animation_.Duration(Ms(motion_.Duration(t.shimmer_duration_ms)));
  shimmer_animation_.IterationBehavior(
      composition::AnimationIterationBehavior::Forever);
  hosting::ElementCompositionPreview::SetElementChildVisual(root_, visual_);
  if (gradients_available_ && t.streak.enabled) {
    try {
      InitializeStreak();
      streak_available_ = true;
    } catch (...) {
      if (streak_)
        streak_.IsVisible(false);
      platform::WriteDefaultLog(LogLevel::kWarning,
                                "Address loading streak is unavailable");
    }
  }
  if (text_ && gradients_available_ && t.text_shimmer.enabled) {
    try {
      InitializeText();
      text_available_ = true;
    } catch (...) {
      text_sized_.revoke();
      if (text_shine_)
        text_shine_.IsVisible(false);
      platform::WriteDefaultLog(LogLevel::kWarning,
                                "Address text shimmer is unavailable");
    }
  }
}

// A comet head rides the progress front along the bottom edge: a long
// gradient ending in a shine tip, a thinner shine strip, a soft glow and a
// spark, pulsing while the page loads. On completion the head shoots past the
// end. It lives in the line's container, so the capsule clip and the RTL
// mirror apply. Positions and opacities are expressions; nothing runs per
// frame on the UI thread.
void AddressProgress::InitializeStreak() {
  const auto& s = kTokens.loading_progress.streak;
  const float spark = s.spark_radius + s.spark_spread;
  metrics_.InsertScalar(L"Pulse", s.resting_pulse);
  metrics_.InsertScalar(L"StreakExit", 0);
  metrics_.InsertScalar(L"StreakHead", s.head_width);
  metrics_.InsertScalar(L"StreakOutset", s.exit_outset);
  metrics_.InsertScalar(L"StreakBar", s.bar_height);
  metrics_.InsertScalar(L"GlowExtent", s.glow_extent);
  metrics_.InsertScalar(L"GlowPeak", s.glow_peak);
  metrics_.InsertScalar(L"SparkRadius", spark);
  metrics_.InsertScalar(L"HeadMin", s.head_min_opacity);
  metrics_.InsertScalar(L"HeadMax", s.head_max_opacity);
  metrics_.InsertScalar(L"GlowMin", s.glow_min_opacity);
  metrics_.InsertScalar(L"GlowMax", s.glow_max_opacity);

  streak_ = compositor_.CreateContainerVisual();
  streak_.RelativeSizeAdjustment({1, 1});
  streak_.IsHitTestVisible(false);

  const auto horizontal =
      [&](std::vector<composition::CompositionColorGradientStop>& stops,
          std::span<const float> positions) {
        auto brush = compositor_.CreateLinearGradientBrush();
        brush.MappingMode(composition::CompositionMappingMode::Relative);
        brush.StartPoint({0, 0.5f});
        brush.EndPoint({1, 0.5f});
        stops.clear();
        stops.reserve(positions.size());
        for (const float position : positions) {
          auto stop = compositor_.CreateColorGradientStop();
          stop.Offset(position);
          brush.ColorStops().Append(stop);
          stops.push_back(std::move(stop));
        }
        return brush;
      };
  streak_head_brush_ = horizontal(streak_head_stops_, s.gradient_positions);
  // The glow sprite extends past the head so its bright end can soften.
  std::array<float, std::tuple_size_v<decltype(s.gradient_positions)> + 1>
      glow_positions{};
  const float glow_width = s.head_width + s.glow_overshoot;
  for (std::size_t i = 0; i < s.gradient_positions.size(); ++i)
    glow_positions[i] = s.gradient_positions[i] * s.head_width / glow_width;
  glow_positions.back() = 1;
  streak_glow_brush_ = horizontal(streak_glow_stops_, glow_positions);

  const auto falloff = compositor_.CreateLinearGradientBrush();
  falloff.MappingMode(composition::CompositionMappingMode::Relative);
  falloff.StartPoint({0.5f, 1});
  falloff.EndPoint({0.5f, 0});
  for (std::size_t i = 0; i < s.glow_mask_positions.size(); ++i)
    falloff.ColorStops().Append(compositor_.CreateColorGradientStop(
        s.glow_mask_positions[i],
        NativeColor(Opacity(Color{0xFF000000u}, s.glow_mask_opacity[i]))));
  const auto glow_brush = compositor_.CreateMaskBrush();
  glow_brush.Source(streak_glow_brush_);
  glow_brush.Mask(falloff);

  streak_spark_brush_ = compositor_.CreateRadialGradientBrush();
  streak_spark_brush_.MappingMode(
      composition::CompositionMappingMode::Relative);
  streak_spark_brush_.EllipseCenter({0.5f, 0.5f});
  streak_spark_brush_.EllipseRadius({0.5f, 0.5f});
  streak_spark_stops_.clear();
  for (const float position : s.spark_positions) {
    auto stop = compositor_.CreateColorGradientStop();
    stop.Offset(position);
    streak_spark_brush_.ColorStops().Append(stop);
    streak_spark_stops_.push_back(std::move(stop));
  }

  const std::wstring head =
      L"(host.Size.X * Clamp(m.Progress, 0, 1) + "
      L"m.StreakExit * (m.StreakHead + m.StreakOutset))";
  const std::wstring head_opacity =
      L"m.HeadMin + (m.HeadMax - m.HeadMin) * m.Pulse";
  const std::wstring glow_opacity =
      L"m.GlowMin + (m.GlowMax - m.GlowMin) * m.Pulse";
  const auto sprite = [&](const composition::CompositionBrush& brush,
                          float width, float height) {
    auto visual = compositor_.CreateSpriteVisual();
    visual.Brush(brush);
    visual.Size({width, height});
    visual.IsHitTestVisible(false);
    streak_.Children().InsertAtTop(visual);
    return visual;
  };
  const auto glow = sprite(glow_brush, glow_width, s.glow_extent);
  Bind(glow, L"Offset",
       L"Vector3(" + head + L" - m.StreakHead, host.Size.Y - m.GlowExtent, 0)");
  Bind(glow, L"Opacity", L"(" + glow_opacity + L") * m.GlowPeak");
  const auto spark_visual = sprite(streak_spark_brush_, 2 * spark, 2 * spark);
  Bind(spark_visual, L"Offset",
       L"Vector3(" + head +
           L" - m.SparkRadius, host.Size.Y - m.StreakBar / 2 - m.SparkRadius, "
           L"0)");
  Bind(spark_visual, L"Opacity", glow_opacity);
  for (const float height : {s.bar_height, s.shine_height}) {
    const auto line = sprite(streak_head_brush_, s.head_width, height);
    Bind(
        line, L"Offset",
        L"Vector3(" + head + L" - m.StreakHead, host.Size.Y - m.StreakBar, 0)");
    Bind(line, L"Opacity", head_opacity);
  }

  const auto& pulse = s.pulse_bezier;
  const auto pulse_easing = compositor_.CreateCubicBezierEasingFunction(
      {pulse[0], pulse[1]}, {pulse[2], pulse[3]});
  streak_pulse_ = compositor_.CreateScalarKeyFrameAnimation();
  streak_pulse_.InsertKeyFrame(0, 0);
  streak_pulse_.InsertKeyFrame(0.5f, 1, pulse_easing);
  streak_pulse_.InsertKeyFrame(1, 0, pulse_easing);
  streak_pulse_.Duration(Ms(motion_.Duration(2 * s.pulse_duration_ms)));
  streak_pulse_.IterationBehavior(
      composition::AnimationIterationBehavior::Forever);
  const auto& exit = s.exit_bezier;
  streak_exit_ = compositor_.CreateScalarKeyFrameAnimation();
  streak_exit_.InsertKeyFrame(0, 0);
  streak_exit_.InsertKeyFrame(1, 1,
                              compositor_.CreateCubicBezierEasingFunction(
                                  {exit[0], exit[1]}, {exit[2], exit[3]}));
  streak_exit_.Duration(Ms(motion_.Duration(s.exit_duration_ms)));
  streak_exit_.StopBehavior(
      composition::AnimationStopBehavior::SetToFinalValue);
  visual_.Children().InsertAtTop(streak_);
}

void AddressProgress::StreakPalette(Color primary) {
  if (!streak_available_)
    return;
  const auto& s = kTokens.loading_progress.streak;
  const Color shine =
      Mix(primary, Color{0xFFFFFFFFu}, s.shine_white_mix).WithAlpha(255);
  for (std::size_t i = 0; i < streak_head_stops_.size(); ++i)
    streak_head_stops_[i].Color(NativeColor(
        Opacity(i + 1 == streak_head_stops_.size() ? shine : primary,
                s.head_opacity[i])));
  for (std::size_t i = 0; i < streak_glow_stops_.size(); ++i)
    streak_glow_stops_[i].Color(NativeColor(Opacity(
        primary, i < s.glow_opacity.size() ? s.glow_opacity[i] : 0.0f)));
  for (std::size_t i = 0; i < streak_spark_stops_.size(); ++i)
    streak_spark_stops_[i].Color(
        NativeColor(Opacity(shine, s.spark_opacity[i])));
}

void AddressProgress::StreakPulse(bool active) {
  active = active && streak_available_ && animations_;
  if (streak_pulsing_ == active)
    return;
  streak_pulsing_ = active;
  if (active) {
    metrics_.StartAnimation(L"Pulse", streak_pulse_);
  } else {
    metrics_.StopAnimation(L"Pulse");
    metrics_.InsertScalar(L"Pulse",
                          kTokens.loading_progress.streak.resting_pulse);
  }
}

void AddressProgress::StreakExit() {
  if (!streak_available_ || !animations_)
    return;
  StreakPulse(false);
  metrics_.StartAnimation(L"StreakExit", streak_exit_);
}

// The text's own alpha mask shapes a band of the full text color over the
// muted text. The band's sweep starts together with the line's Shimmer and
// uses the same geometry and period, mapped into the text's coordinates, so
// both sweeps stay one light. Everything runs on the compositor; layout only
// refreshes the text's offset in the address field.
void AddressProgress::InitializeText() {
  const auto& t = kTokens.loading_progress;
  const auto& s = t.text_shimmer;
  constexpr float kDegrees = 3.14159265358979f / 180.0f;
  // CSS angle: 90 degrees is an upright band moving along x.
  const float dx = std::max(0.2f, std::sin(s.angle * kDegrees));
  const float dy = -std::cos(s.angle * kDegrees);
  metrics_.InsertScalar(L"TextSweep", 0);
  metrics_.InsertScalar(L"HostWidth", 0);
  metrics_.InsertScalar(L"TextLeft", 0);
  metrics_.InsertScalar(L"TextDx", dx);
  metrics_.InsertScalar(L"TextDy", dy);
  const auto linear = compositor_.CreateLinearEasingFunction();
  text_sweep_ = compositor_.CreateScalarKeyFrameAnimation();
  text_sweep_.InsertKeyFrame(0, 0);
  text_sweep_.InsertKeyFrame(1, 1, linear);
  text_sweep_.Duration(Ms(motion_.Duration(t.shimmer_duration_ms)));
  text_sweep_.IterationBehavior(
      composition::AnimationIterationBehavior::Forever);
  // Completes the pass in progress at the same speed once the page loads.
  text_last_pass_ = compositor_.CreateScalarKeyFrameAnimation();
  text_last_pass_.InsertExpressionKeyFrame(0, L"this.StartingValue");
  text_last_pass_.InsertKeyFrame(1, 1, linear);
  text_last_pass_.StopBehavior(
      composition::AnimationStopBehavior::SetToFinalValue);
  text_host_ = hosting::ElementCompositionPreview::GetElementVisual(text_);

  text_gradient_ = compositor_.CreateLinearGradientBrush();
  text_gradient_.MappingMode(composition::CompositionMappingMode::Absolute);
  text_stops_.clear();
  text_stops_.reserve(s.gradient_positions.size());
  for (const float position : s.gradient_positions) {
    auto stop = compositor_.CreateColorGradientStop();
    stop.Offset(position);
    text_gradient_.ColorStops().Append(stop);
    text_stops_.push_back(std::move(stop));
  }
  const auto bind = [&](const composition::CompositionObject& object,
                        std::wstring_view property,
                        std::wstring_view expression) {
    auto animation =
        compositor_.CreateExpressionAnimation(winrt::hstring(expression));
    animation.SetReferenceParameter(L"m", metrics_);
    animation.SetReferenceParameter(L"text", text_host_);
    object.StartAnimation(winrt::hstring(property), animation);
  };
  // Along the text's center line the band covers the same x range as the
  // line's highlight; the tilt only leans it. HostWidth comes from layout, so
  // the last pass keeps its geometry after the line's layer collapses.
  bind(text_gradient_, L"StartPoint",
       L"Vector2(m.HostWidth * (m.WaveStart + (m.WaveEnd - m.WaveStart) * "
       L"m.TextSweep) - m.TextLeft, text.Size.Y / 2)");
  bind(text_gradient_, L"EndPoint",
       L"Vector2(m.HostWidth * (m.WaveStart + (m.WaveEnd - m.WaveStart) * "
       L"m.TextSweep + m.WaveWidth * m.TextDx * m.TextDx) - m.TextLeft, "
       L"text.Size.Y / 2 + m.HostWidth * m.WaveWidth * m.TextDx * m.TextDy)");

  const auto mask = compositor_.CreateMaskBrush();
  mask.Source(text_gradient_);
  mask.Mask(text_.GetAlphaMask());
  text_shine_ = compositor_.CreateSpriteVisual();
  text_shine_.RelativeSizeAdjustment({1, 1});
  text_shine_.Brush(mask);
  text_shine_.IsHitTestVisible(false);
  text_shine_.IsVisible(false);
  hosting::ElementCompositionPreview::SetElementChildVisual(text_, text_shine_);

  const std::weak_ptr<int> weak = lifetime_;
  text_sized_ = text_.SizeChanged(winrt::auto_revoke,
                                  [this, weak](auto&&, auto&&) noexcept {
                                    if (!weak.expired())
                                      PlaceText();
                                  });
  PlaceText();
}

void AddressProgress::PlaceText() noexcept {
  if (!text_host_)
    return;
  try {
    // The line's layer fills the address field and collapses when idle, so
    // measure against the field itself. Its coordinates follow the shell's
    // direction like the text's, which matches the line's mirrored Scale in
    // RTL; a differently mirrored text is expressed from the far edge.
    const auto field = root_.Parent().try_as<xaml::FrameworkElement>();
    if (!field)
      return;
    const float width = static_cast<float>(field.ActualWidth());
    const auto transform = text_.TransformToVisual(field);
    const auto origin = transform.TransformPoint({0, 0});
    const auto step = transform.TransformPoint({1, 0});
    const float left = step.X < origin.X ? width - origin.X : origin.X;
    metrics_.InsertScalar(L"HostWidth", width);
    metrics_.InsertScalar(L"TextLeft", left);
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Address text shimmer could not be placed");
  }
}

void AddressProgress::TextPalette() {
  if (!text_available_)
    return;
  const auto& s = kTokens.loading_progress.text_shimmer;
  const auto native = text_brush_.Color();
  // Opaque text color: the glyph mask already carries the muted alpha.
  const Color text = Color::FromArgb(255, native.R, native.G, native.B);
  for (std::size_t i = 0; i < text_stops_.size(); ++i)
    text_stops_[i].Color(
        NativeColor(Opacity(text, s.gradient_opacity[i] * s.band_opacity)));
}

// The muted base is what makes the band read as light; it is set and
// restored once per load, never per frame.
void AddressProgress::TextStart() noexcept {
  if (!text_available_ || !shimmering_ || (text_shining_ && !text_finishing_))
    return;
  TextStop();
  try {
    text_.Foreground(muted_brush_);
    text_shine_.IsVisible(true);
    metrics_.StartAnimation(L"TextSweep", text_sweep_);
    text_started_ = std::chrono::steady_clock::now();
    text_shining_ = true;
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Address text shimmer could not start");
    TextStop();
  }
}

// Loading has finished: finish the pass in progress, then restore the text,
// so even a fast load shows one complete sweep.
void AddressProgress::TextFinish() noexcept {
  if (!text_shining_ || text_finishing_)
    return;
  try {
    const float period =
        motion_.Duration(kTokens.loading_progress.shimmer_duration_ms);
    const float elapsed = std::chrono::duration<float, std::milli>(
                              std::chrono::steady_clock::now() - text_started_)
                              .count();
    const float remaining =
        std::max(1.0f, period - std::fmod(std::max(0.0f, elapsed), period));
    const auto generation = ++text_generation_;
    const std::weak_ptr<int> weak = lifetime_;
    ResetBatch(text_completion_);
    text_completion_.batch = compositor_.CreateScopedBatch(
        composition::CompositionBatchTypes::Animation);
    text_completion_.token = text_completion_.batch.Completed(
        [this, weak, generation](auto&&, auto&&) noexcept {
          if (!weak.expired() && generation == text_generation_)
            TextStop();
        });
    text_last_pass_.Duration(Ms(remaining));
    metrics_.StartAnimation(L"TextSweep", text_last_pass_);
    text_completion_.batch.End();
    text_finishing_ = true;
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Address text shimmer could not finish");
    TextStop();
  }
}

void AddressProgress::TextStop() noexcept {
  ++text_generation_;
  ResetBatch(text_completion_);
  if (!text_shining_)
    return;
  text_shining_ = false;
  text_finishing_ = false;
  try {
    metrics_.StopAnimation(L"TextSweep");
    text_shine_.IsVisible(false);
    text_.Foreground(text_brush_);
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Address text shimmer could not stop");
  }
}

void AddressProgress::Palette(const ShellViewModel::LoadingProgressVm& vm,
                              bool high_contrast) {
  const auto& t = kTokens.loading_progress;
  const winrt::Windows::UI::ViewManagement::UISettings settings;
  const auto accent = settings.GetColorValue(
      winrt::Windows::UI::ViewManagement::UIColorType::Accent);
  Color primary = vm.primary;
  if (high_contrast || !primary.a())
    primary = Color::FromArgb(accent.A, accent.R, accent.G, accent.B);
  primary = primary.WithAlpha(255);
  fallback_brush_.Color(NativeColor(primary));
  fallback_.Opacity(high_contrast ? 1.0f : t.line_opacity);
  const bool gradient = gradients_available_ && !high_contrast;
  fallback_.IsVisible(!gradient);
  if (gradients_available_) {
    fill_.IsVisible(gradient);
    shimmer_.IsVisible(gradient && animations_);
    glow_.IsVisible(gradient);
    glow_shimmer_.IsVisible(gradient && animations_);
    if (streak_)
      streak_.IsVisible(gradient && streak_available_);
    const Color foreground = vm.foreground.a() ? vm.foreground : primary;
    const Color secondary = vm.secondary.a()
                                ? vm.secondary.WithAlpha(255)
                                : Mix(primary, foreground, t.secondary_mix);
    auto leading = compositor_.CreateExpressionAnimation(
        L"ColorLerp(primary, secondary, Clamp(m.Progress, 0, 1))");
    leading.SetColorParameter(L"primary", NativeColor(primary));
    leading.SetColorParameter(L"secondary", NativeColor(secondary));
    leading.SetReferenceParameter(L"m", metrics_);
    fill_stops_[0].StartAnimation(L"Color", leading);
    fill_stops_[1].Color(NativeColor(primary));
    for (std::size_t i = 0; i < shimmer_stops_.size(); ++i)
      shimmer_stops_[i].Color(
          NativeColor(Opacity(foreground, t.wave_gradient_opacity[i])));
    TextPalette();
    StreakPalette(primary);
  }
  if (!animations_) {
    Stop();
    TextStop();
    visual_.Opacity(1);
  }
  primary_ = vm.primary;
  secondary_ = vm.secondary;
  foreground_ = vm.foreground;
  palette_ready_ = true;
}

void AddressProgress::ResetBatch(Completion& completion) noexcept {
  if (const auto batch = std::exchange(completion.batch, nullptr)) {
    try {
      batch.Completed(std::exchange(completion.token, {}));
    } catch (...) {
      platform::WriteDefaultLog(LogLevel::kWarning,
                                "Address loading completion could not detach");
    }
  }
}

void AddressProgress::AnimateProgress(float target) {
  pending_progress_ = std::max(pending_progress_, target);
  if (!animations_) {
    target_ = pending_progress_;
    metrics_.InsertScalar(L"Progress", target_);
    return;
  }
  // One in-flight transition and one latest target, never a backlog of steps.
  if (progress_running_ || pending_progress_ <= target_)
    return;
  target_ = pending_progress_;
  progress_running_ = true;
  const auto generation = animation_generation_;
  const std::weak_ptr<int> weak = lifetime_;
  ResetBatch(progress_completion_);
  progress_completion_.batch = compositor_.CreateScopedBatch(
      composition::CompositionBatchTypes::Animation);
  progress_completion_.token = progress_completion_.batch.Completed(
      [this, weak, generation](auto&&, auto&&) {
        if (weak.expired() || generation != animation_generation_)
          return;
        try {
          ResetBatch(progress_completion_);
          progress_running_ = false;
          if (pending_progress_ > target_)
            AnimateProgress(pending_progress_);
          else if (finishing_)
            Exit();
        } catch (...) {
          Hide();
          platform::WriteDefaultLog(
              LogLevel::kError, "Address loading progress could not finish");
        }
      });
  progress_animation_.InsertKeyFrame(1, target_, progress_easing_);
  metrics_.StartAnimation(L"Progress", progress_animation_);
  progress_completion_.batch.End();
}

void AddressProgress::Shimmer(bool active) {
  active = active && animations_ && gradients_available_;
  if (shimmering_ == active)
    return;
  shimmering_ = active;
  if (active) {
    metrics_.StartAnimation(L"Shimmer", shimmer_animation_);
  } else {
    metrics_.StopAnimation(L"Shimmer");
  }
}

void AddressProgress::Fade(float opacity) {
  if (!animations_) {
    visual_.StopAnimation(L"Opacity");
    visual_.Opacity(opacity);
    return;
  }
  fade_animation_.InsertKeyFrame(1, opacity, fade_easing_);
  visual_.StartAnimation(L"Opacity", fade_animation_);
}

void AddressProgress::Stop() {
  ++animation_generation_;
  ResetBatch(progress_completion_);
  ResetBatch(fade_completion_);
  if (!metrics_)
    return;
  metrics_.StopAnimation(L"Progress");
  if (visual_)
    visual_.StopAnimation(L"Opacity");
  Shimmer(false);
  if (streak_available_) {
    StreakPulse(false);
    metrics_.StopAnimation(L"StreakExit");
    metrics_.InsertScalar(L"StreakExit", 0);
  }
  progress_running_ = false;
  finishing_ = false;
}

void AddressProgress::Hide() noexcept {
  TextStop();
  HideLine();
}

// Ends only the line; a text pass in progress completes on its own.
void AddressProgress::HideLine() noexcept {
  try {
    Stop();
    root_.Visibility(xaml::Visibility::Collapsed);
    visible_ = false;
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kError,
                              "Address loading could not reset");
  }
}

void AddressProgress::Finish() {
  // The text finishes its pass in progress; the line keeps its own finishing
  // sweep and fade.
  TextFinish();
  finishing_ = true;
  AnimateProgress(1);
  if (!progress_running_)
    Exit();
}

void AddressProgress::Exit() {
  ResetBatch(fade_completion_);
  const auto generation = animation_generation_;
  const std::weak_ptr<int> weak = lifetime_;
  fade_completion_.batch = compositor_.CreateScopedBatch(
      composition::CompositionBatchTypes::Animation);
  fade_completion_.token = fade_completion_.batch.Completed(
      [this, weak, generation](auto&&, auto&&) {
        if (weak.expired() || generation != animation_generation_)
          return;
        try {
          HideLine();
          ended_ = true;
        } catch (...) {
          platform::WriteDefaultLog(LogLevel::kError,
                                    "Address loading could not hide");
        }
      });
  // The streak's head shoots past the end while the line fades.
  StreakExit();
  Fade(0);
  fade_completion_.batch.End();
}

void AddressProgress::Render(const ShellViewModel::LoadingProgressVm& vm,
                             bool rtl,
                             bool high_contrast,
                             bool refresh) {
  const bool enabled = motion_.Enabled(high_contrast);
  const auto scale = motion_.Duration(1.0f);
  const bool policy_changed =
      enabled != animations_ || scale != duration_scale_;
  animations_ = enabled;
  duration_scale_ = scale;
  if (policy_changed && visual_)
    Stop();
  if (policy_changed || refresh || contrast_ != high_contrast ||
      primary_ != vm.primary || secondary_ != vm.secondary ||
      foreground_ != vm.foreground)
    palette_ready_ = false;
  if (last_ && *last_ == vm.state && requested_ == vm.visible && rtl_ == rtl &&
      contrast_ == high_contrast && palette_ready_)
    return;
  const bool new_session = !last_ || last_->tab != vm.state.tab ||
                           last_->session != vm.state.session;
  const bool palette_changed = !palette_ready_ || new_session || !visible_;
  last_ = vm.state;
  requested_ = vm.visible;
  rtl_ = rtl;
  contrast_ = high_contrast;
  if (new_session) {
    Hide();
    ended_ = false;
  }
  if (!vm.visible || vm.state.phase == LoadPhase::kIdle) {
    Hide();
    ended_ = vm.state.phase == LoadPhase::kComplete;
    return;
  }
  if (vm.state.phase == LoadPhase::kComplete && (ended_ || !visible_)) {
    ended_ = true;
    return;
  }
  if (!Ensure())
    return;
  if (palette_changed)
    Palette(vm, high_contrast);
  if (policy_changed || refresh)
    UpdateClip();
  if (policy_changed) {
    const auto& t = kTokens.loading_progress;
    progress_animation_.Duration(Ms(motion_.Duration(t.progress_duration_ms)));
    fade_animation_.Duration(Ms(motion_.Duration(t.fade_duration_ms)));
    shimmer_animation_.Duration(Ms(motion_.Duration(t.shimmer_duration_ms)));
    if (text_sweep_)
      text_sweep_.Duration(Ms(motion_.Duration(t.shimmer_duration_ms)));
  }
  visual_.Scale({rtl ? -1.0f : 1.0f, 1, 1});
  if (vm.state.phase == LoadPhase::kLoading) {
    if (!visible_ || new_session || finishing_) {
      Stop();
      // Restart in phase with the line's Shimmer.
      TextStop();
      target_ = pending_progress_ = new_session ? 0 : vm.state.progress;
      metrics_.InsertScalar(L"Progress", target_);
      visual_.Opacity(0);
      root_.Visibility(xaml::Visibility::Visible);
      visible_ = true;
      ended_ = false;
      Fade(1);
    }
    AnimateProgress(vm.state.progress);
    Shimmer(true);
    StreakPulse(true);
    TextStart();
  } else if (!animations_) {
    Hide();
    ended_ = true;
  } else if (!finishing_) {
    Finish();
  }
}

}  // namespace kr::win
