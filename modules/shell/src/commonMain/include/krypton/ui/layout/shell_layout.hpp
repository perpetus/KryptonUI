#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>

#include "krypton/ui/core/geometry.hpp"
#include "krypton/ui/design/tokens.hpp"
#include "krypton/ui/model/model.hpp"

namespace kr {

// Shared window geometry. Native sidebar and toolbar regions are disjoint
// from the host's page, except while a compact bar is transiently revealed.
struct ShellLayout {
  // Only Sidebar's native Windows captions reveal above the page without
  // reserving a title row. A right sidebar already contains their native edge.
  Rect caption_reveal;
  Rect caption_strip;
  bool caption_overlay = false;
  bool caption_visible = false;
  bool single_frameless = false;
  bool quick = false;
  bool address_only = false;
  TabLayout tabs = TabLayout::kVertical;
  Rect navigation;
  Rect tab_strip;
  bool tab_strip_visible = false;
  bool centered_address = false;
  NativeTitleBarMetrics native_titlebar;
  // Native UI bounds. With autohide this can be a thin reveal strip.
  Rect sidebar;
  // Native island bounds include the floating surface's shadow. Hover bounds
  // also bridge the inset back to the window edge, so reveals stay reachable.
  Rect sidebar_island;
  Rect sidebar_hover;
  bool sidebar_visible = false;
  bool sidebar_visibility_overridden = false;
  // Sidebar floats over the card (autohide reveal) instead of beside it.
  bool sidebar_overlays = false;
  bool sidebar_creating_space = false;
  bool sidebar_on_right = false;
  float sidebar_width = 0;  // effective width after clamping
  bool sidebar_icon_only = false;
  bool narrow_sidebar_rail = false;
  // Leading toolbar slot: holds the left toggle or aligns navigation to the
  // page.
  float toolbar_sidebar_slot_width = 0;

  float sidebar_tabs_outset = 0;
  float sidebar_page_row_inset = -1;
  Rect toolbar;
  bool seamless_toolbar = false;
  bool joined_captions = false;
  Rect seamless_band;
  Rect toolbar_controls;
  Rect toolbar_island;
  Rect toolbar_hover;
  bool toolbar_visible = false;
  bool toolbar_overlays = false;
  ToolbarLayout toolbar_layout = ToolbarLayout::kMultiple;
  CompactMode compact_mode = CompactMode::kOff;
  [[nodiscard]] bool vertical_top_toolbar() const noexcept {
    return !quick && tabs == TabLayout::kVertical &&
           toolbar_layout != ToolbarLayout::kSingle;
  }
  [[nodiscard]] bool horizontal_compact() const noexcept {
    return tabs != TabLayout::kVertical &&
           compact_mode == CompactMode::kHideToolbar;
  }

  Rect card;
  float card_radius = 0;

  // The docked Agent panel: a column taken from the card on the side away
  // from the sidebar. Empty while the panel is closed or has no room.
  Rect agent_panel;
  // The full-page chat's recent-sessions column, beside agent_panel on the
  // sidebar's side. Empty when docked or when the chat has no room for it.
  Rect agent_history;

  // Shared window-move areas in host client coordinates. Native views exclude
  // interactive controls when hit-testing the toolbar and sidebar top strip.
  std::array<Rect, 3> drag_regions{};
  std::size_t drag_region_count = 0;
  // Header rows match the native caption band when the host supplies one.
  float chrome_row_height = 0;

  [[nodiscard]] std::span<const Rect> drag_area() const {
    return std::span(drag_regions).first(drag_region_count);
  }

  friend bool operator==(const ShellLayout&, const ShellLayout&) = default;
};

// Places floating chrome without changing the page bounds.
// Both vertical and horizontal layouts use the same insets and hover corridors.
void PlaceCompactSurfaces(ShellLayout& layout,
                          Rect client,
                          Flags<LayoutFlag> flags,
                          const design::Tokens& tokens,
                          bool show_shadows);

[[nodiscard]] bool Frameless(Flags<LayoutFlag> flags) noexcept;
[[nodiscard]] bool SingleFrameless(Flags<LayoutFlag> flags) noexcept;
[[nodiscard]] PageMargins PageMarginsOf(Flags<LayoutFlag> flags) noexcept;
[[nodiscard]] float PageFrameMargin(Rect client,
                                    Flags<LayoutFlag> flags,
                                    const design::Tokens& tokens) noexcept;
[[nodiscard]] float PageFrameRadius(Flags<LayoutFlag> flags,
                                    const design::Tokens& tokens) noexcept;

// Narrowest the card may get before the sidebar collapses automatically.
inline constexpr float kMinCardWidth =
    design::kTokens.window_constraints.minimum_page_width;

[[nodiscard]] constexpr float SidebarWidthAfterDrag(float initial_width,
                                                    float delta,
                                                    bool on_right) noexcept {
  return initial_width + (on_right ? -delta : delta);
}

// The three base layouts, independent of compact-mode visibility.
[[nodiscard]] ToolbarLayout BrowserLayoutOf(Flags<LayoutFlag> flags) noexcept;
[[nodiscard]] CompactMode CompactTarget(Flags<LayoutFlag> flags,
                                        ToolbarLayout toolbar_layout) noexcept;
[[nodiscard]] Flags<LayoutFlag> WithBrowserLayout(
    Flags<LayoutFlag> flags,
    ToolbarLayout layout) noexcept;

// The sidebar presentation that a set of layout flags selects.
[[nodiscard]] SidebarMode SidebarModeOf(Flags<LayoutFlag> flags) noexcept;

// `flags` changed to present the sidebar as `mode`; other choices are kept.
// Expanding from the Collapsed Sidebar layout selects Sidebar and Top Toolbar.
[[nodiscard]] Flags<LayoutFlag> WithSidebarMode(Flags<LayoutFlag> flags,
                                                SidebarMode mode) noexcept;

// What pressing `toggle` switches to from `mode`.
[[nodiscard]] SidebarMode NextSidebarMode(SidebarMode mode,
                                          SidebarToggle toggle) noexcept;

// The narrowest expanded sidebar. Only Sidebar puts the window caption
// buttons into the sidebar's top row, so it needs room for all three.
[[nodiscard]] float MinSidebarWidth(
    Flags<LayoutFlag> flags,
    const design::Tokens& tokens = design::kTokens,
    bool native_titlebar = false) noexcept;

// A requested expanded width, rounded to whole DIPs and kept in range.
[[nodiscard]] float ClampSidebarWidth(
    float width,
    Flags<LayoutFlag> flags,
    const design::Tokens& tokens = design::kTokens,
    bool native_titlebar = false) noexcept;

[[nodiscard]] ShellLayout ComputeLayout(
    const WindowState& window,
    const LayoutPrefs& prefs,
    bool sidebar_revealed,
    const design::Tokens& tokens = design::kTokens);

// Places the toolbar inside the outer frame and joins it to the page card.
void JoinToolbarToPage(ShellLayout& layout,
                       Rect client,
                       float frame_margin) noexcept;

// Docks the Agent panel beside the page. The card keeps its minimum width; a
// window too narrow for both leaves the layout unchanged and returns false.
bool PlaceAgentPanel(ShellLayout& layout,
                     const design::Tokens& tokens = design::kTokens) noexcept;

// The panel's native header and footer surfaces and the transcript between
// them. Heights are the measured content; without a transcript, or without
// room for one, the header surface fills everything above the footer.
struct AgentPanelParts {
  Rect top, bottom, transcript;
  friend bool operator==(const AgentPanelParts&,
                         const AgentPanelParts&) = default;
};
// The full-page chat over the whole card: a recent-sessions column on the
// sidebar's side when the conversation keeps historyMinChatWidth.
void PlaceAgentPage(ShellLayout& layout,
                    const design::Tokens& tokens = design::kTokens) noexcept;

[[nodiscard]] AgentPanelParts SplitAgentPanel(
    Rect panel,
    float header,
    float footer,
    bool transcript,
    const design::Tokens& tokens = design::kTokens) noexcept;

[[nodiscard]] ShellLayout ComputeLayout(
    const WindowState& window,
    const LayoutPrefs& prefs,
    bool sidebar_revealed,
    bool toolbar_revealed,
    const design::Tokens& tokens = design::kTokens,
    const NativeTitleBarMetrics& native_titlebar = {},
    std::size_t tab_count = 0,
    bool show_shadows = true,
    bool quick_address_only = false,
    std::optional<bool> sidebar_visibility = std::nullopt,
    bool sidebar_creating_space = false);

}  // namespace kr
