#pragma once

#include "extension_reorder.hpp"
#include "menu_material.hpp"
#include "transient_surface.hpp"
#include "view_context.hpp"

namespace kr::win {
// A native multiview panel for account headers, ordinary menu rows and inline
// controls. Every label, command, icon and enabled state comes from the host.
class AppMenuPresenter {
 public:
  AppMenuPresenter(HWND parent, ViewContext& context, Task on_closed);
  ~AppMenuPresenter();
  void Close(bool release = true) noexcept;
  [[nodiscard]] bool IsExtensionDragging() const noexcept {
    return extension_reorder_ && extension_reorder_->IsDragging();
  }
  void CancelExtensionDrag() noexcept {
    if (extension_reorder_)
      extension_reorder_->Cancel();
  }
  void SetShortcutSymbols(bool symbols) { shortcut_symbols_ = symbols; }
  void SetText(const winrt::hstring& back, const winrt::hstring& zoom) {
    back_text_ = back;
    zoom_text_ = zoom;
  }
  void Show(std::uint32_t request,
            const MenuTree& tree,
            Rect anchor,
            const ImageStore& images,
            Rect viewport,
            float scale,
            xaml::ElementTheme theme,
            xaml::FlowDirection direction,
            bool site_info = false,
            bool translation = false,
            bool app = false);
  void Update(Rect viewport,
              float scale,
              xaml::ElementTheme theme,
              xaml::FlowDirection direction);
  void Reanchor(Rect anchor);
  void RefreshImages(const ImageStore* images);
  void Raise() noexcept { island_.Raise(); }
  [[nodiscard]] bool IsOpen() const noexcept { return open_; }
  [[nodiscard]] bool HasOpened() const noexcept { return open_ && opened_; }
  [[nodiscard]] bool OwnsInput() const noexcept {
    return open_ || closing_ || island_.IsClosing();
  }
  [[nodiscard]] bool Contains(Point point) const noexcept {
    return open_ && frame_.Contains(point);
  }
  [[nodiscard]] std::uint32_t Request() const noexcept { return request_; }

 private:
  void Build(std::size_t index);
  void Navigate(std::size_t index,
                winrt::hstring title,
                std::int32_t source_command = 0) noexcept;
  void Back() noexcept;
  void Focus(const controls::Button& button);
  controls::Button Command(const MenuItem& item,
                           bool compact = false,
                           bool show_shortcut = true,
                           const xaml::UIElement& tile_icon = nullptr,
                           bool icon_only = false);
  void Row(const MenuItem& item);
  [[nodiscard]] controls::PathIcon RoleIcon(const MenuItem& item);
  void UpdateCommandIcon(NativeButton& button, const MenuItem& item);
  void Controls(const MenuItem& item);
  void Tiles(const MenuItem& item);
  void Section(const MenuItem& item);
  void Footer(const MenuItem& item);
  void Separator();
  void FocusFirst();
  [[nodiscard]] bool RefreshInPlace(const MenuTree& tree);
  [[nodiscard]] bool RefreshExtensionTiles(const MenuTree& tree);
  [[nodiscard]] bool RefreshLiveRows(const MenuTree& tree);
  [[nodiscard]] bool HasTileImage(std::size_t menu, std::size_t row) const;
  [[nodiscard]] bool LiveRows() const noexcept {
    return site_info_ || translation_;
  }
  void Key(const xaml::Input::KeyRoutedEventArgs& args);
  void EnsureOwner();
  void Reposition() noexcept;
  void OpenWhenLoaded() noexcept;

  HWND parent_;
  ViewContext& context_;
  ContentFade fade_;
  MenuMaterial material_;
  Task on_closed_;
  TransientSurface island_;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  MenuTree tree_;
  std::vector<std::size_t> path_;
  std::vector<std::int32_t> path_commands_;
  std::vector<winrt::hstring> titles_;
  struct LiveRow {
    NativeButton* button = nullptr;
    controls::TextBlock label{nullptr}, detail{nullptr}, mark{nullptr};
  };
  std::unordered_map<std::int32_t, LiveRow> live_rows_;
  controls::TextBlock active_title_{nullptr};
  controls::Button back_button_{nullptr};
  bool site_info_ = false;
  bool translation_ = false;
  bool app_ = false;
  bool shortcut_symbols_ = false;
  float scale_ = 1;
  std::unique_ptr<NativeButton> site_close_;
  std::vector<std::unique_ptr<NativeButton>> buttons_;
  std::vector<controls::Button> focus_targets_;
  struct CommandImage {
    NativeButton* button;
    ImageId id;
    controls::Image image;
    controls::PathIcon fallback{nullptr};
  };
  std::vector<CommandImage> command_images_;
  struct TileImage {
    std::size_t menu, row;
    controls::Image image;
    controls::PathIcon fallback;
  };
  std::vector<TileImage> tile_images_;
  std::vector<ExtensionReorder::Tile> extension_tiles_;
  std::unique_ptr<ExtensionReorder> extension_reorder_;
  std::size_t extension_grid_menu_ = 0;
  int extension_grid_columns_ = 0;
  const ImageStore* images_ = nullptr;
  controls::Primitives::Popup popup_;
  controls::Border surface_;
  controls::ScrollViewer scroll_;
  controls::StackPanel content_;
  std::uint32_t request_ = 0;
  std::uint64_t generation_ = 0;
  bool open_ = false;
  bool closing_ = false;
  bool tiled_ = false;
  bool opened_ = false, attached_ = false, positioning_ = false;
  Rect anchor_;
  Rect frame_;
  winrt::hstring back_text_ = NativeText(UiText::kBack);
  winrt::hstring zoom_text_ = NativeText(UiText::kAppMenuZoom);
  controls::Primitives::Popup::Closed_revoker closed_;
  controls::Primitives::Popup::Opened_revoker popup_opened_;
  xaml::UIElement::KeyDown_revoker key_;
  xaml::UIElement::ProcessKeyboardAccelerators_revoker fallback_key_;
  xaml::FrameworkElement::Loaded_revoker focus_loaded_;
  xaml::FrameworkElement::Loaded_revoker owner_loaded_;
  xaml::FrameworkElement::SizeChanged_revoker owner_sized_, surface_sized_;
};
}  // namespace kr::win
