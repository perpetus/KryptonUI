#pragma once

#include <winrt/Microsoft.UI.Composition.h>

#include <unordered_map>

#include "transient_surface.hpp"
#include "view_context.hpp"

namespace kr::win {

class QuickWindowCards {
 public:
  QuickWindowCards(HWND parent, ViewContext& context)
      : parent_(parent), context_(context) {}
  void Render(const ShellViewModel& vm, bool presented, float scale);
  void Hide() noexcept;

 private:
  struct Card {
    explicit Card(HWND parent)
        : surface(parent, TransientSurface::Input::kNonActivating) {}
    TransientSurface surface;
    controls::Border frame{nullptr};
    controls::TextBlock title{nullptr}, subtitle{nullptr}, icon{nullptr};
    controls::ProgressRing ring{nullptr};
    std::unique_ptr<NativeButton> dismiss;
    xaml::UIElement::PointerEntered_revoker entered;
    xaml::UIElement::PointerExited_revoker exited;
    std::string title_value, subtitle_value;
    winrt::Microsoft::UI::Composition::LayerVisual glow{nullptr};
    winrt::Microsoft::UI::Composition::CompositionRoundedRectangleGeometry
        glow_shape{nullptr};
    std::uint64_t seen = 0;
    bool shown = false;
  };

  std::unique_ptr<Card> Create(DownloadId id);
  void Palette(Card& card, bool intro, Color accent, Color primary);
  void SetGlow(Card& card, float width, float height);
  void Hide(Card& card);
  float RenderIntro(const ShellViewModel& vm, Rect page, float scale);
  void RenderDownloads(const ShellViewModel& vm, Rect page, float scale);

  HWND parent_;
  ViewContext& context_;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  std::unique_ptr<Card> intro_;
  std::unordered_map<DownloadId, std::unique_ptr<Card>> downloads_;
  std::uint64_t generation_ = 0;
};

class GlancePromptCard {
 public:
  GlancePromptCard(HWND parent, ViewContext& context, Task closing, Task closed)
      : surface_(parent, TransientSurface::Input::kNonActivating),
        context_(context),
        closing_(std::move(closing)),
        closed_(std::move(closed)) {}

  void Render(const GlanceState* prompt,
              const ShellViewModel& vm,
              Rect client,
              float scale);
  void Hide() noexcept;
  bool Answer(bool keep);
  bool Focus();
  [[nodiscard]] bool IsOpen() const noexcept { return visible_; }
  [[nodiscard]] bool IsClosing() const noexcept { return surface_.IsClosing(); }
  [[nodiscard]] bool Owns(HWND window) const noexcept {
    return surface_.Owns(window);
  }

 private:
  void Ensure();
  TransientSurface surface_;
  ViewContext& context_;
  Task closing_, closed_;
  controls::Border frame_{nullptr};
  controls::TextBlock title_{nullptr}, detail_{nullptr};
  controls::Button keep_{nullptr}, turn_off_{nullptr};
  std::unique_ptr<NativeButton> dismiss_;
  controls::Button::Click_revoker kept_, turned_off_;
  std::optional<GlanceIdentity> identity_, answered_;
  Rect bounds_;
  float scale_ = 0;
  xaml::ElementTheme theme_ = xaml::ElementTheme::Default;
  bool visible_ = false;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
};

}  // namespace kr::win
