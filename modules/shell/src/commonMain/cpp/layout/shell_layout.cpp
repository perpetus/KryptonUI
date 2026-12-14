#include "krypton/ui/layout/shell_layout.hpp"

#include <algorithm>
#include <cmath>

#include "krypton/ui/layout/horizontal_layout.hpp"

namespace kr {
CompactMode CompactTarget(Flags<LayoutFlag> flags,
                          ToolbarLayout toolbar_layout) noexcept {
  if (!flags.Has(LayoutFlag::kCompactMode))
    return CompactMode::kOff;
  if (TabLayoutOf(flags) != TabLayout::kVertical)
    return CompactMode::kHideToolbar;
  if (toolbar_layout == ToolbarLayout::kSingle && Frameless(flags))
    return !flags.Has(LayoutFlag::kCompactTargetsExplicit) ||
                   flags.Has(LayoutFlag::kCompactHideSidebar)
               ? CompactMode::kHideBoth
               : CompactMode::kHideToolbar;
  if (flags.Has(LayoutFlag::kCompactTargetsExplicit) &&
      !flags.HasAny(LayoutFlag::kCompactHideSidebar |
                    LayoutFlag::kCompactHideToolbar))
    return CompactMode::kOff;
  // In Only Sidebar, navigation and tabs share the same bar. Compact mode hides
  // that whole bar for compact mode regardless of the remembered target choice.
  if (toolbar_layout == ToolbarLayout::kSingle && !Frameless(flags))
    return !flags.Has(LayoutFlag::kCompactTargetsExplicit) ||
                   flags.Has(LayoutFlag::kCompactHideSidebar)
               ? CompactMode::kHideSidebar
               : CompactMode::kOff;
  const bool sidebar = flags.Has(LayoutFlag::kCompactHideSidebar);
  const bool toolbar = flags.Has(LayoutFlag::kCompactHideToolbar);
  if (sidebar && toolbar)
    return CompactMode::kHideBoth;
  return toolbar ? CompactMode::kHideToolbar : CompactMode::kHideSidebar;
}

ToolbarLayout BrowserLayoutOf(Flags<LayoutFlag> flags) noexcept {
  if (flags.HasAny(LayoutFlag::kToolbarCollapsed |
                   LayoutFlag::kSidebarIconOnly))
    return ToolbarLayout::kCollapsed;
  return flags.Has(LayoutFlag::kToolbarSingle) ? ToolbarLayout::kSingle
                                               : ToolbarLayout::kMultiple;
}

Flags<LayoutFlag> WithBrowserLayout(Flags<LayoutFlag> flags,
                                    ToolbarLayout layout) noexcept {
  flags.Set(LayoutFlag::kToolbarSingle, layout == ToolbarLayout::kSingle);
  flags.Set(LayoutFlag::kToolbarCollapsed, layout == ToolbarLayout::kCollapsed);
  flags.Set(LayoutFlag::kSidebarIconOnly, layout == ToolbarLayout::kCollapsed);
  flags.Set(LayoutFlag::kSidebarAutohide, false);
  flags.Set(LayoutFlag::kSidebarCollapsed, false);
  return flags;
}

SidebarMode SidebarModeOf(Flags<LayoutFlag> flags) noexcept {
  // A fully hidden sidebar only comes back through a toggle, like a floating
  // one that is never revealed.
  if (flags.HasAny(LayoutFlag::kSidebarAutohide |
                   LayoutFlag::kSidebarCollapsed))
    return SidebarMode::kFloating;
  if (flags.HasAny(LayoutFlag::kSidebarIconOnly |
                   LayoutFlag::kToolbarCollapsed))
    return SidebarMode::kCollapsed;
  return SidebarMode::kExpanded;
}

Flags<LayoutFlag> WithSidebarMode(Flags<LayoutFlag> flags,
                                  SidebarMode mode) noexcept {
  if (mode == SidebarMode::kCollapsed)
    return WithBrowserLayout(flags, ToolbarLayout::kCollapsed);
  if (mode == SidebarMode::kExpanded)
    return WithBrowserLayout(flags,
                             BrowserLayoutOf(flags) == ToolbarLayout::kSingle
                                 ? ToolbarLayout::kSingle
                                 : ToolbarLayout::kMultiple);
  flags.Set(LayoutFlag::kSidebarAutohide, true);
  flags.Set(LayoutFlag::kSidebarIconOnly, false);
  flags.Set(LayoutFlag::kSidebarCollapsed, false);
  flags.Set(LayoutFlag::kToolbarCollapsed, false);
  return flags;
}

SidebarMode NextSidebarMode(SidebarMode mode, SidebarToggle toggle) noexcept {
  if (toggle == SidebarToggle::kCollapse)
    return mode == SidebarMode::kExpanded ? SidebarMode::kCollapsed
                                          : SidebarMode::kExpanded;
  switch (mode) {
    case SidebarMode::kExpanded:
      return SidebarMode::kCollapsed;
    case SidebarMode::kCollapsed:
      return SidebarMode::kFloating;
    case SidebarMode::kFloating:
      break;
  }
  return SidebarMode::kExpanded;
}

float MinSidebarWidth(Flags<LayoutFlag> flags,
                      const design::Tokens& tokens,
                      bool native_titlebar) noexcept {
  if (BrowserLayoutOf(flags) == ToolbarLayout::kSingle && !native_titlebar)
    return tokens.sidebar.caption_row_min_width +
           tokens.caption.button_width * 3;
  return tokens.sidebar.min_width;
}

float ClampSidebarWidth(float width,
                        Flags<LayoutFlag> flags,
                        const design::Tokens& tokens,
                        bool native_titlebar) noexcept {
  const float minimum = MinSidebarWidth(flags, tokens, native_titlebar);
  return std::clamp(std::round(width), minimum,
                    std::max(minimum, tokens.sidebar.max_width));
}

bool Frameless(Flags<LayoutFlag> flags) noexcept {
  return flags.Has(LayoutFlag::kCompactMode) &&
         flags.Has(LayoutFlag::kFramelessMode);
}

bool SingleFrameless(Flags<LayoutFlag> flags) noexcept {
  return Frameless(flags) && TabLayoutOf(flags) == TabLayout::kVertical &&
         BrowserLayoutOf(flags) == ToolbarLayout::kSingle;
}

PageMargins PageMarginsOf(Flags<LayoutFlag> flags) noexcept {
  if (flags.Has(LayoutFlag::kMinimalMargins))
    return PageMargins::kMinimal;
  return flags.Has(LayoutFlag::kCompactPageBorders) ? PageMargins::kCompact
                                                    : PageMargins::kStandard;
}

float PageFrameMargin(Rect client,
                      Flags<LayoutFlag> flags,
                      const design::Tokens& tokens) noexcept {
  if (flags.Has(LayoutFlag::kSquareFrame))
    return 0;
  const auto margins = PageMarginsOf(flags);
  const float margin = Frameless(flags) || margins == PageMargins::kMinimal
                           ? tokens.spacing.minimal_page_margin
                       : margins == PageMargins::kCompact
                           ? tokens.spacing.compact_page_margin
                           : tokens.spacing.window_margin;
  return std::min({margin, client.width / 2, client.height / 2});
}

float PageFrameRadius(Flags<LayoutFlag> flags,
                      const design::Tokens& tokens) noexcept {
  if (flags.Has(LayoutFlag::kSquareFrame))
    return 0;
  if (Frameless(flags) || PageMarginsOf(flags) == PageMargins::kMinimal)
    return tokens.spacing.minimal_page_radius;
  return flags.Has(LayoutFlag::kCompactPageBorders)
             ? tokens.spacing.compact_page_radius
             : tokens.radius.card;
}

void PlaceCompactSurfaces(ShellLayout& layout,
                          Rect client,
                          Flags<LayoutFlag> flags,
                          const design::Tokens& tokens,
                          bool show_shadows) {
  const auto& compact = tokens.compact;
  const float preferred_inset =
      Frameless(flags)                      ? tokens.spacing.minimal_page_margin
      : flags.Has(LayoutFlag::kSquareFrame) ? compact.no_padding_float_inset
                                            : compact.float_inset;
  const float inset =
      std::min({preferred_inset, client.width / 4, client.height / 4});
  const auto shadow_bounds = [&](Rect surface, Rect available) {
    if (!show_shadows || surface.empty())
      return surface;
    const float left =
        std::max(available.x, surface.x - compact.shadow_padding);
    const float top = std::max(available.y, surface.y - compact.shadow_padding);
    return Rect{
        left, top,
        std::min(available.right(), surface.right() + compact.shadow_padding) -
            left,
        std::min(available.bottom(),
                 surface.bottom() + compact.shadow_padding) -
            top};
  };
  layout.toolbar_island = layout.toolbar_hover = layout.toolbar;
  if (layout.toolbar_overlays && !layout.toolbar.empty()) {
    const Rect slot{layout.toolbar.x, client.y, layout.toolbar.width,
                    client.height};
    if (layout.horizontal_compact()) {
      layout.toolbar_island = shadow_bounds(layout.toolbar, slot);
      layout.toolbar_hover = layout.toolbar.Inset(-compact.top_hover_leeway, 0,
                                                  -compact.top_hover_leeway,
                                                  -compact.top_hover_leeway);
      return;
    }
    const float horizontal = std::min(inset, slot.width / 4);
    layout.toolbar.x += horizontal;
    layout.toolbar.y += inset / 2;
    layout.toolbar.width -= 2 * horizontal;
    layout.toolbar.height = std::min(
        layout.toolbar.height,
        std::max(0.0f, client.bottom() - inset / 2 - layout.toolbar.y));
    layout.toolbar_island = shadow_bounds(layout.toolbar, slot);
    layout.toolbar_hover = {slot.x, slot.y, slot.width,
                            layout.toolbar_island.bottom() - slot.y};
  }
  layout.sidebar_island = layout.sidebar_hover = layout.sidebar;
  if (layout.sidebar_overlays && !layout.sidebar.empty()) {
    // Keep the two islands disjoint, including their shadow padding.
    const float top =
        std::max(layout.sidebar.y, layout.toolbar_island.empty()
                                       ? client.y
                                       : layout.toolbar_island.bottom());
    const Rect slot{client.x, top, client.width,
                    std::max(0.0f, client.bottom() - top)};
    layout.sidebar.width =
        std::min(layout.sidebar.width, client.width - 2 * inset);
    layout.sidebar.x = layout.sidebar_on_right
                           ? client.right() - inset - layout.sidebar.width
                           : client.x + inset;
    layout.sidebar.y = top + std::min(inset / 2, slot.height / 2);
    layout.sidebar.height =
        std::max(0.0f, slot.bottom() - inset / 2 - layout.sidebar.y);
    layout.sidebar_island = shadow_bounds(layout.sidebar, slot);
    const float left =
        layout.sidebar_on_right ? layout.sidebar_island.x : client.x;
    const float right = layout.sidebar_on_right ? client.right()
                                                : layout.sidebar_island.right();
    layout.sidebar_hover = {left, slot.y, right - left, slot.height};
  }
}

ShellLayout ComputeLayout(const WindowState& window,
                          const LayoutPrefs& prefs,
                          bool sidebar_revealed,
                          const design::Tokens& tokens) {
  return ComputeLayout(window, prefs, sidebar_revealed, false, tokens);
}

ShellLayout ComputeLayout(const WindowState& window,
                          const LayoutPrefs& prefs,
                          bool sidebar_revealed,
                          bool toolbar_revealed,
                          const design::Tokens& tokens,
                          const NativeTitleBarMetrics& native_titlebar,
                          std::size_t tab_count,
                          bool show_shadows,
                          bool quick_address_only,
                          std::optional<bool> sidebar_visibility,
                          bool sidebar_creating_space) {
  if (window.flags.Has(WindowFlag::kQuick)) {
    ShellLayout quick;
    quick.quick = true;
    quick.address_only = quick_address_only;
    quick.card = window.client;
    if (quick.card.empty() || window.flags.HasAny(WindowFlag::kFullscreen |
                                                  WindowFlag::kTabFullscreen))
      return quick;
    const auto height =
        quick_address_only
            ? quick.card.height
            : std::min(tokens.quick_window.bar_height, quick.card.height);
    quick.toolbar = {quick.card.x, quick.card.y, quick.card.width, height};
    quick.navigation = quick.toolbar_island = quick.toolbar;
    quick.toolbar_visible = true;
    quick.chrome_row_height = height;
    quick.card.y += height;
    quick.card.height -= height;
    quick.drag_regions[0] = quick.toolbar;
    quick.drag_region_count = 1;
    return quick;
  }
  if (TabLayoutOf(prefs.flags) != TabLayout::kVertical)
    return ComputeHorizontalLayout(window, prefs, toolbar_revealed, tokens,
                                   native_titlebar, tab_count, show_shadows);
  ShellLayout layout;
  layout.native_titlebar = native_titlebar;
  const Rect client{window.client.x, window.client.y,
                    std::max(0.0f, window.client.width),
                    std::max(0.0f, window.client.height)};
  layout.sidebar_on_right = prefs.flags.Has(LayoutFlag::kSidebarRight);
  layout.toolbar_layout = BrowserLayoutOf(prefs.flags);
  const bool single = layout.toolbar_layout == ToolbarLayout::kSingle;
  layout.caption_overlay =
      single && native_titlebar.enabled && !layout.sidebar_on_right;
  layout.centered_address = prefs.flags.Has(LayoutFlag::kCenteredAddress);
  layout.compact_mode = CompactTarget(prefs.flags, layout.toolbar_layout);
  layout.sidebar_icon_only =
      !sidebar_creating_space &&
      (layout.toolbar_layout == ToolbarLayout::kCollapsed ||
       prefs.flags.Has(LayoutFlag::kSidebarIconOnly));

  if (window.flags.HasAny(WindowFlag::kFullscreen |
                          WindowFlag::kTabFullscreen) ||
      client.empty()) {
    layout.card = client;
    return layout;
  }

  const bool frameless = Frameless(prefs.flags);
  layout.single_frameless = single && frameless;
  const float margin = PageFrameMargin(client, prefs.flags, tokens);
  const float reveal_width = margin > 0 ? margin : tokens.sidebar.reveal_width;
  layout.narrow_sidebar_rail = layout.sidebar_icon_only &&
                               prefs.flags.Has(LayoutFlag::kNarrowSidebarRail);
  const float requested = prefs.sidebar_width > 0
                              ? prefs.sidebar_width
                              : tokens.sidebar.default_width;
  const float expanded = ClampSidebarWidth(requested, prefs.flags, tokens,
                                           native_titlebar.enabled);
  const float width =
      std::min(client.width,
               layout.narrow_sidebar_rail ? tokens.sidebar.narrow_rail_width
               : layout.sidebar_icon_only ? tokens.sidebar.collapsed_width
                                          : expanded);
  layout.sidebar_width = width;
  layout.card_radius = PageFrameRadius(prefs.flags, tokens);

  const bool compact_sidebar =
      layout.compact_mode == CompactMode::kHideSidebar ||
      layout.compact_mode == CompactMode::kHideBoth;
  const bool compact_toolbar =
      layout.compact_mode == CompactMode::kHideToolbar ||
      layout.compact_mode == CompactMode::kHideBoth;
  const float sidebar_padding = layout.sidebar_icon_only
                                    ? tokens.sidebar.collapsed_padding
                                    : tokens.spacing.sidebar_padding;
  const float tab_inset =
      layout.narrow_sidebar_rail ? 0 : tokens.spacing.tab_inset;
  const float docked_gap = std::max(0.0f, margin - sidebar_padding - tab_inset);
  const bool too_narrow = client.width < width + docked_gap + kMinCardWidth;
  const bool autohide = prefs.flags.Has(LayoutFlag::kSidebarAutohide);
  const bool fully_hidden = prefs.flags.Has(LayoutFlag::kSidebarCollapsed);
  layout.sidebar_creating_space = sidebar_creating_space;
  layout.sidebar_visibility_overridden = sidebar_visibility.has_value();
  const bool sidebar_reserved = sidebar_visibility.value_or(!fully_hidden) &&
                                !too_narrow && !autohide && !compact_sidebar;
  if (single && native_titlebar.enabled)
    layout.caption_overlay = !layout.sidebar_on_right || frameless ||
                             layout.compact_mode != CompactMode::kOff;
  else if (native_titlebar.enabled)
    layout.caption_overlay = compact_toolbar;
  const bool sidebar_revealable = sidebar_visibility.value_or(
      !fully_hidden && (compact_sidebar || autohide || (too_narrow && single)));
  const bool has_toolbar = layout.toolbar_layout != ToolbarLayout::kSingle;
  const float native_height =
      native_titlebar.enabled
          ? std::clamp(native_titlebar.height, 0.0f, client.height)
          : 0;
  layout.chrome_row_height =
      single ? std::min(tokens.spacing.single_header_height, client.height)
      : compact_toolbar ? std::min(tokens.compact.toolbar_height, client.height)
      : native_height > 0
          ? native_height
          : std::min(tokens.spacing.header_height, client.height);
  const float toolbar_height =
      compact_toolbar ? std::min(tokens.compact.toolbar_height, client.height)
      : native_height > 0
          ? native_height
          : std::min(tokens.spacing.toolbar_height, client.height);
  const float reserved_width = sidebar_reserved ? width : 0;
  if (has_toolbar) {
    layout.toolbar_visible = !compact_toolbar || toolbar_revealed;
    layout.toolbar_overlays = compact_toolbar && toolbar_revealed;
    layout.toolbar = {
        client.x, client.y, client.width,
        layout.toolbar_visible
            ? toolbar_height
            : std::min({reveal_width, client.width, client.height})};
    if (native_titlebar.enabled) {
      const float left = std::clamp(client.x + native_titlebar.left_inset,
                                    layout.toolbar.x, layout.toolbar.right());
      const float right =
          std::clamp(client.right() - native_titlebar.right_inset, left,
                     layout.toolbar.right());
      layout.toolbar.x = left;
      layout.toolbar.width = right - left;
    }
  }

  // Thin event strips fit within the page margin. Reveals leave the page in
  // place: only deliberately revealed compact bars may cover its contents.
  const float reserved_caption =
      layout.caption_overlay || compact_toolbar ? 0.0f : native_height;
  const float gap = margin;
  const float top = std::min(
      client.height,
      std::max(margin, std::max(reserved_caption,
                                has_toolbar && !compact_toolbar ? toolbar_height
                                                                : 0.0f) +
                           gap));
  const float side = sidebar_reserved ? reserved_width + docked_gap : margin;
  layout.card = client.Inset(
      layout.sidebar_on_right ? margin : std::max(side, margin), top,
      layout.sidebar_on_right ? std::max(side, margin) : margin, margin);

  if (layout.caption_overlay) {
    layout.caption_visible = toolbar_revealed;
    const float edge = std::min(reveal_width, client.height);
    layout.caption_reveal = {
        frameless ? client.x : layout.card.x, client.y,
        frameless ? client.width : layout.card.width,
        toolbar_revealed ? std::max(native_height, edge) : edge};
  }

  const auto sidebar_at_edge = [&](float sidebar_width, float top_offset) {
    return Rect{
        layout.sidebar_on_right ? client.right() - sidebar_width : client.x,
        client.y + top_offset, sidebar_width,
        std::max(0.0f, client.height - top_offset)};
  };
  if (sidebar_reserved) {
    layout.sidebar_tabs_outset = std::max(0.0f, sidebar_padding - margin);
    layout.sidebar_page_row_inset =
        std::min(tab_inset, std::max(0.0f, margin - sidebar_padding));
    const bool shares_caption_edge =
        native_titlebar.enabled &&
        (!layout.caption_overlay || layout.caption_visible) &&
        (layout.sidebar_on_right ? native_titlebar.right_inset > 0
                                 : native_titlebar.left_inset > 0);
    const float caption_offset =
        shares_caption_edge && !layout.single_frameless ? native_height : 0.0f;
    layout.sidebar = sidebar_at_edge(width, caption_offset);
    layout.sidebar_visible = true;
  } else if (sidebar_revealable || sidebar_creating_space) {
    layout.sidebar_visible =
        sidebar_creating_space || sidebar_visibility.value_or(sidebar_revealed);
    layout.sidebar_overlays = layout.sidebar_visible;
    // Only Sidebar shares the top edge with the page. In other layouts the
    // floating sidebar starts below the top bar and its input strip.
    const float top_offset =
        layout.single_frameless
            ? 0.0f
            : std::max(layout.toolbar.height,
                       !layout.caption_overlay ||
                               ((frameless || layout.sidebar_on_right) &&
                                layout.caption_visible)
                           ? native_height
                           : 0.0f);
    layout.sidebar = sidebar_at_edge(
        layout.sidebar_visible
            ? width
            : std::min({reveal_width, client.width, client.height}),
        top_offset);
  }

  if (has_toolbar && layout.toolbar_visible && sidebar_reserved) {
    const float top = std::max(layout.sidebar.y, layout.toolbar.bottom());
    layout.sidebar.height = std::max(0.0f, layout.sidebar.bottom() - top);
    layout.sidebar.y = top;
  }
  PlaceCompactSurfaces(layout, client, prefs.flags, tokens, show_shadows);
  if (has_toolbar && !layout.sidebar_on_right &&
      (sidebar_reserved || layout.sidebar_icon_only)) {
    const float slot_end = sidebar_reserved ? layout.card.x : client.x + width;
    layout.toolbar_sidebar_slot_width =
        std::max(0.0f, slot_end - layout.toolbar.x);
  } else if (has_toolbar && layout.sidebar_on_right &&
             !layout.sidebar_icon_only) {
    layout.toolbar_sidebar_slot_width =
        std::max(0.0f, layout.card.x - layout.toolbar.x);
  }
  // A docked sidebar keeps its own top edge. A floating one yields it: the top
  // strip closes the sidebar and shows the caption buttons in its place.
  if (single && layout.sidebar_visible && !layout.sidebar_overlays &&
      !layout.sidebar_hover.empty() && !layout.caption_reveal.empty()) {
    const float edge = layout.sidebar_on_right ? layout.sidebar_hover.x
                                               : layout.sidebar_hover.right();
    if (!layout.sidebar_on_right)
      layout.caption_reveal.x = edge;
    layout.caption_reveal.width =
        std::max(0.0f, layout.sidebar_on_right ? edge - client.x
                                               : client.right() - edge);
  }
  if (single && layout.caption_visible) {
    layout.caption_strip = layout.caption_reveal;
    layout.caption_strip.height =
        std::min(tokens.compact.caption_height, client.height);
    layout.caption_reveal.height =
        std::max(layout.caption_reveal.height, layout.caption_strip.height);
  }

  // Native views hit-test their toolbar's blank space for window movement.
  const float drag_left = std::max(
      layout.card.x,
      client.x + (native_titlebar.enabled &&
                          (!layout.caption_overlay || layout.caption_visible)
                      ? native_titlebar.left_inset
                      : 0));
  const float drag_right = std::min(
      layout.card.right(),
      client.right() - (native_titlebar.enabled && (!layout.caption_overlay ||
                                                    layout.caption_visible)
                            ? native_titlebar.right_inset
                            : 0));
  const Rect page_strip =
      layout.caption_strip.empty()
          ? Rect{drag_left, client.y + layout.toolbar.height,
                 std::max(0.0f, drag_right - drag_left),
                 std::max(0.0f, top - layout.toolbar.height)}
          : Rect{std::max(drag_left, layout.caption_strip.x), client.y,
                 std::max(0.0f,
                          std::min(drag_right, layout.caption_strip.right()) -
                              std::max(drag_left, layout.caption_strip.x)),
                 layout.caption_strip.height};
  if (!page_strip.empty())
    layout.drag_regions[layout.drag_region_count++] = page_strip;
  if (single && layout.sidebar_visible) {
    const Rect strip{layout.sidebar.x, layout.sidebar.y, layout.sidebar.width,
                     native_titlebar.enabled
                         ? std::min(native_height, layout.sidebar.height)
                         : std::min({tokens.spacing.drag_strip_height,
                                     tokens.spacing.sidebar_padding,
                                     layout.sidebar.height})};
    if (!strip.empty())
      layout.drag_regions[layout.drag_region_count++] = strip;
  }
  if (layout.toolbar_visible && !layout.toolbar.empty())
    layout.drag_regions[layout.drag_region_count++] = layout.toolbar;
  return layout;
}

void JoinToolbarToPage(ShellLayout& layout,
                       Rect client,
                       float frame_margin) noexcept {
  if (!layout.toolbar_visible || layout.toolbar_overlays ||
      layout.toolbar.empty() || layout.card.empty())
    return;
  const float band_left = std::ceil(layout.card.x);
  const float band_right = std::floor(layout.card.right());
  if (band_right <= band_left)
    return;
  const bool vertical = layout.tabs == TabLayout::kVertical;
  const bool classic = layout.tabs == TabLayout::kClassic;
  const Rect old_toolbar = layout.toolbar;
  Rect row = vertical ? layout.toolbar : layout.navigation;
  if (vertical) {
    // The joined row draws its own captions. It can use the native title
    // band's width while the color fill still lines up with the page.
    row.x = client.x + frame_margin;
    row.width = std::max(0.0f, client.width - 2 * frame_margin);
  }
  const float band_top = classic ? row.y : row.y + frame_margin;
  const float join = std::ceil(band_top + row.height);
  if (join >= layout.card.bottom())
    return;
  layout.toolbar_controls = {vertical ? row.x : band_left, band_top,
                             vertical ? row.width : band_right - band_left,
                             row.height};
  if (!vertical) {
    const float left = std::max(band_left, row.x);
    const float right = std::min(band_right, row.right());
    layout.navigation = {left, band_top, std::max(0.0f, right - left),
                         row.height};
    if (!classic)
      layout.tab_strip = layout.navigation;
  }
  // Classic's tab strip stays on the window backdrop.
  std::size_t retained = 0;
  // The region list has a fixed capacity. A region past it is dropped, so
  // the bar's own region goes in before the margin band above it.
  const auto keep = [&layout, &retained](Rect region) noexcept {
    if (retained < layout.drag_regions.size())
      layout.drag_regions[retained++] = region;
  };
  for (auto region : layout.drag_area()) {
    if (region == old_toolbar)
      continue;
    if (region.y == old_toolbar.bottom() && region.y < layout.card.y &&
        region.x >= layout.card.x && region.right() <= layout.card.right())
      continue;
    keep(region);
  }
  layout.seamless_band = {band_left, band_top, band_right - band_left,
                          join - band_top};
  if (vertical) {
    if (layout.toolbar_sidebar_slot_width > 0) {
      const float slot_end =
          !layout.sidebar_icon_only
              ? band_left
              : old_toolbar.x + layout.toolbar_sidebar_slot_width;
      layout.toolbar_sidebar_slot_width = std::max(0.0f, slot_end - row.x);
    }
    keep(layout.toolbar_controls);
    if (frame_margin > 0)
      keep({row.x, old_toolbar.y, row.width, frame_margin});
    layout.toolbar = {row.x, band_top, row.width, join - band_top};
    // The top island has one continuous hit surface. Keep the sidebar
    // beneath the integral seam even when its shadow extends above it.
    for (auto* bounds :
         {&layout.sidebar, &layout.sidebar_island, &layout.sidebar_hover}) {
      if (!bounds->empty() && bounds->y < join) {
        bounds->height = std::max(0.0f, bounds->bottom() - join);
        bounds->y = join;
      }
    }
  } else {
    layout.toolbar.height = join - old_toolbar.y;
    keep(layout.toolbar);
  }
  layout.drag_region_count = retained;
  std::fill(layout.drag_regions.begin() + retained, layout.drag_regions.end(),
            Rect{});
  layout.card.height = layout.card.bottom() - join;
  layout.card.y = join;
  layout.card.x = band_left;
  layout.card.width = band_right - band_left;
  layout.toolbar_island = layout.toolbar_hover = layout.toolbar;
  layout.seamless_toolbar = true;
  layout.joined_captions = vertical;
}

bool PlaceAgentPanel(ShellLayout& layout,
                     const design::Tokens& tokens) noexcept {
  const auto& agent = tokens.agent;
  auto& card = layout.card;
  layout.agent_panel = {};
  if (card.empty())
    return false;
  const float gap = tokens.spacing.window_margin;
  const float width =
      std::min(agent.panel_width,
               card.width - gap - tokens.window_constraints.minimum_page_width);
  if (width < agent.min_panel_width)
    return false;
  // The sidebar's side keeps the page next to it.
  const bool left = layout.sidebar_on_right;
  layout.agent_panel = {left ? card.x : card.right() - width, card.y, width,
                        card.height};
  card.width -= width + gap;
  if (left)
    card.x += width + gap;
  return true;
}

void PlaceAgentPage(ShellLayout& layout,
                    const design::Tokens& tokens) noexcept {
  const auto& agent = tokens.agent;
  const Rect card = layout.card;
  layout.card = {};
  layout.agent_panel = card;
  layout.agent_history = {};
  const float gap = tokens.spacing.window_margin;
  if (card.width < agent.history_width + gap + agent.history_min_chat_width)
    return;
  const bool right = layout.sidebar_on_right;
  layout.agent_history = {right ? card.right() - agent.history_width : card.x,
                          card.y, agent.history_width, card.height};
  layout.agent_panel = {right ? card.x : card.x + agent.history_width + gap,
                        card.y, card.width - agent.history_width - gap,
                        card.height};
}

AgentPanelParts SplitAgentPanel(Rect panel,
                                float header,
                                float footer,
                                bool transcript,
                                const design::Tokens& tokens) noexcept {
  AgentPanelParts parts;
  if (panel.empty())
    return parts;
  const auto& agent = tokens.agent;
  footer = std::clamp(footer, 0.0f, panel.height * agent.max_footer_fraction);
  parts.bottom = {panel.x, panel.bottom() - footer, panel.width, footer};
  const float rest = panel.height - footer;
  if (transcript && header > 0 &&
      rest - header >= agent.min_transcript_height) {
    parts.top = {panel.x, panel.y, panel.width, header};
    parts.transcript = {panel.x, panel.y + header, panel.width, rest - header};
  } else {
    parts.top = {panel.x, panel.y, panel.width, rest};
  }
  return parts;
}

}  // namespace kr
