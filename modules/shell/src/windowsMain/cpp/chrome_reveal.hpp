#pragma once

#include <functional>
#include <memory>

#include "native_motion.hpp"

namespace kr::win {
// A finite compositor transition followed by IslandHide's normal pointer exit.
class ChromeReveal {
 public:
  enum class Motion { kSidebar, kClip, kTopSlide };

  ~ChromeReveal();
  void Show(const xaml::UIElement& root,
            winrt::Windows::Foundation::Numerics::float3 hidden,
            bool animate,
            Motion motion,
            float collapsed_bottom_inset,
            float duration_scale,
            std::move_only_function<void()> complete = {});
  void Hide(bool animate, std::move_only_function<void()> complete);
  void FinishShowing();

 private:
  void Cancel();
  void AnimateWithCompletion(bool show,
                             std::move_only_function<void()> complete);
  void Animate(bool show);
  void Reset();
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  winrt::Microsoft::UI::Composition::Visual visual_{nullptr};
  winrt::Microsoft::UI::Composition::InsetClip clip_{nullptr};
  winrt::Microsoft::UI::Composition::CompositionScopedBatch batch_{nullptr};
  // Composition batches do not provide IWeakReferenceSource; auto_revoke is
  // therefore unavailable. Keep the source and its explicit token together.
  winrt::event_token completed_{};
  std::move_only_function<void()> complete_;
  winrt::Windows::Foundation::Numerics::float3 hidden_{};
  float collapsed_bottom_inset_ = 0;
  float duration_scale_ = 1;
  std::uint64_t generation_ = 0;
  bool visible_ = false, hiding_ = false, listening_ = false;
  Motion motion_ = Motion::kClip;
  bool animated_ = false;
};
}  // namespace kr::win
