#include "chrome_reveal.hpp"

#include <winrt/Microsoft.UI.Xaml.Hosting.h>

#include <format>

namespace kr::win {
namespace composition = winrt::Microsoft::UI::Composition;
ChromeReveal::~ChromeReveal() {
  lifetime_.reset();
  Cancel();
}
void ChromeReveal::Cancel() {
  ++generation_;
  if (batch_ && listening_)
    batch_.Completed(completed_);
  listening_ = false;
  completed_ = {};
  batch_ = nullptr;
  complete_ = nullptr;
}
void ChromeReveal::Show(const xaml::UIElement& root,
                        winrt::Windows::Foundation::Numerics::float3 hidden,
                        bool animate,
                        Motion motion,
                        float collapsed_bottom_inset,
                        float duration_scale,
                        std::move_only_function<void()> complete) {
  hidden_ = hidden;
  if (motion_ != motion && visual_) {
    Reset();
    visible_ = false;
  }
  motion_ = motion;
  collapsed_bottom_inset_ = collapsed_bottom_inset;
  duration_scale_ = duration_scale;
  if (visible_ && !hiding_) {
    if (!animate && animated_)
      FinishShowing();
    if (complete && !complete_)
      complete();
    return;
  }
  Cancel();
  xaml::Hosting::ElementCompositionPreview::SetIsTranslationEnabled(root, true);
  visual_ = xaml::Hosting::ElementCompositionPreview::GetElementVisual(root);
  if (!visible_ && motion_ != Motion::kClip)
    visual_.Properties().InsertVector3(
        L"Translation",
        animate ? hidden_ : winrt::Windows::Foundation::Numerics::float3{});
  if (animate && motion_ == Motion::kClip) {
    if (!clip_)
      clip_ = visual_.Compositor().CreateInsetClip();
    visual_.Clip(clip_);
    if (!visible_) {
      clip_.BottomInset(collapsed_bottom_inset_);
      visual_.Opacity(0);
    }
  }
  visible_ = true;
  hiding_ = false;
  animated_ = animate;
  if (!animate) {
    Reset();
    if (complete)
      complete();
    return;
  }
  if (complete)
    AnimateWithCompletion(true, std::move(complete));
  else
    Animate(true);
}

void ChromeReveal::Reset() {
  if (!visual_)
    return;
  visual_.StopAnimation(L"Translation");
  visual_.Properties().InsertVector3(L"Translation", {});
  visual_.StopAnimation(L"Opacity");
  visual_.Opacity(1);
  if (clip_) {
    clip_.StopAnimation(L"BottomInset");
    visual_.Clip(nullptr);
  }
}

void ChromeReveal::FinishShowing() {
  if (visible_ && !hiding_ && animated_) {
    auto complete = std::move(complete_);
    Cancel();
    Reset();
    animated_ = false;
    if (complete)
      complete();
  }
}

void ChromeReveal::Animate(bool show) {
  const auto compositor = visual_.Compositor();
  const auto duration = Ms(kTokens.motion.compact_ms * duration_scale_);
  if (motion_ == Motion::kClip) {
    if (!clip_) {
      clip_ = compositor.CreateInsetClip();
    }
    visual_.Clip(clip_);
    const auto easing = Bezier(compositor, kTokens.compact.toolbar_easing);
    const auto animate = [&](const auto& target, const wchar_t* property,
                             float end) {
      const auto animation = compositor.CreateScalarKeyFrameAnimation();
      animation.InsertExpressionKeyFrame(0, L"this.StartingValue");
      animation.InsertKeyFrame(1, end, easing);
      animation.Duration(duration);
      target.StartAnimation(property, animation);
    };
    animate(clip_, L"BottomInset", show ? 0 : collapsed_bottom_inset_);
    animate(visual_, L"Opacity", show ? 1.0f : 0.0f);
    return;
  }
  const auto animation = compositor.CreateVector3KeyFrameAnimation();
  animation.InsertExpressionKeyFrame(0, L"this.StartingValue");
  if (motion_ == Motion::kTopSlide) {
    animation.InsertKeyFrame(
        1, show ? winrt::Windows::Foundation::Numerics::float3{} : hidden_,
        Bezier(compositor, kTokens.compact.top_slide_easing));
    animation.Duration(Ms(kTokens.compact.top_slide_ms * duration_scale_));
  } else if (show) {
    const auto linear = compositor.CreateLinearEasingFunction();
    for (const auto& point : kTokens.compact.sidebar_spring)
      if (point.time < 1)
        animation.InsertExpressionKeyFrame(
            point.time,
            winrt::to_hstring(
                std::format("this.StartingValue * {}", 1 - point.progress)),
            linear);
    animation.InsertKeyFrame(1, {}, linear);
    animation.Duration(Ms(kTokens.compact.sidebar_show_ms * duration_scale_));
  } else {
    animation.InsertKeyFrame(1, hidden_,
                             Bezier(compositor, kTokens.compact.easing));
    animation.Duration(duration);
  }
  visual_.StartAnimation(L"Translation", animation);
}
void ChromeReveal::Hide(bool animate,
                        std::move_only_function<void()> complete) {
  if (hiding_ && animate)
    return;
  Cancel();
  if (!visible_ || !visual_ || !animate) {
    visible_ = false;
    hiding_ = false;
    Reset();
    complete();
    return;
  }
  hiding_ = true;
  AnimateWithCompletion(false, std::move(complete));
}

void ChromeReveal::AnimateWithCompletion(
    bool show,
    std::move_only_function<void()> complete) {
  complete_ = std::move(complete);
  const auto generation = generation_;
  const std::weak_ptr<int> weak = lifetime_;
  const auto compositor = visual_.Compositor();
  batch_ = compositor.CreateScopedBatch(
      composition::CompositionBatchTypes::Animation);
  completed_ = batch_.Completed([this, weak, generation, show](auto&&, auto&&) {
    if (weak.expired() || generation != generation_)
      return;
    if (show) {
      FinishShowing();
    } else {
      auto finish = std::move(complete_);
      Cancel();
      hiding_ = false;
      visible_ = false;
      finish();
    }
  });
  listening_ = true;
  Animate(show);
  batch_.End();
}
}  // namespace kr::win
