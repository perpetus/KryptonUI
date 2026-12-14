#pragma once

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

#include "chrome_header.hpp"
#include "download_stack.hpp"
#include "icon_view.hpp"
#include "media_stack.hpp"
#include "sprite_icon.hpp"
#include "workspace_gesture.hpp"

namespace kr::win {

class SidebarSpaceCreation;

class SidebarChrome {
 public:
  SidebarChrome(ViewContext& context,
                ChromeHeader& header,
                const xaml::UIElement& tabs);
  ~SidebarChrome();
  [[nodiscard]] xaml::FrameworkElement NewTabButton() const {
    return new_tab_->control;
  }
  void SetWorkspaceSwipeEnabled(bool enabled);
  void SetIconOnly(bool icons, bool narrow);
  void SetLibraryPlacement(bool horizontal, const controls::Grid& toolbar_slot);
  void Render(std::span<const SpaceVm> spaces);
  // Downloads stack, media cards and the library button's badge.
  void RenderLibrary(const ShellViewModel& vm);
  void SetMediaPresented(bool presented);
  void RefreshHoverPopups();
  void DismissHoverPopups(const xaml::FrameworkElement& keep = nullptr);
  [[nodiscard]] bool HasActiveHoverPopup() const noexcept;
  // Rasterizes the library sprite for the window's scale and theme.
  void SetLibraryIcon(const ThemeVm& theme, float scale);
  void SetIncognito(bool incognito);
  void SetText(UiTextView text);
  void RenderSpaceCreation(const WorkspaceEditorVm& vm,
                           UiTextView text,
                           bool text_changed);
  void CloseSpaceCreation();
  [[nodiscard]] bool SpaceCreationOwnsInput() const noexcept;
  [[nodiscard]] bool FocusSpaceCreation(std::uint32_t serial);
  [[nodiscard]] std::optional<std::uint64_t> TakeSpaceCreationCompletion();
  [[nodiscard]] bool FocusNative(Element target);
  void AppendAnchors(std::vector<Anchor>& anchors, bool visible) const;
  void AppendLibraryAnchor(std::vector<Anchor>& anchors, bool visible) const;
  [[nodiscard]] Rect LibraryBounds() const;
  [[nodiscard]] const controls::Grid& Root() const noexcept { return root_; }

 private:
  ViewContext& context_;
  xaml::UIElement tabs_;
  std::unique_ptr<SidebarSpaceCreation> space_creation_;
  bool space_creation_visible_ = false;
  controls::Grid media_slot_;
  controls::Grid root_, footer_, library_cell_;
  bool horizontal_library_ = false;
  controls::StackPanel workspace_icons_;
  controls::ScrollViewer workspace_scroll_;
  controls::TextBlock workspace_glyph_{nullptr};
  std::unique_ptr<IconView> workspace_icon_, dropdown_icon_;
  std::unique_ptr<SpriteIcon> library_sprite_;
  std::unique_ptr<MediaStack> media_;
  std::unique_ptr<DownloadStack> downloads_;
  xaml::UIElement::PointerEntered_revoker library_entered_;
  xaml::UIElement::PointerExited_revoker library_exited_;
  WorkspaceGesture gesture_;
  bool workspace_swipe_enabled_ = false;
  bool library_hovered_ = false;
  bool media_presented_ = true;
  bool incognito_ = false, workspace_symbol_ = false;
  std::unique_ptr<NativeButton> workspace_, new_tab_, library_, create_;
  std::unordered_map<SpaceId, std::unique_ptr<NativeButton>> space_buttons_;
  std::uint64_t space_generation_ = 0;
  SpaceId active_space_;
  bool icons_ = false;
  bool narrow_rail_ = false;
  winrt::hstring switch_text_ = NativeText(UiText::kSwitchWorkspace);
};

}  // namespace kr::win
