#pragma once

// The band's path is a Direct2D geometry handed to the compositor through a
// classic COM interface, which C++/WinRT can implement only when IUnknown is
// declared before its base header.
#include <unknwn.h>
#include <winrt/Microsoft.UI.Composition.h>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "native_motion.hpp"

namespace kr::win {
// The search bar's dictation light (dictation.voiceGlow tokens): seven colour
// lobes centred on the bottom edge, drawn as an inner light, the edge stroke
// with a hot core and a soft bloom, under a bell-shaped band with chromatic
// fringes that rides the glow's ceiling. Each recognised update pulses the
// level, which raises, widens and flows the glow; between words it settles to
// a slow breath. All motion runs on the compositor. Nothing is created until
// the first listening session, and once the light has faded out every
// animation stops and its tree is hidden.
class VoiceGlow {
 public:
  VoiceGlow() = default;
  ~VoiceGlow();
  VoiceGlow(const VoiceGlow&) = delete;
  VoiceGlow& operator=(const VoiceGlow&) = delete;
  // A non-hit-testable, left-to-right element covering the field.
  void Attach(const xaml::FrameworkElement& host) { host_ = host; }
  // Called on each command bar render; only changes touch the tree.
  void Render(bool listening,
              std::uint32_t voice_serial,
              float voice_level,
              bool dark,
              const NativeMotion& motion,
              bool high_contrast) noexcept;
  // The host's inner corner radius.
  void SetRadius(float radius) noexcept;
  // Hides at once, without the fade.
  void Stop() noexcept;

 private:
  enum class Role : std::uint8_t { kPlain, kBloom, kBand };
  struct Tint {
    winrt::Microsoft::UI::Composition::CompositionColorGradientStop stop{
        nullptr};
    std::uint8_t slot = 0;
    Role role = Role::kPlain;
    float alpha = 0;
  };
  void Ensure();
  void Palette(bool dark);
  void Show();
  void Pulse(float level);
  void FadeOut();
  void Rest() noexcept;
  void ApplyRadius();
  void ResetBatch() noexcept;

  xaml::FrameworkElement host_{nullptr};
  winrt::Microsoft::UI::Composition::Compositor compositor_{nullptr};
  winrt::Microsoft::UI::Composition::ContainerVisual root_{nullptr};
  winrt::Microsoft::UI::Composition::RectangleClip clip_{nullptr};
  winrt::Microsoft::UI::Composition::CompositionRoundedRectangleGeometry ring_{
      nullptr};
  winrt::Microsoft::UI::Composition::DropShadow halo_{nullptr};
  // Inputs (level, breath, clock, flow) and the theme's scalars.
  winrt::Microsoft::UI::Composition::CompositionPropertySet metrics_{nullptr};
  // Derived values in separate sets, so no expression reads its own target.
  winrt::Microsoft::UI::Composition::CompositionPropertySet frame_{nullptr};
  winrt::Microsoft::UI::Composition::CompositionPropertySet shape_{nullptr};
  std::vector<Tint> tints_;
  std::array<winrt::Microsoft::UI::Composition::CompositionColorGradientStop, 3>
      core_stops_{nullptr, nullptr, nullptr};
  winrt::Microsoft::UI::Composition::ScalarKeyFrameAnimation breathe_{nullptr};
  winrt::Microsoft::UI::Composition::ScalarKeyFrameAnimation clock_{nullptr};
  winrt::Microsoft::UI::Composition::ScalarKeyFrameAnimation phase_{nullptr};
  winrt::Microsoft::UI::Composition::ScalarKeyFrameAnimation level_{nullptr};
  winrt::Microsoft::UI::Composition::ScalarKeyFrameAnimation surge_{nullptr};
  winrt::Microsoft::UI::Composition::ScalarKeyFrameAnimation fade_in_{nullptr};
  winrt::Microsoft::UI::Composition::ScalarKeyFrameAnimation fade_out_{nullptr};
  winrt::Microsoft::UI::Composition::CompositionScopedBatch batch_{nullptr};
  winrt::event_token batch_token_{};
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  std::uint64_t generation_ = 0;
  std::uint32_t voice_serial_ = 0;
  float radius_ = 0;
  bool shown_ = false;    // the light is wanted
  bool running_ = false;  // looping animations run until the fade completes
  bool dark_ = true;
  bool painted_ = false;
};
}  // namespace kr::win
