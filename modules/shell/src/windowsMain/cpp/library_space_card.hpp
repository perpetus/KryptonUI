#pragma once
#include <winrt/Microsoft.UI.Composition.h>

#include <memory>
#include <string>

#include "krypton/ui/presentation/library_spaces.hpp"
#include "xaml_factory.hpp"

namespace kr {
class ImageStore;
}
namespace kr::win {
struct ViewContext;
class LibrarySpaces;
class LibrarySpaceStrip;
class ThemeBackdrop;
class WorkspaceIconPicker;
class TabList;

class LibrarySpaceCard {
 public:
  LibrarySpaceCard(ViewContext& context, LibrarySpaces& owner, SpaceId space);
  ~LibrarySpaceCard();
  [[nodiscard]] const controls::Border& Root() const { return root_; }
  void Render(const LibrarySpaceVm& space,
              std::span<const LibrarySpaceRowVm> rows,
              const ShellViewModel& vm,
              bool show_rows);
  [[nodiscard]] std::size_t DropIndex(Point point, std::size_t end);
  void ClearInsertion();
  void RefreshHover();
  [[nodiscard]] TabList* TabsFor(TabId tab) const;
  [[nodiscard]] TabList* TabsFor(FolderId folder) const;
  void ClearRows();
  void SetRaised(bool raised);
  void Close();
  [[nodiscard]] bool HandleEscape();
  [[nodiscard]] bool IsComposing() const noexcept { return composing_; }
  [[nodiscard]] bool HasRowInteraction() const;

 private:
  void FinishName(bool save);
  void DrawTheme();
  void DrawShadow();

  ViewContext& context_;
  LibrarySpaces& owner_;
  SpaceId id_;
  controls::Border root_;
  controls::Grid layers_, content_, header_, footer_;
  controls::Border header_hover_;
  controls::Grid shadow_host_;
  winrt::Microsoft::UI::Composition::LayerVisual shadow_layer_{nullptr};
  winrt::Microsoft::UI::Composition::DropShadow shadow_{nullptr};
  winrt::Microsoft::UI::Composition::CompositionRoundedRectangleGeometry
      shadow_mask_{nullptr};
  controls::Button name_;
  controls::TextBox editor_;
  controls::TextBlock title_{nullptr};
  std::unique_ptr<WorkspaceIconPicker> symbol_;
  std::unique_ptr<LibrarySpaceStrip> strip_;
  std::unique_ptr<ThemeBackdrop> backdrop_;
  std::unique_ptr<NativeButton> theme_, menu_;
  controls::ContentControl move_;
  std::string value_, glyph_;
  winrt::hstring move_label_;
  std::optional<WorkspaceTheme> workspace_theme_;
  Color color_;
  bool editing_ = false, open_ = false, dark_ = false;
  bool composing_ = false, raised_ = false;
  controls::Button::Click_revoker rename_;
  controls::TextBox::TextCompositionStarted_revoker ime_started_;
  controls::TextBox::TextCompositionEnded_revoker ime_ended_;
  xaml::UIElement::KeyDown_revoker edit_key_;
  xaml::UIElement::LostFocus_revoker edit_blur_;
  xaml::UIElement::PointerPressed_revoker drag_pressed_;
  xaml::UIElement::PointerMoved_revoker drag_moved_;
  xaml::UIElement::PointerReleased_revoker drag_released_;
  xaml::UIElement::PointerCaptureLost_revoker drag_lost_;
  xaml::UIElement::PointerCanceled_revoker drag_canceled_;
  xaml::UIElement::KeyDown_revoker drag_key_;
  xaml::FrameworkElement::SizeChanged_revoker sized_;
  xaml::UIElement::PointerEntered_revoker header_enter_;
  xaml::UIElement::PointerExited_revoker header_exit_;
};
}  // namespace kr::win
