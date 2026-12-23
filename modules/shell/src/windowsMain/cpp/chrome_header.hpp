#pragma once

#include <winrt/Microsoft.UI.Xaml.Documents.h>

#include <unordered_map>

#include "address_progress.hpp"
#include "extension_reorder.hpp"
#include "krypton/ui/presentation/chrome_layout.hpp"
#include "quick_window_drag.hpp"
#include "sprite_icon.hpp"
#include "view_context.hpp"

namespace kr::win {

class ChromeHeader {
 public:
  explicit ChromeHeader(ViewContext& context, bool& anchors_dirty);
  void SetLayout(const ShellLayout& layout);
  void ApplyPagePalette(const std::optional<SeamlessToolbarPalette>& palette);
  [[nodiscard]] std::array<Rect, 3> CaptionBounds() const;
  void SetCaptionPointer(std::optional<std::size_t> button, bool pressed);
  [[nodiscard]] bool RefreshPlacement() { return PlaceAddress(); }
  [[nodiscard]] const controls::Grid& TabSlot() const noexcept {
    return tab_slot_;
  }
  void Render(const ShellViewModel& vm, bool native_captions);
  void SetText(UiTextView text);
  [[nodiscard]] bool IsExtensionDragging() const noexcept {
    return extension_reorder_ && extension_reorder_->IsDragging();
  }
  void CancelExtensionDrag() noexcept {
    if (extension_reorder_)
      extension_reorder_->Cancel();
  }
  [[nodiscard]] bool FocusNative(Anchor target);
  void AppendAnchors(std::vector<Anchor>& anchors,
                     bool visible,
                     bool sidebar_visible) const;
  void AppendDragExclusions(std::vector<Rect>& controls,
                            const ShellLayout& layout) const;

  [[nodiscard]] const controls::Grid& SidebarTop() const noexcept {
    return sidebar_top_;
  }
  [[nodiscard]] const controls::Grid& AddressRow() const noexcept {
    return address_row_;
  }
  [[nodiscard]] const controls::Grid& ActionsRow() const noexcept {
    return actions_row_;
  }
  [[nodiscard]] const controls::Grid& Toolbar() const noexcept {
    return toolbar_root_;
  }
  [[nodiscard]] const controls::Grid& LibrarySlot() const noexcept {
    return library_slot_;
  }

  [[nodiscard]] const controls::Grid& MediaSlot() const noexcept {
    return media_slot_;
  }

 private:
  void SetSingleToolbar(bool single);
  void SetSpaceCreationAddressHidden(bool hidden, bool animate);
  void PlaceNavigation(bool neutral_ink);
  void ReconcileHeaderActions(const ShellViewModel& vm);
  bool PlaceToolbarExtensions(float toolbar_width);
  bool PlaceAddress();
  void EnsureQuickBar();
  void RenderQuickBar(const ShellViewModel& vm);
  void PlaceQuickAddress();
  void SetQuickBarPalette();
  void SetQuickLoading(bool loading);
  void PlaceAddressActions();
  // An action's icon with its badge drawn over the icon's top end. Created on
  // the first badge and kept, collapsed, if the badge later clears.
  struct ActionBadge {
    controls::Grid root{nullptr};
    controls::Border badge{nullptr};
    controls::TextBlock text{nullptr};
  };
  struct ToolsVisual {
    controls::Grid root{nullptr};
    xaml::UIElement normal{nullptr}, boosted{nullptr};
    std::unique_ptr<SpriteIcon> indicator;
    bool active = false;
    xaml::FrameworkElement::Loaded_revoker loaded;
    xaml::FrameworkElement::Unloaded_revoker unloaded;
  };
  void RefreshToolsVisuals();
  void ReconcileActions(
      std::span<const ActionVm> actions,
      controls::StackPanel panel,
      std::unordered_map<ActionId, std::unique_ptr<NativeButton>>& buttons);
  [[nodiscard]] xaml::UIElement ActionIcon(const NativeButton& button,
                                           ActionId id) const;
  void ShowActionIcon(NativeButton& button,
                      const ActionVm& action,
                      const xaml::UIElement& icon);
  void ContextFor(NativeButton& button, MenuKind kind);
  media::ImageSource Bitmap(ImageId id) {
    return context_.images.Get(id, images_);
  }

  ViewContext& context_;
  media::SolidColorBrush toolbar_ink_, toolbar_chrome_ink_, toolbar_text_,
      toolbar_muted_, toolbar_hover_, toolbar_pressed_, toolbar_field_,
      toolbar_button_text_, toolbar_active_;
  bool page_palette_active_ = false;
  controls::Grid address_slot_, tab_slot_;
  bool compact_tabs_ = false, centered_address_ = false,
       placing_address_ = false;
  xaml::FrameworkElement::SizeChanged_revoker toolbar_sized_, slot_sized_,
      end_sized_, quick_actions_sized_;
  bool& anchors_dirty_;
  std::vector<ExtensionReorder::Tile> extension_tiles_;
  std::vector<controls::Button> toolbar_extensions_;
  std::unique_ptr<ExtensionReorder> extension_reorder_;
  std::vector<ActionId> page_action_order_;
  std::vector<ActionId> toolbar_action_order_;
  std::vector<ActionKind> page_action_kinds_;
  std::vector<std::uint8_t> page_action_visibility_;
  controls::Grid sidebar_top_, address_row_, actions_row_, toolbar_root_,
      toolbar_navigation_, address_host_, address_content_, progress_layer_;
  AddressProgress progress_;
  media::RotateTransform app_menu_rotation_;
  controls::Grid library_slot_, media_slot_;
  controls::StackPanel leading_, navigation_, window_controls_, end_group_,
      toolbar_, page_actions_;
  controls::Button address_;
  bool address_hidden_for_creation_ = false;
  composition::SpringScalarNaturalMotionAnimation creation_address_fade_{
      nullptr};
  MotionBatch creation_address_motion_;
  controls::TextBlock address_text_{nullptr}, security_{nullptr};
  std::unique_ptr<NativeButton> back_, forward_, reload_, minimize_, maximize_,
      close_, toggle_, app_menu_, security_button_, chat_;
  bool chat_visible_ = false;
  bool quick_bar_ = false;
  std::optional<QuickWindowDrag> quick_drag_;
  controls::Button promote_quick_{nullptr}, quick_profile_{nullptr};
  controls::StackPanel quick_leading_{nullptr};
  controls::TextBlock quick_profile_name_{nullptr},
      quick_profile_glyph_{nullptr};
  controls::Button::Click_revoker quick_profile_clicked_;
  xaml::FrameworkElement::SizeChanged_revoker quick_leading_sized_;
  std::string quick_profile_value_, quick_profile_icon_;
  controls::Button::Click_revoker promote_quick_clicked_;
  controls::Border quick_split_{nullptr}, quick_divider_{nullptr},
      quick_chip_{nullptr};
  controls::TextBlock quick_open_label_{nullptr}, quick_shortcut_{nullptr};
  xaml::Documents::Run quick_space_prefix_{nullptr}, quick_space_{nullptr},
      quick_space_suffix_{nullptr};
  std::unique_ptr<NativeButton> quick_spaces_;
  controls::ProgressBar quick_progress_{nullptr};
  composition::Visual quick_address_visual_{nullptr};
  std::string quick_space_name_, quick_space_short_, quick_binding_;
  winrt::hstring quick_open_pattern_, quick_open_fallback_;
  bool quick_loading_ = false, quick_motion_ = false;
  std::unordered_map<ActionId, std::unique_ptr<NativeButton>> page_buttons_,
      toolbar_buttons_;
  std::unordered_map<ActionId, ActionBadge> action_badges_;
  std::unordered_map<ActionId, ToolsVisual> tools_visuals_;
  bool window_active_ = false, chrome_visible_ = true;
  std::uint64_t button_generation_ = 0;
  const ImageStore* images_ = nullptr;
  bool single_ = false;
  bool navigation_in_sidebar_ = false;
  bool neutral_navigation_ = false;
  bool toggle_in_toolbar_ = false;
  bool neutral_corner_toggle_ = false;
  bool neutral_captions_ = false;
  bool extensions_in_toolbar_ = false;
  float toolbar_sidebar_slot_width_ = 0;
  bool joined_captions_ = false;
  std::optional<std::size_t> caption_hover_;
  bool caption_pressed_ = false;
  double row_height_ = kTokens.spacing.header_height;
  bool initialized_ = false;
  bool loading_ = false;
  bool maximized_ = false;
  bool rendered_ = false;
  bool window_controls_visible_ = true;
  bool show_site_security_ = true;
  std::string address_value_;
  winrt::hstring reload_text_, stop_text_, maximize_text_, restore_text_;
  winrt::hstring compact_toggle_text_, sidebar_toggle_text_;
  winrt::hstring address_placeholder_;
  controls::Button::Click_revoker address_click_;
  xaml::FrameworkElement::SizeChanged_revoker address_sized_;
  xaml::UIElement::GotFocus_revoker address_focused_;
  xaml::UIElement::LostFocus_revoker address_blurred_;
};

}  // namespace kr::win
