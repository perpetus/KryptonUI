#pragma once

#include <winrt/Microsoft.UI.Composition.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "view_context.hpp"

namespace kr::win {

namespace composition = winrt::Microsoft::UI::Composition;

// Retained compositor visuals; navigation rules remain in commonMain.
class AddressProgress {
 public:
  AddressProgress(controls::Grid root, const NativeMotion& motion);
  ~AddressProgress();

  void Render(const ShellViewModel::LoadingProgressVm& vm,
              bool rtl,
              bool high_contrast,
              bool refresh_appearance);

  // Optional shiny-text sweep over the address text, driven by the line's
  // shimmer. The brushes are the theme's live text and muted brushes.
  void AttachText(controls::TextBlock text,
                  xaml::Media::SolidColorBrush text_brush,
                  xaml::Media::SolidColorBrush muted_brush);

 private:
  struct Completion {
    composition::CompositionScopedBatch batch{nullptr};
    winrt::event_token token{};
  };

  [[nodiscard]] bool Ensure() noexcept;
  void Initialize();
  void UpdateClip() noexcept;
  void Bind(const composition::CompositionObject& object,
            std::wstring_view property,
            std::wstring_view expression);
  void Palette(const ShellViewModel::LoadingProgressVm& vm, bool high_contrast);
  void InitializeStreak();
  void StreakPalette(Color primary);
  void StreakPulse(bool active);
  void StreakExit();
  void InitializeText();
  void PlaceText() noexcept;
  void TextPalette();
  void TextStart() noexcept;
  void TextFinish() noexcept;
  void TextStop() noexcept;
  void HideLine() noexcept;
  void AnimateProgress(float target);
  void Shimmer(bool active);
  void Fade(float opacity);
  void Finish();
  void Exit();
  static void ResetBatch(Completion& completion) noexcept;
  void Stop();
  void Hide() noexcept;

  controls::Grid root_;
  composition::Compositor compositor_{nullptr};
  composition::Visual host_{nullptr};
  composition::ContainerVisual visual_{nullptr}, fill_host_{nullptr};
  composition::RectangleClip clip_{nullptr};
  composition::SpriteVisual fallback_{nullptr}, fill_{nullptr},
      shimmer_{nullptr}, glow_{nullptr}, glow_shimmer_{nullptr};
  composition::CompositionPropertySet metrics_{nullptr};
  composition::CompositionColorBrush fallback_brush_{nullptr};
  composition::CompositionLinearGradientBrush fill_brush_{nullptr},
      shimmer_brush_{nullptr};
  composition::CompositionRadialGradientBrush radial_mask_{nullptr};
  std::array<composition::CompositionColorGradientStop, 2> fill_stops_{nullptr,
                                                                       nullptr};
  std::array<composition::CompositionColorGradientStop, 3> shimmer_stops_{
      nullptr, nullptr, nullptr};
  composition::ScalarKeyFrameAnimation progress_animation_{nullptr},
      fade_animation_{nullptr}, shimmer_animation_{nullptr};
  composition::CubicBezierEasingFunction progress_easing_{nullptr},
      fade_easing_{nullptr};
  Completion progress_completion_, fade_completion_;
  composition::ContainerVisual streak_{nullptr};
  composition::CompositionLinearGradientBrush streak_head_brush_{nullptr},
      streak_glow_brush_{nullptr};
  composition::CompositionRadialGradientBrush streak_spark_brush_{nullptr};
  std::vector<composition::CompositionColorGradientStop> streak_head_stops_,
      streak_glow_stops_, streak_spark_stops_;
  composition::ScalarKeyFrameAnimation streak_pulse_{nullptr},
      streak_exit_{nullptr};
  controls::TextBlock text_{nullptr};
  xaml::Media::SolidColorBrush text_brush_{nullptr}, muted_brush_{nullptr};
  composition::Visual text_host_{nullptr};
  composition::SpriteVisual text_shine_{nullptr};
  composition::CompositionLinearGradientBrush text_gradient_{nullptr};
  std::vector<composition::CompositionColorGradientStop> text_stops_;
  composition::ScalarKeyFrameAnimation text_sweep_{nullptr},
      text_last_pass_{nullptr};
  Completion text_completion_;
  std::chrono::steady_clock::time_point text_started_{};
  std::uint64_t text_generation_ = 0;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  xaml::FrameworkElement::SizeChanged_revoker clip_sized_, text_sized_;
  std::optional<LoadingProgressState> last_;
  Color primary_, secondary_, foreground_;
  std::uint64_t animation_generation_ = 0;
  float target_ = 0, pending_progress_ = 0;
  bool requested_ = false, visible_ = false, finishing_ = false, ended_ = false;
  bool animations_ = true, shimmering_ = false, progress_running_ = false;
  const NativeMotion& motion_;
  float duration_scale_ = 1.0f;
  bool rtl_ = false, contrast_ = false, palette_ready_ = false;
  bool gradients_available_ = false, initialized_ = false;
  bool text_available_ = false, text_shining_ = false, text_finishing_ = false;
  bool streak_available_ = false, streak_pulsing_ = false;
};

}  // namespace kr::win
