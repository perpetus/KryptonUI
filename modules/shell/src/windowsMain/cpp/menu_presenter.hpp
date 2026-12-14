#pragma once

#include <windows.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "menu_material.hpp"
#include "view_context.hpp"

namespace kr::win {
class AppMenuPresenter;
class PageMenuHeader;

class MenuPresenter {
 public:
  MenuPresenter(HWND parent, ViewContext& context, Task on_closed);
  ~MenuPresenter();
  void Close(bool release = true) noexcept;
  [[nodiscard]] bool IsExtensionDragging() const noexcept;
  void CancelExtensionDrag() noexcept;
  void Show(std::uint32_t request,
            const MenuTree& tree,
            Rect anchor,
            const ImageStore& images,
            MenuKind kind,
            const ShellLayout& layout,
            const controls::Grid& sidebar,
            const controls::Grid& toolbar,
            Rect viewport,
            float scale);
  void Update(Rect viewport,
              float scale,
              xaml::ElementTheme theme,
              xaml::FlowDirection direction);
  void Reanchor(Rect anchor);
  void RefreshImages(const ImageStore* images);
  [[nodiscard]] std::optional<std::uint64_t> ContextMenuGeneration() const;
  void DismissContextMenu(std::uint64_t generation);
  void Raise() noexcept;
  [[nodiscard]] bool IsOpen() const noexcept;
  [[nodiscard]] bool OwnsInput() const noexcept;
  [[nodiscard]] bool Contains(Point point) const noexcept;
  void SetText(UiTextView text);
  void SetAppearance(Flags<AppearanceFlag> flags);
  void InstallStyle(const xaml::FrameworkElement& root);

 private:
  struct NativeItem;
  void RefreshGlassMenus() noexcept;
  void ClearGlassMenus() noexcept;
  [[nodiscard]] xaml::Style PresenterStyle(xaml::ElementTheme theme,
                                           bool page_header = false);
  void UpdatePageHeader(const MenuTree& tree);
  void AttachPageHeader(const controls::MenuFlyoutPresenter& presenter);
  void InvokePageCell(std::optional<std::int32_t> host_command,
                      std::optional<NavCommand> navigation);
  void StyleItem(const controls::Control& item, bool submenu);
  void ShowMenu(std::uint32_t request_id,
                const MenuTree& tree,
                Rect anchor,
                const ImageStore& images,
                MenuKind kind,
                const ShellLayout& layout,
                const controls::Grid& sidebar,
                const controls::Grid& toolbar);
  void OpenFlyout(std::uint32_t request_id,
                  const xaml::FrameworkElement& owner,
                  const MenuTree& tree,
                  const ImageStore& images,
                  bool keyboard);
  void FinishClosed(std::uint32_t request_id, std::uint64_t generation);
  void KeepExpandableTree(const MenuTree& tree, const ImageStore& images);
  void RequestExpand(std::uint32_t request_id,
                     const IInspectable& sender) noexcept;
  void QueueExpand() noexcept;
  void Expand(std::uint32_t request_id,
              std::uint64_t generation,
              std::uint64_t interaction) noexcept;
  void RefreshMenu(std::uint32_t request_id,
                   const MenuTree& tree,
                   const ImageStore& images);
  void UpdateMenu(
      const MenuTree& tree,
      std::size_t index,
      const foundation::Collections::IVector<controls::MenuFlyoutItemBase>&
          output,
      std::vector<std::unique_ptr<NativeItem>>& rows,
      std::uint32_t request_id,
      bool full,
      std::size_t depth = 0);
  [[nodiscard]] std::unique_ptr<NativeItem> CreateItem(
      const MenuItem& item,
      std::uint32_t request_id);
  void SetSubmenu(const controls::MenuFlyoutSubItem& submenu, NativeItem& row);
  void SetItem(const controls::MenuFlyoutItem& native, NativeItem& row);
  void RefreshNativeImages(
      const std::vector<std::unique_ptr<NativeItem>>& rows);
  media::ImageSource Bitmap(ImageId id) {
    return context_.images.Get(id, images_);
  }
  ViewContext& context_;
  MenuMaterial material_;
  HWND parent_;
  Task on_closed_;
  const ImageStore* images_ = nullptr;
  controls::MenuFlyout menu_{nullptr};
  xaml::FrameworkElement menu_owner_{nullptr};
  Rect owner_bounds_;
  std::vector<std::unique_ptr<NativeItem>> menu_rows_;
  std::unique_ptr<PageMenuHeader> page_header_;
  struct PendingPageNavigation {
    NavCommand command;
    std::uint64_t generation;
    std::uint32_t request;
  };
  std::optional<PendingPageNavigation> page_navigation_;
  std::array<winrt::hstring, 6> page_labels_;
  controls::ControlTemplate page_template_{nullptr};
  xaml::UIElement::PreviewKeyDown_revoker page_menu_key_;
  controls::ContentPresenter page_host_{nullptr};
  controls::Primitives::FlyoutBase::Closed_revoker menu_closed_;
  controls::Primitives::FlyoutBase::Opened_revoker menu_opened_;
  xaml::FrameworkElement::LayoutUpdated_revoker menu_glass_layout_;
  std::vector<controls::MenuFlyoutPresenter> glass_menus_, seen_glass_menus_;
  bool refreshing_glass_ = false;
  bool menu_open_ = false;
  bool menu_closing_ = false;
  bool menu_opened_for_input_ = false;
  // The request's current native flyout has not raised Closed yet.
  bool native_flyout_open_ = false;
  // "Show more options" closes the compact flyout and, on its Closed event,
  // reopens the full menu at the same point within the same request. The
  // request keeps its input ownership across that turn.
  struct PendingExpand {
    std::uint32_t request = 0;
    std::uint64_t generation = 0;
    bool keyboard = false;
  };
  std::optional<PendingExpand> pending_expand_;
  bool menu_expanded_ = false;
  // Kept only while the open menu is compact, for the full reopen.
  MenuTree menu_tree_;
  const ImageStore* menu_images_ = nullptr;
  foundation::Point menu_position_{};
  std::shared_ptr<int> lifetime_ = std::make_shared<int>();
  bool shortcut_symbols_ = false;
  MenuDensity menu_density_ = MenuDensity::kCompact;
  std::uint32_t menu_request_ = 0;
  std::uint64_t menu_generation_ = 0;
  MenuKind kind_ = MenuKind::kApp;
  std::array<std::array<xaml::Style, 3>, 2> presenter_styles_{
      {{nullptr, nullptr, nullptr}, {nullptr, nullptr, nullptr}}};
  std::array<std::array<xaml::Style, 3>, 2> page_presenter_styles_{
      {{nullptr, nullptr, nullptr}, {nullptr, nullptr, nullptr}}};
  struct ItemTemplate {
    controls::ControlTemplate definition{nullptr};
    bool failed = false;
  };
  std::array<std::array<ItemTemplate, 3>, 3> item_templates_;
  std::unique_ptr<AppMenuPresenter> app_menu_;
  winrt::hstring back_text_ = NativeText(UiText::kBack);
  winrt::hstring zoom_text_ = NativeText(UiText::kAppMenuZoom);
  std::string more_text_{UiTextView{}[UiText::kMenuShowMoreOptions]};
};

[[nodiscard]] controls::MenuFlyoutPresenter FindMenuPresenter(
    const xaml::DependencyObject& root,
    unsigned depth = 0);

}  // namespace kr::win
