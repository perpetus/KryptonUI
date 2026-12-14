#pragma once

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

#include <memory>
#include <unordered_map>
#include <vector>

#include "xaml_factory.hpp"

namespace kr::win {
struct ViewContext;
class LibrarySpaceCard;
class TabList;

class LibrarySpaces {
 public:
  LibrarySpaces(ViewContext& context, TabList& sidebar, Task create);
  ~LibrarySpaces();
  [[nodiscard]] const controls::ScrollViewer& Root() const { return root_; }
  void Render(const ShellViewModel& vm);
  void Close();
  void RefreshHover();
  [[nodiscard]] TabList* TabsFor(TabId tab) const;
  [[nodiscard]] TabList* TabsFor(SpaceId space, FolderId folder) const;
  [[nodiscard]] bool HandleEscape();
  [[nodiscard]] bool IsComposing() const noexcept;
  void BeginCardMove(SpaceId id,
                     const xaml::UIElement& handle,
                     const xaml::Input::PointerRoutedEventArgs& args);
  void MoveCardPointer(const xaml::Input::PointerRoutedEventArgs& args);
  void ReleaseCardPointer(const xaml::Input::PointerRoutedEventArgs& args);
  void CancelCardMove(std::uint32_t pointer_id = 0);
  void MoveCardWithKey(SpaceId id, int step);
  [[nodiscard]] bool DropTab(SpaceId source,
                             TabId tab,
                             Point point,
                             bool commit);
  void ClearTabTarget();

 private:
  struct Slot;
  [[nodiscard]] std::pair<std::size_t, std::size_t> VisibleRange() const;
  void ViewportChanged();
  void UpdateCardMove();
  void ScrollCardMove();
  void ShiftCard(Slot& slot, float offset, bool animate);
  struct CardMove {
    SpaceId space;
    xaml::UIElement handle{nullptr};
    xaml::Input::Pointer pointer{nullptr};
    std::size_t from = 0, to = 0;
    float start_x = 0, pointer_x = 0;
    double start_scroll = 0;
  };
  ViewContext& context_;
  TabList& sidebar_;
  CardMove drag_;
  winrt::event_token drag_frame_{};
  bool watching_frames_ = false;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  winrt::Microsoft::UI::Composition::Vector3KeyFrameAnimation shift_{nullptr};
  controls::ScrollViewer root_;
  controls::StackPanel cards_;
  std::unique_ptr<NativeButton> add_;
  xaml::Media::SolidColorBrush add_fill_;
  std::unordered_map<SpaceId, std::unique_ptr<Slot>> slots_;
  std::vector<Slot*> order_;
  std::vector<LibrarySpaceRowVm> active_rows_;
  SpaceId active_space_, drop_space_;
  std::size_t active_count_ = 0;
  bool drop_on_sidebar_ = false;
  std::pair<std::size_t, std::size_t> rendered_;
  bool open_ = false, window_active_ = true, move_enabled_ = false;
  std::uint64_t generation_ = 0;
  controls::ScrollViewer::ViewChanged_revoker scrolled_;
  xaml::FrameworkElement::SizeChanged_revoker sized_;
};
}  // namespace kr::win
