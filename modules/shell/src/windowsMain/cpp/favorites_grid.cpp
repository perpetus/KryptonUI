#include "favorites_grid.hpp"

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.Numerics.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "krypton/ui/platform/platform.hpp"
#include "native_appearance.hpp"
#include "native_motion.hpp"

namespace kr::win {
using namespace controls;
namespace hosting = xaml::Hosting;
using winrt::Microsoft::UI::Input::PointerUpdateKind;
using winrt::Windows::Foundation::Numerics::float2;

EssentialAudioBadge::EssentialAudioBadge(
    ViewContext& context,
    const xaml::FrameworkElement& menu_anchor)
    : icon_(context.icons,
            IconRole::kSpeaker,
            kTokens.essential_audio_badge.glyph_size,
            context.brushes.text,
            IconArtwork::kFixedFluent) {
  const auto& tokens = kTokens.essential_audio_badge;
  auto& button = button_.control;
  button = Button();
  button.MinWidth(0);
  button.MinHeight(0);
  button.Width(tokens.size);
  button.Height(tokens.size);
  button.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  button.VerticalAlignment(xaml::VerticalAlignment::Center);
  button.HorizontalContentAlignment(xaml::HorizontalAlignment::Center);
  button.VerticalContentAlignment(xaml::VerticalAlignment::Center);
  button.Padding(UniformThickness(0));
  SetChromeCorners(button, UniformCorners(tokens.size / 2));
  button.AllowFocusOnInteraction(false);
  button.Visibility(xaml::Visibility::Collapsed);
  // The badge is the line glyph alone, with no backing or ring in any state.
  button.Background(context.brushes.transparent);
  button.BorderThickness(UniformThickness(0));
  const auto resources = button.Resources();
  for (const auto key :
       {L"ButtonBackground", L"ButtonBackgroundPointerOver",
        L"ButtonBackgroundPressed", L"ButtonBorderBrush",
        L"ButtonBorderBrushPointerOver", L"ButtonBorderBrushPressed"})
    resources.Insert(winrt::box_value(key), context.brushes.transparent);
  const media::TranslateTransform offset;
  offset.X(tokens.trailing_offset);
  offset.Y(-tokens.top_offset);
  button.RenderTransform(offset);
  button.Content(icon_.Root());

  // ButtonBase handles primary press and release and owns pointer capture.
  // Consume remaining pointer events and gestures before they reach a row.
  const auto handled = [](auto&&, const auto& args) { args.Handled(true); };
  pressed_ = button.PointerPressed(winrt::auto_revoke, handled);
  released_ = button.PointerReleased(winrt::auto_revoke, handled);
  tapped_ = button.Tapped(winrt::auto_revoke, handled);
  double_tapped_ = button.DoubleTapped(winrt::auto_revoke, handled);
  canceled_ = button.PointerCanceled(winrt::auto_revoke,
                                     [this](auto&&, const auto& args) {
                                       args.Handled(true);
                                       CancelPress();
                                     });
  button_.click =
      button.Click(winrt::auto_revoke, [this, &context](auto&&, auto&&) {
        if (tab_)
          context.delegate.OnTabMuteToggled(tab_);
      });
  button_.right_tapped = button.RightTapped(
      winrt::auto_revoke,
      [this, &context, menu_anchor](auto&&, const auto& args) {
        args.Handled(true);
        CancelPress();
        if (tab_)
          context.request_menu(MenuKind::kTab, tab_.value,
                               context.bounds(menu_anchor));
      });
}

void EssentialAudioBadge::Update(TabId tab,
                                 bool muted,
                                 const winrt::hstring& label) {
  if (tab_ != tab) {
    CancelPress();
    tab_ = tab;
    button_.control.Visibility(tab ? xaml::Visibility::Visible
                                   : xaml::Visibility::Collapsed);
  }
  if (tab) {
    icon_.SetRole(muted ? IconRole::kSpeakerOff : IconRole::kSpeaker);
    if (button_.accessible_name != label)
      SetButtonText(button_, label);
  }
}

void EssentialAudioBadge::SetText(const winrt::hstring& mute,
                                  const winrt::hstring& unmute) {
  const auto& label = icon_.role() == IconRole::kSpeakerOff ? unmute : mute;
  if (tab_ && button_.accessible_name != label)
    SetButtonText(button_, label);
}

void EssentialAudioBadge::CancelPress() {
  button_.control.ReleasePointerCaptures();
}

FavoritesGrid::FavoritesGrid(ViewContext& context) : context_(context) {
  root_.ColumnSpacing(kTokens.spacing.favorite_gap);
  root_.RowSpacing(kTokens.spacing.favorite_gap);
  root_.Background(context_.brushes.transparent);
  context_menu_ = root_.RightTapped(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
        const auto point = args.GetPosition(root_);
        const auto bounds = context_.bounds(root_);
        context_.request_menu(MenuKind::kSidebar,
                              std::to_underlying(SidebarZone::kEssentials),
                              {bounds.x + point.X, bounds.y + point.Y, 0, 0});
        args.Handled(true);
      });
  middle_released_ = xaml::Input::PointerEventHandler(
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        if (!middle_target_ ||
            args.GetCurrentPoint(root_).Properties().PointerUpdateKind() !=
                PointerUpdateKind::MiddleButtonReleased)
          return;
        const auto id = std::exchange(middle_target_, TabId{});
        const auto tile = TileElement(id);
        if (middle_pointer_ != args.Pointer().PointerId() || !tile ||
            !context_.pointer_over(tile))
          return;
        args.Handled(true);
        if (!context_.delegate.TryMiddleClickSleep(id))
          context_.delegate.OnTabClosed(id);
      });
  // ButtonBase handles pointer releases even for the middle button.
  root_.AddHandler(xaml::UIElement::PointerReleasedEvent(),
                   winrt::box_value(middle_released_), true);
}

FavoritesGrid::~FavoritesGrid() {
  try {
    root_.RemoveHandler(xaml::UIElement::PointerReleasedEvent(),
                        winrt::box_value(middle_released_));
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Essential pointer handler could not detach");
  }
}

bool FavoritesGrid::Render(const ShellViewModel& vm) {
  const bool order_changed =
      order_.size() != vm.favorites.size() ||
      !std::equal(order_.begin(), order_.end(), vm.favorites.begin(),
                  [](TabId id, const TabItemVm& tab) { return id == tab.id; });
  if (order_changed) {
    order_.clear();
    for (const auto& tab : vm.favorites)
      order_.push_back(tab.id);
  }
  const auto columns = std::max(std::size_t{1}, vm.favorite_columns);
  const auto previous_columns = columns_;
  const auto previous_width = std::exchange(grid_width_, vm.favorite_width);
  const bool reflow = columns_ != columns;
  const bool motion_enabled =
      (reflow || order_changed || reflow_) &&
      context_.motion.Enabled(context_.brushes.high_contrast());
  const bool animate_reflow = reflow && previous_columns &&
                              previous_width > 0 && !dragging_ && !settling_ &&
                              motion_enabled && vm.layout.sidebar_visible &&
                              narrow_rail_ == vm.layout.narrow_sidebar_rail;
  const auto origin = [&](std::size_t index, std::size_t count, float width) {
    const float gap = kTokens.spacing.favorite_gap;
    const float cell =
        std::max(0.0f, (width - gap * static_cast<float>(count - 1)) /
                           static_cast<float>(count));
    return Point{static_cast<float>(index % count) * (cell + gap),
                 static_cast<float>(index / count) * (row_height_ + gap)};
  };
  if (reflow) {
    const auto tracks = root_.ColumnDefinitions();
    while (tracks.Size() > columns)
      tracks.RemoveAtEnd();
    while (tracks.Size() < columns)
      AddColumn(root_, 1, xaml::GridUnitType::Star);
    columns_ = columns;
  }
  const bool narrow = vm.layout.narrow_sidebar_rail;
  const bool resize = narrow != narrow_rail_;
  if (resize) {
    narrow_rail_ = narrow;
    row_height_ = narrow ? kTokens.sidebar.narrow_rail_tile
                         : kTokens.spacing.favorite_height;
    for (const auto& row : root_.RowDefinitions())
      row.Height({row_height_, xaml::GridUnitType::Pixel});
  }
  LayoutRows();
  ++generation_;
  std::size_t index = 0;
  for (const auto& tab : vm.favorites) {
    const auto [entry, inserted] = tiles_.try_emplace(tab.id);
    auto& tile = entry->second;
    if (inserted) {
      // A favorite needs just a native button and its current icon. Avoid a
      // toolbar glyph, content grid and plain tooltip that would immediately
      // be replaced by the favicon and hover preview.
      tile.button = std::make_unique<NativeButton>();
      tile.button->control = Button();
      tile.button->control.MinWidth(0);
      tile.button->control.MinHeight(0);
      tile.button->control.Padding(UniformThickness(0));
      tile.button->control.BorderThickness(
          UniformThickness(kTokens.spacing.favorite_active_border_width));
      tile.button->control.Foreground(context_.brushes.icon);
      // Tabs activate on press rather than release.
      tile.button->control.ClickMode(ClickMode::Press);
      auto& button = tile.button->control;
      tile.pressed = button.PointerPressed(
          winrt::auto_revoke,
          [this, id = tab.id](const IInspectable& sender,
                              const xaml::Input::PointerRoutedEventArgs& args) {
            if (args.GetCurrentPoint(sender.as<Button>())
                    .Properties()
                    .PointerUpdateKind() !=
                PointerUpdateKind::MiddleButtonPressed)
              return;
            middle_target_ = id;
            middle_pointer_ = args.Pointer().PointerId();
          });
      const auto clear_middle = [this, id = tab.id](auto&&, auto&&) {
        if (middle_target_ == id)
          middle_target_ = {};
      };
      tile.exited = button.PointerExited(
          winrt::auto_revoke,
          [this, clear_middle](const IInspectable& sender, auto&& args) {
            if (!context_.pointer_over(sender.as<Button>()))
              clear_middle(sender, args);
          });
      tile.canceled = button.PointerCanceled(winrt::auto_revoke, clear_middle);
      tile.capture_lost =
          button.PointerCaptureLost(winrt::auto_revoke, clear_middle);
      tile.button->click = tile.button->control.Click(
          winrt::auto_revoke, [this, id = tab.id](auto&&, auto&&) {
            try {
              context_.delegate.OnTabActivated(id);
            } catch (...) {
              platform::WriteDefaultLog(LogLevel::kError,
                                        "Favorite activation failed");
            }
          });
      tile.button->control.HorizontalAlignment(
          xaml::HorizontalAlignment::Stretch);
      tile.button->control.HorizontalContentAlignment(
          xaml::HorizontalAlignment::Center);
      tile.button->control.VerticalContentAlignment(
          xaml::VerticalAlignment::Center);
      tile.button->control.Margin(UniformThickness(0));
      tile.button->control.Resources().Insert(
          winrt::box_value(L"ButtonBackgroundPointerOver"),
          context_.brushes.favorite_hover);
      tile.button->right_tapped = tile.button->control.RightTapped(
          winrt::auto_revoke,
          [this, id = tab.id, native = tile.button.get()](
              auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
            context_.request_menu(MenuKind::kTab, id.value,
                                  context_.bounds(native->control));
            args.Handled(true);
          });
      tile.preview =
          std::make_unique<TabHoverCard>(context_, tile.button->control);
      tile.cell.Children().Append(button);
    }
    if (inserted || resize) {
      tile.button->control.Height(row_height_);
      SetChromeCorners(tile.button->control,
                       UniformCorners(narrow ? kTokens.radius.tab
                                             : kTokens.radius.favorite));
    }
    if (inserted || resize || vm.changed.Has(Dirty::kTheme))
      UpdateContainerMarker(tab.id);
    if (inserted || reflow || tile.index != index) {
      Grid::SetRow(tile.cell, static_cast<int>(index / columns));
      Grid::SetColumn(tile.cell, static_cast<int>(index % columns));
      if (!inserted && animate_reflow) {
        const auto previous =
            origin(tile.index, previous_columns, previous_width);
        const auto next = origin(index, columns, grid_width_);
        if (previous != next)
          AnimateReflow(tile, {previous.x - next.x, previous.y - next.y});
      }
      tile.index = index;
    }
    if (tile.reflowed && (!motion_enabled || !vm.layout.sidebar_visible))
      StopReflow(tile);
    tile.seen = generation_;
    const auto border = tab.active ? context_.brushes.favorite_active_border
                                   : context_.brushes.transparent;
    if (inserted || tile.button->control.BorderBrush() != border) {
      tile.button->control.BorderBrush(border);
      for (const auto key :
           {L"ButtonBorderBrush", L"ButtonBorderBrushPointerOver",
            L"ButtonBorderBrushPressed", L"ButtonBorderBrushDisabled"})
        tile.button->control.Resources().Insert(winrt::box_value(key), border);
    }
    const auto fallback =
        tab.active ? context_.brushes.active : context_.brushes.favorite;
    const auto background = context_.glass.For(
        tile.button->control, GlassRole::kEssential, fallback,
        narrow ? kTokens.radius.tab : kTokens.radius.favorite);
    if (tile.button->control.Background() != background) {
      tile.button->control.Background(background);
      const bool glass = background != fallback;
      tile.button->control.Resources().Insert(
          winrt::box_value(L"ButtonBackgroundPointerOver"),
          glass        ? background
          : tab.active ? context_.brushes.favorite_selected_hover
                       : context_.brushes.favorite_hover);
      tile.button->control.Resources().Insert(
          winrt::box_value(L"ButtonBackgroundPressed"),
          glass ? background : context_.brushes.active);
    }
    if (tile.title != tab.title || tile.url != tab.url) {
      tile.title = tab.title;
      tile.url = tab.url;
      Accessible(tile.button->control, winrt::to_hstring(tab.title));
      tile.preview->Configure(MeasureTabPreviewForLayout(vm.client, vm.layout));
      tile.preview->SetTarget(tab.id, tab.title, tab.url);
    }
    if (inserted || vm.changed.Has(Dirty::kText))
      tile.preview->SetText(vm.text);
    if (dragging_)
      tile.preview->Close();
    else
      tile.preview->Render(vm);
    const bool dimmed = vm.gray_sleeping_tabs && tab.sleeping && !tab.active &&
                        !context_.brushes.high_contrast();
    const auto opacity = dimmed ? kTokens.sleeping_tab.opacity : 1.0;
    if (std::exchange(tile.dimmed, dimmed) != dimmed) {
      if (tile.image)
        tile.image.Opacity(opacity);
      if (tile.fallback)
        tile.fallback.Opacity(opacity);
    }
    const auto bitmap = context_.images.Get(tab.favicon, vm.images);
    if (bitmap) {
      if (!tile.image) {
        tile.image = controls::Image();
        if (dimmed)
          tile.image.Opacity(opacity);
        tile.image.Width(kTokens.spacing.icon_size);
        tile.image.Height(kTokens.spacing.icon_size);
      }
      if (tile.image.Source() != bitmap)
        tile.image.Source(bitmap);
      if (tile.button->control.Content() != tile.image)
        tile.button->control.Content(tile.image);
    } else {
      if (tile.image && tile.image.Source())
        tile.image.Source(nullptr);
      if (!tile.fallback) {
        tile.fallback =
            context_.icons.Path(IconRole::kGlobe, kTokens.spacing.icon_size);
        tile.fallback.Foreground(context_.brushes.icon);
        if (dimmed)
          tile.fallback.Opacity(opacity);
      }
      if (tile.button->control.Content() != tile.fallback)
        tile.button->control.Content(tile.fallback);
    }
    const bool show_audio = tab.audible || tab.muted;
    if (show_audio && !tile.audio) {
      tile.audio =
          std::make_unique<EssentialAudioBadge>(context_, tile.button->control);
      tile.cell.Children().Append(tile.audio->Root());
    }
    if (tile.audio)
      tile.audio->Update(show_audio ? tab.id : TabId{}, tab.muted,
                         tab.muted ? unmute_text_ : mute_text_);
    if (inserted)
      root_.Children().Append(tile.cell);
    ++index;
  }
  std::erase_if(tiles_, [&](auto& entry) {
    if (entry.second.seen == generation_)
      return false;
    if (middle_target_ == entry.first)
      middle_target_ = {};
    std::uint32_t position;
    if (entry.second.audio)
      entry.second.audio->CancelPress();
    if (root_.Children().IndexOf(entry.second.cell, position))
      root_.Children().RemoveAt(position);
    return true;
  });
  if (dragging_ && dragged_ && !tiles_.contains(dragged_)) {
    // The dragged Essential closed; the list cancels its drag on this render.
    dragged_ = {};
    gap_.reset();
  }
  if (settling_) {
    // The host has answered the drop. Tiles it moved are already in their
    // cells, so their offsets go at once; a declined drop slides back.
    settling_ = false;
    Settle(order_changed);
  }
  return order_changed;
}

void FavoritesGrid::LayoutRows() {
  auto cells = order_.size();
  // An added tab takes one more cell; an empty grid offers one to drop into.
  if (dragging_ && accepts_tabs_ && !dragged_ && (gap_ || cells == 0))
    ++cells;
  else if (settling_ && !dragged_ && gap_)
    ++cells;
  const auto columns = std::max(std::size_t{1}, columns_);
  const auto rows = (cells + columns - 1) / columns;
  while (root_.RowDefinitions().Size() > rows)
    root_.RowDefinitions().RemoveAtEnd();
  while (root_.RowDefinitions().Size() < rows)
    AddRow(root_, row_height_, xaml::GridUnitType::Pixel);
  const auto visibility =
      cells == 0 ? xaml::Visibility::Collapsed : xaml::Visibility::Visible;
  if (root_.Visibility() != visibility)
    root_.Visibility(visibility);
}

TabId FavoritesGrid::TileOf(const IInspectable& element) const {
  for (const auto& [id, tile] : tiles_)
    if (tile.button->control == element)
      return id;
  return {};
}

xaml::FrameworkElement FavoritesGrid::TileElement(TabId id) const {
  const auto tile = tiles_.find(id);
  if (tile == tiles_.end())
    return nullptr;
  return tile->second.button->control;
}

xaml::FrameworkElement FavoritesGrid::IconOf(TabId id) const {
  const auto tile = tiles_.find(id);
  if (tile == tiles_.end())
    return nullptr;
  if (tile->second.image &&
      tile->second.button->control.Content() == tile->second.image)
    return tile->second.image;
  return tile->second.fallback;
}

Point FavoritesGrid::CellSize() const {
  const auto columns = static_cast<float>(std::max(std::size_t{1}, columns_));
  const float gap = kTokens.spacing.favorite_gap;
  const float width =
      (static_cast<float>(root_.ActualWidth()) - gap * (columns - 1)) / columns;
  return {std::max(0.0f, width), row_height_};
}

Point FavoritesGrid::CellOrigin(std::size_t index) const {
  const auto columns = std::max(std::size_t{1}, columns_);
  const auto cell = CellSize();
  const float gap = kTokens.spacing.favorite_gap;
  return {static_cast<float>(index % columns) * (cell.x + gap),
          static_cast<float>(index / columns) * (cell.y + gap)};
}

void FavoritesGrid::BeginDrag(TabId dragged, bool accepts_tabs) {
  if (settling_) {
    settling_ = false;
    Settle(true);
  }
  ClosePreviews();
  for (auto& [id, tile] : tiles_)
    if (tile.reflowed)
      StopReflow(tile);
  dragging_ = true;
  dragged_ = tiles_.contains(dragged) ? dragged : TabId{};
  accepts_tabs_ = accepts_tabs;
  gap_.reset();
  motion_ = context_.motion.Enabled(context_.brushes.high_contrast());
  // Hide the dragged Essential; its image follows the pointer. Its icon
  // keeps its own visual for that image.
  if (dragged_)
    VisualOf(tiles_.at(dragged_)).Opacity(0);
  LayoutRows();
}

// Tiles move and hide on their composition visuals, never through the
// Translation facade: XAML refuses a handoff visual for an element that uses
// facades (and the reverse) with E_ACCESSDENIED. Move the cell so its button
// and badge stay together.
const winrt::Microsoft::UI::Composition::Visual& FavoritesGrid::VisualOf(
    Tile& tile) {
  if (!tile.visual) {
    hosting::ElementCompositionPreview::SetIsTranslationEnabled(tile.cell,
                                                                true);
    tile.visual =
        hosting::ElementCompositionPreview::GetElementVisual(tile.cell);
  }
  return tile.visual;
}

void FavoritesGrid::AnimateReflow(Tile& tile, Point offset) {
  const auto& visual = VisualOf(tile);
  if (!reflow_) {
    const auto compositor = visual.Compositor();
    reflow_ = compositor.CreateVector3KeyFrameAnimation();
    reflow_.InsertExpressionKeyFrame(0, L"from");
    reflow_.InsertKeyFrame(
        1, {}, Bezier(compositor, kTokens.essentials_grid.reflow_easing));
    reflow_.Duration(
        Ms(context_.motion.Duration(kTokens.essentials_grid.reflow_ms)));
  }
  reflow_.SetVector3Parameter(L"from", {offset.x, offset.y, 0});
  visual.StartAnimation(L"Translation", reflow_);
  tile.reflowed = true;
}

void FavoritesGrid::StopReflow(Tile& tile) {
  tile.visual.StopAnimation(L"Translation");
  tile.visual.Properties().InsertVector3(L"Translation", {});
  tile.reflowed = false;
}

void FavoritesGrid::Shift(Tile& tile, float2 offset, bool animate) {
  if (tile.shift == offset)
    return;
  tile.shift = offset;
  const auto& visual = VisualOf(tile);
  const winrt::Windows::Foundation::Numerics::float3 to{offset.x, offset.y, 0};
  if (!animate) {
    visual.StopAnimation(L"Translation");
    visual.Properties().InsertVector3(L"Translation", to);
    return;
  }
  if (!shift_) {
    const auto compositor = visual.Compositor();
    shift_ = compositor.CreateVector3KeyFrameAnimation();
    shift_.InsertExpressionKeyFrame(0, L"this.StartingValue");
    shift_.InsertExpressionKeyFrame(
        1, L"to", Bezier(compositor, kTokens.tab_drag.shift_easing));
    shift_.Duration(Ms(context_.motion.Duration(kTokens.tab_drag.shift_ms)));
  }
  // Starting an animation copies it, so one serves every tile.
  shift_.SetVector3Parameter(L"to", to);
  visual.StartAnimation(L"Translation", shift_);
}

std::optional<std::size_t> FavoritesGrid::SlotAt(Point point) const {
  if (!dragging_ || root_.Visibility() != xaml::Visibility::Visible)
    return std::nullopt;
  const auto width = static_cast<float>(root_.ActualWidth());
  const auto height = static_cast<float>(root_.ActualHeight());
  if (point.x < 0 || point.y < 0 || point.x >= width || point.y >= height)
    return std::nullopt;
  const auto cell = CellSize();
  const float gap = kTokens.spacing.favorite_gap;
  const auto columns = std::max(std::size_t{1}, columns_);
  const auto column = std::min(
      columns - 1,
      static_cast<std::size_t>(std::max(0.0f, point.x) / (cell.x + gap)));
  const auto row = static_cast<std::size_t>(
      std::max(0.0f, point.y - static_cast<float>(root_.Padding().Top)) /
      (cell.y + gap));
  // A moved Essential lands among the others; an added tab among all of them.
  const auto last = dragged_ ? order_.size() - 1 : order_.size();
  return std::min(row * columns + column, last);
}

std::pair<TabId, TabId> FavoritesGrid::Neighbours(std::size_t slot) const {
  TabId previous, next;
  std::size_t rank = 0;
  for (const auto id : order_) {
    if (id == dragged_)
      continue;
    if (rank + 1 == slot)
      previous = id;
    if (rank == slot) {
      next = id;
      break;
    }
    ++rank;
  }
  return {previous, next};
}

void FavoritesGrid::ShowGap(std::optional<std::size_t> slot) {
  if (!dragging_ || gap_ == slot)
    return;
  gap_ = slot;
  LayoutRows();
  const auto dragged = tiles_.find(dragged_);
  const auto from =
      dragged == tiles_.end() ? order_.size() : dragged->second.index;
  for (auto& [id, tile] : tiles_) {
    if (id == dragged_)
      continue;
    auto destination = tile.index;
    if (slot) {
      const auto rank = tile.index > from ? tile.index - 1 : tile.index;
      destination = rank >= *slot ? rank + 1 : rank;
    }
    const auto at = CellOrigin(tile.index);
    const auto to = CellOrigin(destination);
    Shift(tile, {to.x - at.x, to.y - at.y}, motion_);
  }
}

void FavoritesGrid::EndDrag(bool dropped) {
  if (!dragging_)
    return;
  dragging_ = false;
  accepts_tabs_ = false;
  if (dropped && gap_) {
    settling_ = true;
    return;
  }
  Settle(false);
}

void FavoritesGrid::Settle(bool snap) {
  gap_.reset();
  for (auto& [id, tile] : tiles_)
    Shift(tile, {}, motion_ && !snap);
  if (const auto dragged = tiles_.find(dragged_); dragged != tiles_.end())
    VisualOf(dragged->second).Opacity(1);
  dragged_ = {};
  LayoutRows();
}

void FavoritesGrid::AppendAnchors(std::vector<Anchor>& anchors,
                                  bool visible) const {
  for (const auto& [id, tile] : tiles_)
    anchors.push_back({AnchorKind::kTab, id.value,
                       context_.bounds(tile.button->control), visible});
}

void FavoritesGrid::ClosePreviews(std::uint32_t request) {
  for (const auto& [id, tile] : tiles_)
    if (!request || tile.preview->RequestId() == request)
      tile.preview->Close();
}

void FavoritesGrid::ResetPointerState() {
  middle_target_ = {};
  for (const auto& [id, tile] : tiles_)
    if (tile.audio)
      tile.audio->CancelPress();
  ClosePreviews();
}

void FavoritesGrid::SetText(UiTextView text) {
  mute_text_ = NativeText(UiText::kMuteTab, text);
  unmute_text_ = NativeText(UiText::kUnmuteTab, text);
  for (const auto& [id, tile] : tiles_) {
    tile.preview->SetText(text);
    if (tile.audio)
      tile.audio->SetText(mute_text_, unmute_text_);
  }
}

bool FavoritesGrid::IsPreviewOpen() const {
  return std::ranges::any_of(
      tiles_, [](const auto& entry) { return entry.second.preview->IsOpen(); });
}

}  // namespace kr::win
