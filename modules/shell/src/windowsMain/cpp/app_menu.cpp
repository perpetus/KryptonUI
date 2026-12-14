#include "app_menu.hpp"

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Xaml.Interop.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

#include "icon_view.hpp"
#include "krypton/ui/layout/popup_layout.hpp"
#include "krypton/ui/platform/platform.hpp"
#include "krypton/ui/presentation/browser_tools.hpp"
#include "krypton/ui/presentation/menu_shortcut.hpp"
#include "menu_item_style.hpp"
#include "native_appearance.hpp"
#include "native_input.hpp"
#include "native_typography.hpp"

namespace kr::win {
using namespace controls;

namespace {
// Translation panel controls keep the menu's backdrop in every state. The
// The outline defines the dropdown, button and message-box boundaries.
void Outline(const Button& button, const Brushes& brushes) {
  button.BorderThickness(UniformThickness(kTokens.translation.border_width));
  const auto resources = button.Resources();
  for (const auto* key :
       {L"ButtonBorderBrush", L"ButtonBorderBrushPointerOver",
        L"ButtonBorderBrushPressed", L"ButtonBorderBrushDisabled"})
    resources.Insert(winrt::box_value(winrt::hstring(key)),
                     brushes.menu_border);
}

// Translation dropdown rows show only the chosen language; their accessible
// name also states the field, so it titles the opened language list.
std::string_view SubviewTitle(const MenuItem& item, bool translation) {
  return translation && item.metadata && !item.metadata->accessible_name.empty()
             ? item.metadata->accessible_name
             : item.label;
}

Rect DisplayWorkArea(HWND owner, Rect anchor, float scale, Rect fallback) {
  POINT origin{};
  if (scale <= 0 || !ClientToScreen(owner, &origin))
    return fallback;
  const POINT point{
      origin.x + std::lround((anchor.x + anchor.width / 2) * scale),
      origin.y + std::lround((anchor.y + anchor.height / 2) * scale)};
  MONITORINFO monitor{sizeof(MONITORINFO)};
  if (!GetMonitorInfoW(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST),
                       &monitor))
    return fallback;
  const auto& work = monitor.rcWork;
  return {static_cast<float>(work.left - origin.x) / scale,
          static_cast<float>(work.top - origin.y) / scale,
          static_cast<float>(work.right - work.left) / scale,
          static_cast<float>(work.bottom - work.top) / scale};
}
}  // namespace

AppMenuPresenter::AppMenuPresenter(HWND parent,
                                   ViewContext& context,
                                   Task on_closed)
    : parent_(parent),
      context_(context),
      on_closed_(std::move(on_closed)),
      island_(parent, TransientSurface::Input::kShellManaged) {
  context_.brushes.Install(content_);
  // Disabled rows and status lines stay on the menu's own backdrop. Without
  // this, WinUI's default disabled fill draws a lighter box behind them.
  for (const auto* key :
       {L"ButtonBackgroundDisabled", L"ButtonBorderBrushDisabled"})
    content_.Resources().Insert(winrt::box_value(winrt::hstring(key)),
                                context_.brushes.transparent);
  scroll_.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  scroll_.HorizontalScrollBarVisibility(ScrollBarVisibility::Disabled);
  scroll_.Content(content_);
  // This popup already owns its scrolling, backdrop and frame. A native
  // FlyoutPresenter adds a second themed frame around the tools panel and its
  // submenus, so use the explicit token-styled surface directly.
  surface_.Child(scroll_);
  surface_.MinWidth(0);
  surface_.MinHeight(0);
  surface_.Padding(UniformThickness(kTokens.menu.padding));
  surface_.Background(context_.brushes.menu_background);
  surface_.BorderBrush(context_.brushes.menu_border);
  surface_.BorderThickness(UniformThickness(kTokens.menu.border_width));
  SetChromeCorners(surface_, UniformCorners(kTokens.menu.radius));
  scroll_.MinWidth(0);
  scroll_.MinHeight(0);
  popup_.Child(surface_);
  popup_.IsLightDismissEnabled(true);
  // The windowed popup can extend beyond the owner island into the work area.
  popup_.ShouldConstrainToRootBounds(false);
  closed_ = popup_.Closed(
      winrt::auto_revoke,
      [this, weak = std::weak_ptr(lifetime_)](auto&&, auto&&) {
        if (!weak.expired() && open_ && opened_ && !popup_.IsOpen())
          Close();
      });
  popup_opened_ = popup_.Opened(winrt::auto_revoke, [this](auto&&, auto&&) {
    if (open_ && popup_.IsOpen()) {
      opened_ = true;
      island_.Raise();
      FocusFirst();
      fade_.Play(content_, context_.motion, context_.brushes.high_contrast());
    }
  });
  surface_sized_ = surface_.SizeChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) { Reposition(); });
  key_ = content_.KeyDown(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
        Key(args);
      });
  fallback_key_ = content_.ProcessKeyboardAccelerators(
      winrt::auto_revoke,
      [this](auto&&,
             const xaml::Input::ProcessKeyboardAcceleratorEventArgs& args) {
        if (!args.Handled() && context_.input.ForwardUnhandledKey(
                                   static_cast<std::uint32_t>(args.Key())))
          args.Handled(true);
      });
}

AppMenuPresenter::~AppMenuPresenter() {
  lifetime_.reset();
  owner_loaded_.revoke();
  owner_sized_.revoke();
  surface_sized_.revoke();
  popup_opened_.revoke();
  closed_.revoke();
  focus_loaded_.revoke();
  key_.revoke();
  fallback_key_.revoke();
  Close(false);
}

void AppMenuPresenter::Close(bool release) noexcept {
  if (!open_ && release)
    return;
  const auto generation = ++generation_;
  const auto request = request_;
  CancelExtensionDrag();
  // Own input until WinUI finishes restoring popup focus and the island
  // has hidden. Closing the popup can synchronously invoke the focus hook.
  closing_ = open_;
  fade_.Stop();
  const bool notify = std::exchange(open_, false);
  focus_loaded_.revoke();
  opened_ = false;
  images_ = nullptr;
  try {
    context_.glass.Place(surface_, {});
    popup_.IsOpen(false);
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "App menu popup could not close");
  }
  if (notify)
    try {
      context_.delegate.OnMenuClosed(request);
    } catch (...) {
      platform::WriteDefaultLog(LogLevel::kWarning,
                                "App menu closure could not be reported");
    }
  if (generation != generation_ || request != request_)
    return;
  if (!release || !closing_) {
    island_.Hide();
    if (generation == generation_)
      closing_ = false;
    return;
  }
  const auto finish = [this, weak = std::weak_ptr<int>(lifetime_), generation,
                       request] {
    if (!weak.expired() && generation == generation_ && request == request_) {
      closing_ = false;
      try {
        on_closed_();
      } catch (...) {
        platform::WriteDefaultLog(LogLevel::kWarning,
                                  "App menu input ownership could not end");
      }
    }
  };
  island_.Hide(finish);
  if (generation == generation_ && closing_ && !island_.IsClosing())
    finish();
}

void AppMenuPresenter::Separator() {
  const auto& t = kTokens.app_menu;
  Border line;
  line.Height(t.separator_width);
  line.Background(context_.brushes.menu_border);
  line.Margin({t.separator_margin_inline, t.separator_margin_block,
               t.separator_margin_inline, t.separator_margin_block});
  content_.Children().Append(line);
}

controls::PathIcon AppMenuPresenter::RoleIcon(const MenuItem& item) {
  if (!item.role_icon)
    return nullptr;
  try {
    auto icon = MakeMenuPathIcon(context_.icons, *item.role_icon);
    context_.icons.SetPathEnabled(icon, item.enabled);
    icon.Foreground(item.enabled ? context_.brushes.text
                                 : context_.brushes.menu_disabled);
    return icon;
  } catch (const winrt::hresult_error&) {
    return nullptr;
  }
}

void AppMenuPresenter::UpdateCommandIcon(NativeButton& button,
                                         const MenuItem& item) {
  const auto entry =
      std::ranges::find(command_images_, &button, &CommandImage::button);
  if (entry == command_images_.end())
    return;
  entry->id = item.icon;
  if (entry->fallback) {
    context_.icons.SetPathEnabled(entry->fallback, item.enabled);
    const auto& ink =
        item.enabled ? context_.brushes.text : context_.brushes.menu_disabled;
    if (entry->fallback.Foreground() != ink)
      entry->fallback.Foreground(ink);
  }
}

Button AppMenuPresenter::Command(const MenuItem& item,
                                 bool compact,
                                 bool show_shortcut,
                                 const xaml::UIElement& tile_icon,
                                 bool icon_only) {
  auto native = IconButton(
      context_.brushes, L"",
      winrt::to_hstring(item.metadata && !item.metadata->accessible_name.empty()
                            ? item.metadata->accessible_name
                            : item.label),
      [] {});
  LiveRow live{.button = native.get()};
  native->click = native->control.Click(
      winrt::auto_revoke,
      [this, row = native.get(), keep = item.keep_open,
       submenu = item.submenu >= 0,
       source = item.metadata ? item.metadata->source_command_id : 0,
       title = winrt::to_hstring(item.label)](auto&&, auto&&) {
        if (submenu) {
          Navigate(static_cast<std::size_t>(
                       winrt::unbox_value<std::int32_t>(row->control.Tag())),
                   row->label ? row->label.Text() : title, source);
          return;
        }
        const auto request = request_;
        context_.delegate.OnMenuCommand(request,
                                        static_cast<std::int32_t>(row->seen));
        if (!keep && open_ && request_ == request)
          Close();
        else if (keep && translation_ && open_ && request_ == request &&
                 path_.size() > 1) {
          const auto generation = generation_;
          const auto submenu = path_.back();
          (void)content_.DispatcherQueue().TryEnqueue(
              [this, weak = std::weak_ptr<int>(lifetime_), generation,
               submenu] {
                if (!weak.expired() && open_ && generation_ == generation &&
                    path_.size() > 1 && path_.back() == submenu)
                  Back();
              });
        }
      });
  const auto& t = kTokens.app_menu;
  const auto button = native->control;
  native->seen = static_cast<std::uint64_t>(item.command_id);
  if (item.submenu >= 0)
    button.Tag(winrt::box_value(item.submenu));
  button.Width(std::numeric_limits<double>::quiet_NaN());
  button.Height(std::numeric_limits<double>::quiet_NaN());
  button.MinWidth(0);
  button.MinHeight(app_ ? t.app_row_min_height : 0);
  button.Padding({compact ? t.control_padding_inline : t.row_padding_inline,
                  compact ? t.control_padding_block : t.row_padding_block,
                  compact ? t.control_padding_inline : t.row_padding_inline,
                  compact ? t.control_padding_block : t.row_padding_block});
  button.Margin(compact
                    ? UniformThickness(0)
                    : xaml::Thickness{t.row_margin_inline, t.row_margin_block,
                                      t.row_margin_inline, t.row_margin_block});
  SetChromeCorners(button, UniformCorners(t.row_radius));
  button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  button.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
  button.IsEnabled(item.enabled && item.type != MenuItemType::kTitle);
  if (!item.IsVisible())
    button.Visibility(xaml::Visibility::Collapsed);
  button.Opacity(item.enabled || item.role_icon ? 1 : t.disabled_opacity);
  xaml::Automation::AutomationProperties::SetAcceleratorKey(
      button, winrt::to_hstring(item.accelerator));
  if (!item.accelerator.empty()) {
    controls::ToolTipService::SetToolTip(
        button, winrt::box_value(winrt::to_hstring(item.label + " (" +
                                                   item.accelerator + ")")));
  }
  const auto make_shortcut = [&] {
    auto hint = Label(winrt::to_hstring(MenuShortcutLabel(item.accelerator,
                                                          shortcut_symbols_)),
                      t.shortcut_size);
    hint.FontFamily(media::FontFamily(winrt::to_hstring(t.shortcut_family)));
    hint.Foreground(context_.brushes.muted);
    hint.FlowDirection(xaml::FlowDirection::LeftToRight);
    hint.VerticalAlignment(xaml::VerticalAlignment::Center);
    xaml::Automation::AutomationProperties::SetAccessibilityView(
        hint, xaml::Automation::Peers::AccessibilityView::Raw);
    return hint;
  };
  const bool has_glyph = !item.glyph.empty();
  const auto glyph_text = winrt::to_hstring(item.glyph);
  const auto icon = [&]() -> xaml::UIElement {
    if (tile_icon)
      return tile_icon;
    if (const auto mapped = RoleIcon(item)) {
      Grid slot;
      slot.Width(t.icon_size);
      slot.Height(t.icon_size);
      slot.IsHitTestVisible(false);
      controls::Image image;
      image.Stretch(media::Stretch::Uniform);
      image.Visibility(xaml::Visibility::Collapsed);
      slot.Children().Append(mapped);
      slot.Children().Append(image);
      command_images_.push_back({native.get(), item.icon, image, mapped});
      return slot;
    }
    if (has_glyph) {
      auto glyph = Glyph(glyph_text, t.icon_size);
      glyph.Foreground(context_.brushes.text);
      return glyph;
    }
    if (item.icon) {
      controls::Image image;
      image.Width(t.icon_size);
      image.Height(t.icon_size);
      image.Source(context_.images.Get(item.icon, images_));
      command_images_.push_back({native.get(), item.icon, image});
      return image;
    }
    return nullptr;
  }();
  // A translation row's label is visible. Repeating it as a hover tooltip
  // covered the panel header; icon-only controls keep their tooltip.
  if (translation_ && !(compact && icon) && item.accelerator.empty())
    controls::ToolTipService::SetToolTip(button, nullptr);
  const auto make_label = [&] {
    auto label = Label(winrt::to_hstring(item.label), kTokens.type.size_small);
    native->label = label;
    live.label = label;
    label.Foreground(!item.enabled && item.role_icon
                         ? context_.brushes.menu_disabled
                         : context_.brushes.text);
    if (app_) {
      label.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
      label.VerticalAlignment(xaml::VerticalAlignment::Center);
    } else {
      label.TextWrapping(xaml::TextWrapping::Wrap);
    }
    return label;
  };
  if (compact) {
    button.HorizontalContentAlignment(xaml::HorizontalAlignment::Center);
    // Compact content is parented directly to the button. A XAML element
    // cannot also belong to the ordinary row's child collection.
    xaml::UIElement value = icon ? icon : make_label();
    // Tiles and the compact footer action show only their icon; the name
    // stays in the button's tooltip and accessible name.
    if (!icon_only && item.role_icon && icon && !item.label.empty()) {
      StackPanel labelled;
      labelled.Orientation(Orientation::Horizontal);
      labelled.Spacing(t.icon_gap);
      labelled.Children().Append(icon);
      labelled.Children().Append(make_label());
      value = labelled;
    }
    if (item.checked) {
      Grid selected;
      AddColumn(selected, 1, xaml::GridUnitType::Star);
      AddColumn(selected, 0, xaml::GridUnitType::Auto);
      selected.Children().Append(value);
      const auto mark = Glyph(L"\uE73E", t.icon_size);
      mark.Foreground(context_.brushes.text);
      mark.Margin({t.icon_gap, 0, 0, 0});
      Grid::SetColumn(mark, 1);
      selected.Children().Append(mark);
      button.Content(selected);
    } else {
      button.Content(value);
    }
    if (show_shortcut && !item.accelerator.empty()) {
      const auto content = button.Content().as<xaml::UIElement>();
      button.Content(nullptr);
      StackPanel keys;
      keys.Spacing(t.shortcut_stack_gap);
      keys.HorizontalAlignment(xaml::HorizontalAlignment::Center);
      content.as<xaml::FrameworkElement>().HorizontalAlignment(
          xaml::HorizontalAlignment::Center);
      keys.Children().Append(content);
      const auto hint = make_shortcut();
      hint.HorizontalAlignment(xaml::HorizontalAlignment::Center);
      keys.Children().Append(hint);
      button.Content(keys);
    }
  } else {
    Grid row;
    const bool status = item.type != MenuItemType::kTitle && item.metadata &&
                        !item.metadata->secondary_label.empty();
    // Translation notices are bordered title rows with a glyph. The other
    // translation rows omit the icon column.
    const bool callout =
        translation_ && item.type == MenuItemType::kTitle && icon;
    const bool flush = translation_ && !icon;
    AddColumn(row,
              (site_info_ && item.type == MenuItemType::kTitle) || flush ? 0
              : status ? kTokens.site_data_menu.status_icon_size
                       : t.icon_size,
              xaml::GridUnitType::Pixel);
    AddColumn(row, 1, xaml::GridUnitType::Star);
    AddColumn(row, 0, xaml::GridUnitType::Auto);
    const bool checkable = LiveRows() && (item.type == MenuItemType::kCheck ||
                                          item.type == MenuItemType::kRadio);
    if (item.checked || item.submenu >= 0 || checkable)
      AddColumn(row, 0, xaml::GridUnitType::Auto);
    row.ColumnSpacing(callout ? kTokens.translation.callout_icon_gap
                      : flush ? 0
                              : t.icon_gap);
    if (callout) {
      const auto& tr = kTokens.translation;
      icon.as<xaml::FrameworkElement>().VerticalAlignment(
          xaml::VerticalAlignment::Top);
      Outline(button, context_.brushes);
      SetChromeCorners(button, UniformCorners(tr.callout_radius));
      button.Padding(UniformThickness(tr.callout_padding));
      button.Margin({t.row_margin_inline, tr.callout_gap, t.row_margin_inline,
                     tr.callout_gap});
    }
    if (icon) {
      if (status) {
        Border circle;
        circle.Width(kTokens.site_data_menu.status_icon_size);
        circle.Height(kTokens.site_data_menu.status_icon_size);
        SetChromeCorners(
            circle,
            UniformCorners(kTokens.site_data_menu.status_icon_size / 2));
        circle.Background(context_.brushes.pill);
        icon.as<xaml::FrameworkElement>().HorizontalAlignment(
            xaml::HorizontalAlignment::Center);
        icon.as<xaml::FrameworkElement>().VerticalAlignment(
            xaml::VerticalAlignment::Center);
        circle.Child(icon);
        row.Children().Append(circle);
        button.Padding({0, kTokens.site_data_menu.section_padding, 0,
                        kTokens.site_data_menu.section_padding});
        button.Margin(UniformThickness(0));
      } else {
        row.Children().Append(icon);
      }
    }
    const auto label = make_label();
    Grid::SetColumn(label, 1);
    if (callout)
      label.FontWeight(kSemiBold);
    if (site_info_ || callout ||
        (item.metadata && !item.metadata->secondary_label.empty())) {
      StackPanel labels;
      labels.Children().Append(label);
      const auto detail =
          item.metadata ? item.metadata->secondary_label : std::string{};
      auto secondary =
          Label(winrt::to_hstring(detail), kTokens.type.size_small);
      secondary.Visibility(detail.empty() ? xaml::Visibility::Collapsed
                                          : xaml::Visibility::Visible);
      live.detail = secondary;
      secondary.Foreground(context_.brushes.muted);
      secondary.TextWrapping(xaml::TextWrapping::Wrap);
      if (callout)
        secondary.Margin({0, kTokens.translation.callout_detail_gap, 0, 0});
      labels.Children().Append(secondary);
      Grid::SetColumn(labels, 1);
      row.Children().Append(labels);
    } else {
      row.Children().Append(label);
    }
    if (!item.accelerator.empty()) {
      const auto accelerator = make_shortcut();
      Grid::SetColumn(accelerator, 2);
      row.Children().Append(accelerator);
    }
    if (item.checked || checkable) {
      const auto mark = Glyph(L"\uE73E", t.icon_size);
      mark.Visibility(item.checked ? xaml::Visibility::Visible
                                   : xaml::Visibility::Collapsed);
      live.mark = mark;
      mark.Foreground(context_.brushes.text);
      mark.Margin({t.icon_gap, 0, 0, 0});
      Grid::SetColumn(mark, 3);
      row.Children().Append(mark);
    }
    button.Content(row);
  }
  if (LiveRows() && item.metadata)
    live_rows_[item.metadata->source_command_id] = live;
  focus_targets_.push_back(button);
  buttons_.push_back(std::move(native));
  return button;
}

void AppMenuPresenter::Row(const MenuItem& item) {
  if (translation_ && item.type == MenuItemType::kTitle && item.glyph.empty()) {
    // Each dropdown has a label above it. Its accessible name
    // already includes this caption, so assistive technology skips it.
    const auto& tr = kTokens.translation;
    auto caption =
        Label(winrt::to_hstring(item.label), kTokens.type.size_small);
    caption.Foreground(context_.brushes.text);
    caption.TextWrapping(xaml::TextWrapping::Wrap);
    caption.Margin({kTokens.app_menu.row_margin_inline, tr.caption_gap_before,
                    kTokens.app_menu.row_margin_inline, tr.caption_gap_after});
    xaml::Automation::AutomationProperties::SetAccessibilityView(
        caption, xaml::Automation::Peers::AccessibilityView::Raw);
    if (const auto icon = RoleIcon(item)) {
      StackPanel caption_row;
      caption_row.Orientation(Orientation::Horizontal);
      caption_row.Spacing(kTokens.app_menu.icon_gap);
      caption_row.Margin(caption.Margin());
      caption.Margin({});
      caption_row.Children().Append(icon);
      caption_row.Children().Append(caption);
      content_.Children().Append(caption_row);
    } else {
      content_.Children().Append(caption);
    }
    return;
  }
  auto button = Command(item);
  if (item.type == MenuItemType::kSubmenu && item.submenu >= 0) {
    auto& native = *buttons_.back();
    if (!LiveRows()) {
      native.click.revoke();
      native.click =
          button.Click(winrt::auto_revoke,
                       [this, index = static_cast<std::size_t>(item.submenu),
                        title = winrt::to_hstring(item.label)](auto&&, auto&&) {
                         Navigate(index, title);
                       });
    }
    const auto grid = button.Content().as<Grid>();
    button.Tag(winrt::box_value(item.submenu));
    auto chevron = context_.icons.Path(
        translation_ ? IconRole::kChevronDown : IconRole::kChevronRight,
        kTokens.app_menu.icon_size, !translation_);
    chevron.Foreground(context_.brushes.muted);
    Grid::SetColumn(chevron, 3);
    grid.Children().Append(chevron);
    if (translation_) {
      chevron.Margin({kTokens.app_menu.icon_gap, 0, 0, 0});
      Outline(button, context_.brushes);
    }
  }
  content_.Children().Append(button);
}

void AppMenuPresenter::Controls(const MenuItem& item) {
  const auto& t = kTokens.app_menu;
  const auto controls =
      item.submenu >= 0 &&
              static_cast<std::size_t>(item.submenu) < tree_.menus.size()
          ? std::span<const MenuItem>(tree_.menus[item.submenu])
          : std::span<const MenuItem>{};
  // The zoom strip has a live reset command between decrease and increase.
  const bool zoom = app_ && item.type == MenuItemType::kControls &&
                    controls.size() == 4 && controls[1].keep_open &&
                    controls[1].metadata &&
                    controls[1].metadata->flags.Has(MenuMetadataFlag::kDynamic);
  if (zoom) {
    Grid row;
    row.Margin({t.row_margin_inline, 0, t.row_margin_inline, 0});
    AddColumn(row, 1, xaml::GridUnitType::Star);
    Grid heading;
    heading.Margin({t.row_padding_inline, 0, 0, 0});
    heading.ColumnSpacing(t.icon_gap);
    AddColumn(heading, t.icon_size, xaml::GridUnitType::Pixel);
    AddColumn(heading, 1, xaml::GridUnitType::Star);
    const auto mapped = RoleIcon(item);
    const auto icon =
        mapped ? mapped : context_.icons.Path(IconRole::kZoomIn, t.icon_size);
    if (!mapped)
      icon.Foreground(context_.brushes.text);
    xaml::Automation::AutomationProperties::SetAccessibilityView(
        icon, xaml::Automation::Peers::AccessibilityView::Raw);
    heading.Children().Append(icon);
    const auto host_label =
        !item.label.empty() ? std::string_view(item.label)
        : item.metadata     ? std::string_view(item.metadata->button_row_label)
                            : std::string_view{};
    auto label =
        Label(host_label.empty() ? zoom_text_ : winrt::to_hstring(host_label),
              kTokens.type.size_small);
    label.Foreground(context_.brushes.text);
    label.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    label.VerticalAlignment(xaml::VerticalAlignment::Center);
    Grid::SetColumn(label, 1);
    heading.Children().Append(label);
    row.Children().Append(heading);
    int column = 1;
    for (std::size_t index = 0; index < controls.size(); ++index) {
      if (!controls[index].IsVisible())
        continue;
      if (index == controls.size() - 1) {
        AddColumn(row, 0, xaml::GridUnitType::Auto);
        Border separator;
        separator.Background(context_.brushes.menu_border);
        separator.Width(t.separator_width);
        const auto margin = (t.zoom_fullscreen_gap - t.separator_width) / 2;
        separator.Margin({margin, t.separator_margin_block, margin,
                          t.separator_margin_block});
        Grid::SetColumn(separator, column++);
        row.Children().Append(separator);
      }
      AddColumn(row, 0, xaml::GridUnitType::Auto);
      auto button = Command(controls[index], true, false);
      if (index == 1)
        button.Padding({t.zoom_reset_padding_inline, t.control_padding_block,
                        t.zoom_reset_padding_inline, t.control_padding_block});
      Grid::SetColumn(button, column++);
      row.Children().Append(button);
    }
    content_.Children().Append(row);
    return;
  }
  if (item.label.empty() && item.submenu >= 0 &&
      static_cast<std::size_t>(item.submenu) < tree_.menus.size()) {
    Grid navigation;
    AddRow(navigation, 0, xaml::GridUnitType::Auto);
    int column = 0;
    for (const auto& child : tree_.menus[item.submenu]) {
      if (!child.IsVisible())
        continue;
      AddColumn(navigation, kTokens.site_data_menu.tile_width,
                xaml::GridUnitType::Pixel);
      const auto button =
          Command(child, /*compact=*/true, /*show_shortcut=*/false,
                  /*tile_icon=*/nullptr, /*icon_only=*/true);
      button.Height(kTokens.site_data_menu.tile_height);
      button.Padding(UniformThickness(0));
      if (auto glyph = button.Content().try_as<TextBlock>())
        glyph.FontSize(kTokens.site_data_menu.icon_size);
      Grid::SetColumn(button, column++);
      navigation.Children().Append(button);
    }
    content_.Children().Append(navigation);
    return;
  }
  Grid row;
  row.Margin({t.row_margin_inline, t.row_margin_block, t.row_margin_inline,
              t.row_margin_block});
  AddColumn(row, 1, xaml::GridUnitType::Star);
  auto label = Label(winrt::to_hstring(item.label), kTokens.type.size_small);
  label.Foreground(context_.brushes.text);
  label.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  label.Margin({t.row_padding_inline + (item.type == MenuItemType::kControls
                                            ? t.icon_size + t.icon_gap
                                            : 0),
                0, t.row_padding_inline, 0});
  std::size_t first_control = 0;
  if (item.type == MenuItemType::kControls && item.metadata &&
      !item.metadata->secondary_label.empty() && item.submenu >= 0 &&
      static_cast<std::size_t>(item.submenu) < tree_.menus.size() &&
      !tree_.menus[item.submenu].empty() &&
      tree_.menus[item.submenu].front().type == MenuItemType::kCheck) {
    auto toggle = tree_.menus[item.submenu].front();
    toggle.label = item.label;
    toggle.glyph = item.glyph;
    if (!toggle.metadata)
      toggle.metadata.emplace();
    toggle.metadata->secondary_label = item.metadata->secondary_label;
    auto button = Command(toggle);
    button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    button.Margin(UniformThickness(0));
    row.Children().Append(button);
    first_control = 1;
  } else if (const auto icon = RoleIcon(item)) {
    Grid heading;
    AddColumn(heading, t.icon_size, xaml::GridUnitType::Pixel);
    AddColumn(heading, 1, xaml::GridUnitType::Star);
    heading.ColumnSpacing(t.icon_gap);
    heading.Margin({t.row_padding_inline, 0, t.row_padding_inline, 0});
    label.Margin({});
    Grid::SetColumn(label, 1);
    heading.Children().Append(icon);
    heading.Children().Append(label);
    row.Children().Append(heading);
  } else {
    row.Children().Append(label);
  }
  if (item.submenu >= 0 &&
      static_cast<std::size_t>(item.submenu) < tree_.menus.size()) {
    int column = 1;
    for (const auto& child :
         std::span(tree_.menus[item.submenu]).subspan(first_control)) {
      if (!child.IsVisible())
        continue;
      AddColumn(row, 0, xaml::GridUnitType::Auto);
      if (child.type == MenuItemType::kSeparator) {
        Border line;
        line.Width(t.separator_width);
        line.Background(context_.brushes.menu_border);
        line.Margin({t.separator_margin_inline, t.separator_margin_block,
                     t.separator_margin_inline, t.separator_margin_block});
        Grid::SetColumn(line, column++);
        row.Children().Append(line);
      } else {
        const auto button = Command(child, true);
        if (item.type == MenuItemType::kHeader)
          button.Background(context_.brushes.pill);
        Grid::SetColumn(button, column++);
        row.Children().Append(button);
      }
    }
  }
  content_.Children().Append(row);
}

void AppMenuPresenter::Tiles(const MenuItem& item) {
  if (item.submenu < 0 ||
      static_cast<std::size_t>(item.submenu) >= tree_.menus.size())
    return;
  const auto& t = kTokens.site_data_menu;
  const auto columns = static_cast<int>(t.columns);
  Grid grid;
  grid.ColumnSpacing(t.gap);
  grid.RowSpacing(t.gap);
  grid.Margin({0, 0, 0, t.section_padding});
  for (int column = 0; column < columns; ++column)
    AddColumn(grid, t.tile_width, xaml::GridUnitType::Pixel);
  int index = 0;
  const auto menu = static_cast<std::size_t>(item.submenu);
  const bool reorderable =
      context_.delegate.CanMoveExtensionAction() &&
      std::ranges::any_of(tree_.menus[menu], [](const MenuItem& child) {
        return child.reorderable_extension && child.IsVisible();
      });
  for (const auto& child : tree_.menus[menu]) {
    if (!child.IsVisible())
      continue;
    if (index % columns == 0)
      AddRow(grid, t.tile_height, xaml::GridUnitType::Pixel);
    xaml::UIElement tile_icon{nullptr};
    if (child.glyph.empty()) {
      Grid visual;
      controls::Image image;
      image.Width(t.icon_size);
      image.Height(t.icon_size);
      auto fallback = context_.icons.Path(IconRole::kPlugPuzzle, t.icon_size);
      fallback.Foreground(context_.brushes.text);
      fallback.HorizontalAlignment(xaml::HorizontalAlignment::Center);
      fallback.VerticalAlignment(xaml::VerticalAlignment::Center);
      visual.Children().Append(image);
      visual.Children().Append(fallback);
      tile_images_.push_back(
          {menu, static_cast<std::size_t>(&child - tree_.menus[menu].data()),
           image, fallback});
      tile_icon = visual;
    }
    const auto button = Command(child, /*compact=*/true,
                                /*show_shortcut=*/false, tile_icon,
                                /*icon_only=*/true);
    button.Padding(UniformThickness(0));
    button.Height(t.tile_height);
    SetChromeCorners(button, UniformCorners(t.radius));
    button.Background(context_.brushes.pill);
    if (child.submenu >= 0 &&
        static_cast<std::size_t>(child.submenu) < tree_.menus.size()) {
      auto& native = *buttons_.back();
      const auto submenu = static_cast<std::size_t>(child.submenu);
      const auto& commands = tree_.menus[submenu];
      if (child.metadata &&
          child.metadata->flags.Has(MenuMetadataFlag::kActionableSubmenu) &&
          !commands.empty() &&
          commands.front().type == MenuItemType::kCommand) {
        native.click.revoke();
        native.click = button.Click(
            winrt::auto_revoke,
            [this, command = commands.front().command_id](auto&&, auto&&) {
              const auto request = request_;
              context_.delegate.OnMenuCommand(request, command);
              if (open_ && request_ == request)
                Close();
            });
      }
      native.right_tapped = button.RightTapped(
          winrt::auto_revoke,
          [this, submenu, title = winrt::to_hstring(child.label)](
              auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
            Navigate(submenu, title);
            args.Handled(true);
          });
    }
    if (auto glyph = button.Content().try_as<TextBlock>())
      glyph.FontSize(t.icon_size);
    if (auto image = button.Content().try_as<controls::Image>()) {
      image.Width(t.icon_size);
      image.Height(t.icon_size);
    }
    // The host's accessible name and tooltip remain on the native Button even
    // though its tile shows only an icon and optional notification badge.
    if (!child.badge.empty()) {
      Grid tile;
      const auto icon = button.Content().as<xaml::UIElement>();
      button.Content(nullptr);
      tile.Children().Append(icon);
      Border badge;
      badge.MinWidth(t.badge_size);
      badge.Height(t.badge_size);
      SetChromeCorners(badge, UniformCorners(t.section_padding));
      badge.Background(
          context_.brushes.high_contrast()
              ? context_.brushes.text
              : context_.brushes.For(child.badge_color.argb
                                         ? child.badge_color
                                         : Color{t.badge_background}));
      badge.HorizontalAlignment(xaml::HorizontalAlignment::Right);
      badge.VerticalAlignment(xaml::VerticalAlignment::Top);
      auto text = Label(winrt::to_hstring(child.badge), t.badge_font_size);
      text.Foreground(context_.brushes.high_contrast()
                          ? context_.brushes.menu_background
                          : context_.brushes.For(Color{t.badge_foreground}));
      text.Margin({t.section_padding, 0, t.section_padding, 0});
      badge.Child(text);
      tile.Children().Append(badge);
      button.Content(tile);
    }
    if (reorderable && child.reorderable_extension) {
      const auto id = child.reorderable_extension;
      button.AllowFocusOnInteraction(false);
      extension_tiles_.push_back({id, button});
      auto& native = *buttons_.back();
      if (child.submenu >= 0) {
        const auto current = [this, id, menu]() -> const MenuItem* {
          const auto& rows = tree_.menus[menu];
          const auto found =
              std::ranges::find(rows, id, &MenuItem::reorderable_extension);
          return found == rows.end() ? nullptr : &*found;
        };
        native.click.revoke();
        native.click = button.Click(winrt::auto_revoke, [this, current](
                                                            auto&&, auto&&) {
          const auto* tile = current();
          if (!tile || tile->submenu < 0 ||
              static_cast<std::size_t>(tile->submenu) >= tree_.menus.size())
            return;
          const auto& commands = tree_.menus[tile->submenu];
          if (commands.empty() || !commands.front().enabled)
            return;
          const auto request = request_;
          context_.delegate.OnMenuCommand(request, commands.front().command_id);
          if (open_ && request_ == request)
            Close();
        });
        native.right_tapped.revoke();
        native.right_tapped = button.RightTapped(
            winrt::auto_revoke,
            [this, current](
                auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
              args.Handled(true);
              if (const auto* tile = current(); tile && tile->submenu >= 0)
                Navigate(
                    static_cast<std::size_t>(tile->submenu),
                    winrt::to_hstring(tile->label),
                    tile->metadata ? tile->metadata->source_command_id : 0);
            });
      }
    }
    Grid::SetColumn(button, index % columns);
    Grid::SetRow(button, index / columns);
    grid.Children().Append(button);
    ++index;
  }
  if (index)
    content_.Children().Append(grid);
  if (reorderable) {
    extension_grid_menu_ = menu;
    extension_grid_columns_ = columns;
    extension_reorder_ =
        std::make_unique<ExtensionReorder>(context_, grid, false);
    extension_reorder_->SetTiles(extension_tiles_);
  }
}

void AppMenuPresenter::Section(const MenuItem& item) {
  const auto& t = kTokens.site_data_menu;
  Grid row;
  row.Margin({0, t.section_gap, 0, t.gap});
  AddColumn(row, 1, xaml::GridUnitType::Star);
  auto title = Label(winrt::to_hstring(item.label), kTokens.type.size_small);
  title.FontWeight(kSemiBold);
  title.Foreground(context_.brushes.text);
  if (translation_) {
    title.TextWrapping(xaml::TextWrapping::Wrap);
    active_title_ = title;
  }
  if (const auto icon = RoleIcon(item)) {
    StackPanel heading;
    heading.Orientation(Orientation::Horizontal);
    heading.Spacing(kTokens.app_menu.icon_gap);
    heading.Children().Append(icon);
    heading.Children().Append(title);
    row.Children().Append(heading);
  } else {
    row.Children().Append(title);
  }
  if (item.submenu >= 0 &&
      static_cast<std::size_t>(item.submenu) < tree_.menus.size()) {
    int column = 1;
    for (const auto& child : tree_.menus[item.submenu]) {
      if (!child.IsVisible())
        continue;
      AddColumn(row, 0, xaml::GridUnitType::Auto);
      const auto button = Command(child, true);
      button.Padding({t.section_padding, 0, t.section_padding, 0});
      button.Foreground(context_.brushes.muted);
      if (auto label = button.Content().try_as<TextBlock>())
        label.Foreground(context_.brushes.muted);
      Grid::SetColumn(button, column++);
      row.Children().Append(button);
    }
  }
  content_.Children().Append(row);
}

void AppMenuPresenter::Footer(const MenuItem& item) {
  if (item.submenu < 0 ||
      static_cast<std::size_t>(item.submenu) >= tree_.menus.size())
    return;
  const auto& t = kTokens.site_data_menu;
  const auto& children = tree_.menus[item.submenu];
  if (translation_) {
    // Group footer buttons at the end without a divider, with the default
    // action last. The default is marked by weight, not a different fill.
    StackPanel group;
    group.Orientation(Orientation::Horizontal);
    group.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    group.Spacing(t.gap);
    group.Margin({kTokens.app_menu.row_margin_inline, t.section_gap,
                  kTokens.app_menu.row_margin_inline, 0});
    for (const auto& child : children) {
      const auto button = Command(child, true);
      button.Height(t.tile_height);
      button.Padding({kTokens.translation.button_padding_inline, 0,
                      kTokens.translation.button_padding_inline, 0});
      button.Margin(UniformThickness(0));
      SetChromeCorners(button, UniformCorners(t.radius));
      Outline(button, context_.brushes);
      if (&child == &children.back())
        if (auto label = button.Content().try_as<TextBlock>())
          label.FontWeight(kSemiBold);
      group.Children().Append(button);
    }
    content_.Children().Append(group);
    return;
  }
  Border separator;
  separator.Height(kTokens.app_menu.separator_width);
  separator.Background(context_.brushes.menu_border);
  separator.Margin({0, t.section_gap, 0, t.gap});
  content_.Children().Append(separator);
  Grid row;
  row.ColumnSpacing(t.gap);
  int column = 0;
  for (const auto& child : children) {
    if (!child.IsVisible())
      continue;
    AddColumn(
        row, column == 0 ? 1 : 0,
        column == 0 ? xaml::GridUnitType::Star : xaml::GridUnitType::Auto);
    const bool trailing = column != 0;
    const auto button =
        Command(child, trailing, /*show_shortcut=*/true, /*tile_icon=*/nullptr,
                /*icon_only=*/trailing);
    button.Height(t.tile_height);
    button.Padding({t.gap, 0, t.gap, 0});
    button.Margin(UniformThickness(0));
    SetChromeCorners(button, UniformCorners(t.radius));
    button.Background(context_.brushes.pill);
    Grid::SetColumn(button, column++);
    row.Children().Append(button);
  }
  content_.Children().Append(row);
}

void AppMenuPresenter::Build(std::size_t index) {
  extension_reorder_.reset();
  extension_tiles_.clear();
  fade_.Stop();
  focus_loaded_.revoke();
  content_.Children().Clear();
  site_close_.reset();
  live_rows_.clear();
  active_title_ = nullptr;
  back_button_ = nullptr;
  focus_targets_.clear();
  command_images_.clear();
  buttons_.clear();
  tile_images_.clear();
  const bool site_header =
      site_info_ && path_.size() == 1 && index < tree_.menus.size() &&
      !tree_.menus[index].empty() &&
      tree_.menus[index].front().type == MenuItemType::kTitle;
  if (site_header) {
    Grid header;
    AddColumn(header, 1, xaml::GridUnitType::Star);
    AddColumn(header, 0, xaml::GridUnitType::Auto);
    active_title_ = Label(winrt::to_hstring(tree_.menus[index].front().label),
                          kTokens.type.size);
    active_title_.FontWeight(kSemiBold);
    active_title_.Foreground(context_.brushes.text);
    active_title_.TextWrapping(xaml::TextWrapping::Wrap);
    active_title_.VerticalAlignment(xaml::VerticalAlignment::Center);
    header.Children().Append(active_title_);
    site_close_ =
        PackButton(context_.icons, context_.brushes, IconRole::kClose,
                   winrt::to_hstring(kCloseSiteInfoLabel), [this] { Close(); });
    Grid::SetColumn(site_close_->control, 1);
    header.Children().Append(site_close_->control);
    header.Margin({kTokens.app_menu.row_padding_inline, 0,
                   kTokens.app_menu.row_padding_inline, 0});
    content_.Children().Append(header);
    Separator();
  }
  if (path_.size() > 1) {
    MenuItem back{
        .label = winrt::to_string(back_text_),
        .glyph = content_.FlowDirection() == xaml::FlowDirection::RightToLeft
                     ? "\uE72A"
                     : "\uE72B"};
    auto button = Command(back);
    back_button_ = button;
    auto& native = *buttons_.back();
    native.click.revoke();
    native.click =
        button.Click(winrt::auto_revoke, [this](auto&&, auto&&) { Back(); });
    content_.Children().Append(button);
    auto title = Label(titles_.back(), kTokens.type.size);
    active_title_ = title;
    title.Foreground(context_.brushes.text);
    title.Margin({kTokens.app_menu.row_padding_inline,
                  kTokens.app_menu.row_padding_block,
                  kTokens.app_menu.row_padding_inline,
                  kTokens.app_menu.row_padding_block});
    content_.Children().Append(title);
    Separator();
  }
  if (index < tree_.menus.size())
    for (const auto& item : tree_.menus[index]) {
      if (site_header && &item == &tree_.menus[index].front())
        continue;
      // Download and status rows toggle visibility as packs change. Keep
      // them parented so a status change cannot interrupt another control.
      if (!item.IsVisible() &&
          !(translation_ && path_.size() == 1 &&
            (item.type == MenuItemType::kCommand ||
             (item.type == MenuItemType::kTitle && !item.glyph.empty()))))
        continue;
      if (item.type == MenuItemType::kSeparator)
        Separator();
      else if (item.type == MenuItemType::kHeader ||
               item.type == MenuItemType::kControls)
        Controls(item);
      else if (item.type == MenuItemType::kGrid)
        Tiles(item);
      else if (item.type == MenuItemType::kSection)
        Section(item);
      else if (item.type == MenuItemType::kFooter)
        Footer(item);
      else
        Row(item);
    }
  RefreshImages(images_);
}

bool AppMenuPresenter::HasTileImage(std::size_t menu, std::size_t row) const {
  return std::ranges::any_of(tile_images_, [=](const auto& tile) {
    return tile.menu == menu && tile.row == row;
  });
}

void AppMenuPresenter::RefreshImages(const ImageStore* images) {
  images_ = images;
  for (const auto& entry : command_images_) {
    const auto source = context_.images.Get(entry.id, images);
    if (entry.image.Source() != source)
      entry.image.Source(source);
    if (entry.fallback) {
      const auto image =
          source ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
      const auto fallback =
          source ? xaml::Visibility::Collapsed : xaml::Visibility::Visible;
      if (entry.image.Visibility() != image)
        entry.image.Visibility(image);
      if (entry.fallback.Visibility() != fallback)
        entry.fallback.Visibility(fallback);
    }
  }
  for (const auto& tile : tile_images_) {
    const auto source =
        context_.images.Get(tree_.menus[tile.menu][tile.row].icon, images);
    if (tile.image.Source() != source)
      tile.image.Source(source);
    const auto empty =
        source ? xaml::Visibility::Collapsed : xaml::Visibility::Visible;
    if (tile.fallback.Visibility() != empty)
      tile.fallback.Visibility(empty);
  }
}

void AppMenuPresenter::Navigate(std::size_t index,
                                winrt::hstring title,
                                std::int32_t source_command) noexcept {
  try {
    if (index >= tree_.menus.size())
      return;
    ++generation_;
    if (LiveRows() && !path_.empty())
      for (const auto& item : tree_.menus[path_.back()])
        if (item.submenu == static_cast<int>(index) && item.metadata) {
          source_command = item.metadata->source_command_id;
          title = winrt::to_hstring(SubviewTitle(item, translation_));
          break;
        }
    if (translation_ && !source_command)
      for (const auto& menu : tree_.menus) {
        const auto found = std::ranges::find(
            menu, static_cast<std::int32_t>(index), &MenuItem::submenu);
        if (found != menu.end() && found->metadata) {
          source_command = found->metadata->source_command_id;
          title = winrt::to_hstring(SubviewTitle(*found, translation_));
          break;
        }
      }
    path_.push_back(index);
    path_commands_.push_back(source_command);
    titles_.push_back(std::move(title));
    Build(index);
    Reposition();
    scroll_.ChangeView(
        nullptr, winrt::box_value(0.0).as<foundation::IReference<double>>(),
        nullptr, true);
    FocusFirst();
    fade_.Play(content_, context_.motion, context_.brushes.high_contrast());
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kError, "Menu subview could not open");
  }
}

void AppMenuPresenter::Back() noexcept {
  try {
    if (path_.size() < 2)
      return;
    ++generation_;
    const auto previous = path_commands_.back();
    path_.pop_back();
    if (!path_commands_.empty())
      path_commands_.pop_back();
    titles_.pop_back();
    Build(path_.back());
    Reposition();
    const auto restored =
        translation_ ? live_rows_.find(previous) : live_rows_.end();
    if (restored != live_rows_.end() &&
        restored->second.button->control.IsEnabled())
      Focus(restored->second.button->control);
    else
      FocusFirst();
    fade_.Play(content_, context_.motion, context_.brushes.high_contrast());
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kError, "Menu subview could not close");
  }
}

void AppMenuPresenter::Focus(const Button& button) {
  if (!open_ || !popup_.IsOpen())
    return;
  focus_loaded_.revoke();
  if (button.IsLoaded())
    button.Focus(xaml::FocusState::Programmatic);
  else
    focus_loaded_ = button.Loaded(
        winrt::auto_revoke, [this, weak = std::weak_ptr<int>(lifetime_),
                             generation = generation_, button](auto&&, auto&&) {
          if (!weak.expired() && generation == generation_ && open_ &&
              popup_.IsOpen() && button.IsEnabled() &&
              button.Visibility() == xaml::Visibility::Visible)
            button.Focus(xaml::FocusState::Programmatic);
        });
}

void AppMenuPresenter::FocusFirst() {
  const auto first =
      std::ranges::find_if(focus_targets_, [](const auto& button) {
        return button.IsEnabled() &&
               button.Visibility() == xaml::Visibility::Visible;
      });
  if (first == focus_targets_.end())
    return;
  Focus(*first);
}

void AppMenuPresenter::Key(const xaml::Input::KeyRoutedEventArgs& args) {
  using winrt::Windows::System::VirtualKey;
  if (args.Key() == VirtualKey::Escape) {
    if (IsExtensionDragging())
      CancelExtensionDrag();
    else
      Close();
    args.Handled(true);
    return;
  }
  const auto focused_tile =
      xaml::Input::FocusManager::GetFocusedElement(content_.XamlRoot())
          .try_as<Button>();
  const auto tile_grid =
      focused_tile
          ? media::VisualTreeHelper::GetParent(focused_tile).try_as<Grid>()
          : nullptr;
  if (tile_grid &&
      tile_grid.ColumnDefinitions().Size() ==
          static_cast<std::uint32_t>(kTokens.site_data_menu.columns) &&
      tile_grid.RowDefinitions().Size() > 0 &&
      (args.Key() == VirtualKey::Left || args.Key() == VirtualKey::Right ||
       args.Key() == VirtualKey::Up || args.Key() == VirtualKey::Down)) {
    const bool horizontal =
        args.Key() == VirtualKey::Left || args.Key() == VirtualKey::Right;
    const bool rtl =
        content_.FlowDirection() == xaml::FlowDirection::RightToLeft;
    const int step =
        horizontal ? ((args.Key() == VirtualKey::Left) != rtl ? -1 : 1)
                   : (args.Key() == VirtualKey::Up
                          ? -static_cast<int>(kTokens.site_data_menu.columns)
                          : static_cast<int>(kTokens.site_data_menu.columns));
    auto index = Grid::GetRow(focused_tile) *
                     static_cast<int>(kTokens.site_data_menu.columns) +
                 Grid::GetColumn(focused_tile) + step;
    const auto columns = static_cast<int>(kTokens.site_data_menu.columns);
    const auto children = tile_grid.Children();
    const auto count = static_cast<int>(children.Size());
    // Reordered extension tiles move by grid cell, not by child index, so
    // find the tile that occupies the visual cell.
    const auto tile_at = [&](int cell) -> Button {
      for (const auto& child : children)
        if (const auto element = child.try_as<xaml::FrameworkElement>();
            element &&
            Grid::GetRow(element) * columns + Grid::GetColumn(element) == cell)
          return child.try_as<Button>();
      return nullptr;
    };
    while (index >= 0 && index < count) {
      const auto target = tile_at(index);
      if (target && target.IsEnabled()) {
        target.Focus(xaml::FocusState::Keyboard);
        args.Handled(true);
        return;
      }
      index += step;
    }
    if (horizontal) {
      args.Handled(true);
      return;
    }
  }
  const bool rtl = content_.FlowDirection() == xaml::FlowDirection::RightToLeft;
  if (args.Key() == (rtl ? VirtualKey::Right : VirtualKey::Left) &&
      path_.size() > 1) {
    Back();
    args.Handled(true);
    return;
  }
  if (args.Key() == (rtl ? VirtualKey::Left : VirtualKey::Right)) {
    const auto focused =
        xaml::Input::FocusManager::GetFocusedElement(content_.XamlRoot())
            .try_as<Button>();
    if (focused && focused.Tag()) {
      const auto index = winrt::unbox_value<std::int32_t>(focused.Tag());
      const auto& items = tree_.menus[path_.back()];
      const auto entry = std::ranges::find(items, index, &MenuItem::submenu);
      Navigate(
          static_cast<std::size_t>(index),
          entry == items.end() ? back_text_ : winrt::to_hstring(entry->label));
      args.Handled(true);
    }
    return;
  }
  if (args.Key() != VirtualKey::Up && args.Key() != VirtualKey::Down)
    return;
  const auto focused =
      xaml::Input::FocusManager::GetFocusedElement(content_.XamlRoot());
  const auto found = std::ranges::find(focus_targets_, focused);
  const auto count = static_cast<std::ptrdiff_t>(focus_targets_.size());
  if (!count)
    return;
  auto index =
      found == focus_targets_.end() ? 0 : found - focus_targets_.begin();
  const auto step = args.Key() == VirtualKey::Up ? -1 : 1;
  for (std::ptrdiff_t tries = 0; tries < count; ++tries) {
    index = (index + step + count) % count;
    if (focus_targets_[index].IsEnabled() &&
        focus_targets_[index].Visibility() == xaml::Visibility::Visible) {
      focus_targets_[index].Focus(xaml::FocusState::Keyboard);
      break;
    }
  }
  args.Handled(true);
}

bool AppMenuPresenter::RefreshLiveRows(const MenuTree& tree) {
  const auto focused =
      popup_.IsOpen() && content_.XamlRoot()
          ? xaml::Input::FocusManager::GetFocusedElement(content_.XamlRoot())
          : foundation::IInspectable{nullptr};
  bool replace_focus = false;
  if (tree.menus.size() != tree_.menus.size())
    return false;
  for (std::size_t menu = 0; menu < tree.menus.size(); ++menu) {
    if (tree.menus[menu].size() != tree_.menus[menu].size())
      return false;
    for (std::size_t index = 0; index < tree.menus[menu].size(); ++index) {
      const auto& next = tree.menus[menu][index];
      const auto& old = tree_.menus[menu][index];
      if (next.type != old.type || next.submenu != old.submenu ||
          next.keep_open != old.keep_open || next.glyph != old.glyph ||
          next.role_icon != old.role_icon ||
          (next.icon != old.icon && !next.role_icon && next.glyph.empty() &&
           !HasTileImage(menu, index)) ||
          !next.metadata || !old.metadata ||
          next.metadata->source_command_id != old.metadata->source_command_id)
        return false;
      if (next.IsVisible() && !old.IsVisible() &&
          !live_rows_.contains(next.metadata->source_command_id) &&
          (menu == path_.back() ||
           (translation_ && path_.size() == 1 &&
            std::ranges::any_of(tree.menus.front(),
                                [menu](const MenuItem& row) {
                                  return row.type == MenuItemType::kFooter &&
                                         row.submenu == static_cast<int>(menu);
                                }))))
        return false;
    }
  }
  for (const auto& menu : tree.menus)
    for (const auto& item : menu) {
      const auto found = live_rows_.find(item.metadata->source_command_id);
      if (found == live_rows_.end())
        continue;
      auto& row = found->second;
      replace_focus |= row.button->control == focused &&
                       (!item.IsVisible() || !item.enabled);
      row.button->seen = static_cast<std::uint64_t>(item.command_id);
      row.button->control.IsEnabled(item.enabled &&
                                    item.type != MenuItemType::kTitle);
      row.button->control.Opacity(item.enabled || item.role_icon
                                      ? 1
                                      : kTokens.app_menu.disabled_opacity);
      UpdateCommandIcon(*row.button, item);
      if (row.label && item.role_icon) {
        const auto& ink = item.enabled ? context_.brushes.text
                                       : context_.brushes.menu_disabled;
        if (row.label.Foreground() != ink)
          row.label.Foreground(ink);
      }
      row.button->control.Visibility(item.IsVisible()
                                         ? xaml::Visibility::Visible
                                         : xaml::Visibility::Collapsed);
      if (item.submenu >= 0)
        row.button->control.Tag(winrt::box_value(item.submenu));
      if (row.label && row.label.Text() != winrt::to_hstring(item.label))
        row.label.Text(winrt::to_hstring(item.label));
      if (row.detail) {
        const auto text = winrt::to_hstring(item.metadata->secondary_label);
        if (row.detail.Text() != text)
          row.detail.Text(text);
        row.detail.Visibility(text.empty() ? xaml::Visibility::Collapsed
                                           : xaml::Visibility::Visible);
      }
      if (row.mark)
        row.mark.Visibility(item.checked ? xaml::Visibility::Visible
                                         : xaml::Visibility::Collapsed);
      Accessible(row.button->control,
                 winrt::to_hstring(item.metadata->accessible_name.empty()
                                       ? item.label
                                       : item.metadata->accessible_name));
    }
  if (active_title_ && !titles_.empty())
    active_title_.Text(path_.size() == 1 && !tree.menus.front().empty()
                           ? winrt::to_hstring(tree.menus.front().front().label)
                           : titles_.back());
  tree_ = tree;
  if (replace_focus)
    FocusFirst();
  return true;
}

bool AppMenuPresenter::RefreshExtensionTiles(const MenuTree& tree) {
  const auto menu = extension_grid_menu_;
  if (!extension_reorder_ || path_.size() != 1 || menu >= tree.menus.size() ||
      menu >= tree_.menus.size())
    return false;
  const auto& old_rows = tree_.menus[menu];
  const auto& rows = tree.menus[menu];
  if (old_rows.size() != rows.size())
    return false;
  const auto same_display = [](const MenuItem& a, const MenuItem& b) {
    return a.type == b.type && a.IsVisible() == b.IsVisible() &&
           a.enabled == b.enabled && a.checked == b.checked &&
           a.keep_open == b.keep_open && a.label == b.label &&
           a.accelerator == b.accelerator && a.glyph == b.glyph &&
           a.role_icon == b.role_icon && a.badge == b.badge &&
           a.badge_color == b.badge_color &&
           a.reorderable_extension == b.reorderable_extension;
  };
  const auto same_group = [&](std::size_t index) {
    if (index >= tree.menus.size() || index >= tree_.menus.size())
      return false;
    const auto same_row = [&](const MenuItem& a, const MenuItem& b) {
      return same_display(a, b) && a.submenu == b.submenu &&
             a.command_id == b.command_id && a.icon == b.icon;
    };
    return std::ranges::equal(tree_.menus[index], tree.menus[index], same_row);
  };
  const auto root = path_.front();
  if (!same_group(root))
    return false;
  for (const auto& row : tree.menus[root]) {
    if (row.submenu >= 0 && static_cast<std::size_t>(row.submenu) != menu &&
        !same_group(static_cast<std::size_t>(row.submenu)))
      return false;
  }

  bool reordered = false;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const auto& next = rows[i];
    const auto id = next.reorderable_extension;
    if (!id) {
      if (!same_display(next, old_rows[i]) ||
          next.command_id != old_rows[i].command_id ||
          next.submenu != old_rows[i].submenu || next.icon != old_rows[i].icon)
        return false;
      continue;
    }
    const auto old =
        std::ranges::find(old_rows, id, &MenuItem::reorderable_extension);
    if (old == old_rows.end() || !same_display(next, *old))
      return false;
    reordered |= old != old_rows.begin() + i;
  }
  if (!reordered)
    return false;

  int position = 0;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const auto& row = rows[i];
    if (!row.IsVisible())
      continue;
    if (const auto tile =
            std::ranges::find(extension_tiles_, row.reorderable_extension,
                              &ExtensionReorder::Tile::id);
        tile != extension_tiles_.end()) {
      Grid::SetColumn(tile->button, position % extension_grid_columns_);
      Grid::SetRow(tile->button, position / extension_grid_columns_);
    }
    ++position;
  }
  for (auto& image : tile_images_) {
    if (image.menu != menu)
      continue;
    const auto id = old_rows[image.row].reorderable_extension;
    if (id) {
      const auto item =
          std::ranges::find(rows, id, &MenuItem::reorderable_extension);
      image.row = static_cast<std::size_t>(item - rows.begin());
    }
  }
  std::ranges::sort(extension_tiles_, {}, [&](const auto& tile) {
    return Grid::GetRow(tile.button) * extension_grid_columns_ +
           Grid::GetColumn(tile.button);
  });
  // Keep sequential focus order in visual order: the extension tiles' slots
  // in focus_targets_ take the tiles in their new order.
  auto next_tile = extension_tiles_.begin();
  for (auto& target : focus_targets_) {
    if (next_tile == extension_tiles_.end())
      break;
    if (std::ranges::contains(extension_tiles_, target,
                              &ExtensionReorder::Tile::button))
      target = (next_tile++)->button;
  }
  extension_reorder_->SetTiles(extension_tiles_);
  tree_ = tree;
  context_.hover_changed();
  return true;
}

bool AppMenuPresenter::RefreshInPlace(const MenuTree& tree) {
  if (RefreshExtensionTiles(tree))
    return true;
  if (LiveRows())
    return RefreshLiveRows(tree);
  if (tree.menus.size() != tree_.menus.size())
    return false;
  for (std::size_t menu = 0; menu < tree.menus.size(); ++menu) {
    // Only the text of live, inline commands can change without changing
    // the control's template. In particular, the reset button shows the
    // current zoom percentage as its label.
    const bool inline_controls =
        std::ranges::any_of(tree_.menus.front(), [menu](const MenuItem& item) {
          return item.type == MenuItemType::kControls &&
                 item.submenu == static_cast<int>(menu);
        });
    const auto& previous = tree_.menus[menu];
    const auto& next = tree.menus[menu];
    if (previous.size() != next.size())
      return false;
    for (std::size_t index = 0; index < next.size(); ++index) {
      const auto& a = previous[index];
      const auto& b = next[index];
      const auto accessible = [](const MenuItem& item) -> std::string_view {
        return item.metadata ? item.metadata->accessible_name
                             : std::string_view{};
      };
      const auto secondary = [](const MenuItem& item) -> std::string_view {
        return item.metadata ? item.metadata->secondary_label
                             : std::string_view{};
      };
      const bool live_inline_label =
          inline_controls && a.type == MenuItemType::kCommand && a.keep_open &&
          a.metadata && b.metadata &&
          a.metadata->source_command_id == b.metadata->source_command_id;
      const bool icon_shape_changed =
          !a.role_icon && a.glyph.empty() &&
          static_cast<bool>(a.icon) != static_cast<bool>(b.icon);
      if (a.command_id != b.command_id || a.type != b.type ||
          a.submenu != b.submenu || a.keep_open != b.keep_open ||
          a.checked != b.checked || a.IsVisible() != b.IsVisible() ||
          (!live_inline_label &&
           (a.label != b.label || accessible(a) != accessible(b))) ||
          a.accelerator != b.accelerator ||
          (icon_shape_changed && !HasTileImage(menu, index)) ||
          a.glyph != b.glyph || a.role_icon != b.role_icon ||
          a.badge != b.badge || a.badge_color != b.badge_color ||
          secondary(a) != secondary(b))
        return false;
    }
  }
  // Enabled-state publications are common while a menu is open. Updating the
  // live button avoids resetting its pointer tracking and keyboard focus.
  for (std::size_t menu = 0; menu < tree.menus.size(); ++menu)
    for (std::size_t index = 0; index < tree.menus[menu].size(); ++index) {
      const auto& item = tree.menus[menu][index];
      const auto& old = tree_.menus[menu][index];
      const bool icon_changed = item.icon != old.icon;
      const auto name = [](const MenuItem& row) -> std::string_view {
        return row.metadata && !row.metadata->accessible_name.empty()
                   ? row.metadata->accessible_name
                   : row.label;
      };
      const bool text_changed =
          item.label != old.label || name(item) != name(old);
      if (!text_changed && !icon_changed && item.enabled == old.enabled)
        continue;
      for (const auto& button : buttons_) {
        if (button->seen != static_cast<std::uint64_t>(item.command_id))
          continue;
        if (icon_changed || (item.role_icon && item.enabled != old.enabled))
          UpdateCommandIcon(*button, item);
        if (item.enabled != old.enabled) {
          button->control.IsEnabled(item.enabled &&
                                    item.type != MenuItemType::kTitle);
          button->control.Opacity(item.enabled || item.role_icon
                                      ? 1
                                      : kTokens.app_menu.disabled_opacity);
          if (button->label && item.role_icon) {
            button->label.Foreground(item.enabled
                                         ? context_.brushes.text
                                         : context_.brushes.menu_disabled);
          }
        }
        if (text_changed) {
          SetButtonText(*button, winrt::to_hstring(name(item)));
          if (button->label)
            button->label.Text(winrt::to_hstring(item.label));
          if (!item.accelerator.empty())
            SetToolTip(
                button->control,
                winrt::to_hstring(item.label + " (" + item.accelerator + ")"));
        }
      }
    }
  tree_ = tree;
  return true;
}

void AppMenuPresenter::Show(std::uint32_t request,
                            const MenuTree& tree,
                            Rect anchor,
                            const ImageStore& images,
                            Rect viewport,
                            float scale,
                            xaml::ElementTheme theme,
                            xaml::FlowDirection direction,
                            bool site_info,
                            bool translation,
                            bool app) {
  app_ = app;
  site_info_ = site_info;
  translation_ = translation;
  scroll_.VerticalScrollBarVisibility(translation_ || app_
                                          ? ScrollBarVisibility::Hidden
                                          : ScrollBarVisibility::Auto);
  const bool refresh = open_ && request == request_;
  bool path_changed = false;
  if (refresh && LiveRows()) {
    std::size_t retained = 1;
    for (std::size_t step = 1; step < path_commands_.size(); ++step) {
      if (path_[step - 1] >= tree.menus.size())
        break;
      const auto& parent = tree.menus[path_[step - 1]];
      const auto matches = [&](const MenuItem& item) {
        return item.metadata && item.IsVisible() && item.submenu >= 0 &&
               item.metadata->source_command_id == path_commands_[step];
      };
      const auto find = [&](const auto& items) -> const MenuItem* {
        const auto found = std::ranges::find_if(items, matches);
        return found == items.end() ? nullptr : &*found;
      };
      const MenuItem* found = find(parent);
      if (!found && translation_) {
        for (const auto& item : parent) {
          if (item.type == MenuItemType::kSection && item.submenu >= 0 &&
              static_cast<std::size_t>(item.submenu) < tree.menus.size()) {
            if ((found = find(tree.menus[item.submenu])))
              break;
          }
        }
      }
      if (!found)
        break;
      const auto index = static_cast<std::size_t>(found->submenu);
      path_changed |= path_[step] != index;
      path_[step] = index;
      titles_[step] = winrt::to_hstring(SubviewTitle(*found, translation_));
      ++retained;
    }
    path_changed |= retained != path_.size();
    path_.resize(retained);
    path_commands_.resize(retained);
    titles_.resize(retained);
  }
  if (refresh && !path_changed && RefreshInPlace(tree)) {
    RefreshImages(&images);
    anchor_ = anchor;
    Update(viewport, scale, theme, direction);
    return;
  }
  std::optional<std::uint64_t> focused_command;
  std::optional<std::int32_t> focused_source;
  bool focused_back = false;
  if (refresh && popup_.IsOpen() && content_.XamlRoot()) {
    const auto focused =
        xaml::Input::FocusManager::GetFocusedElement(content_.XamlRoot());
    focused_back = back_button_ && back_button_ == focused;
    if (LiveRows())
      for (const auto& [source, row] : live_rows_)
        if (row.button && row.button->control == focused) {
          focused_source = source;
          break;
        }
    for (const auto& button : buttons_)
      if (button->control == focused) {
        focused_command = button->seen;
        break;
      }
  }
  if (!refresh) {
    Close(false);
    path_ = {0};
    path_commands_ = {0};
    titles_ = {L""};
  }
  images_ = &images;
  request_ = request;
  tree_ = tree;
  tiled_ = std::ranges::any_of(tree_.menus.front(), [](const MenuItem& item) {
    return item.type == MenuItemType::kGrid;
  });
  const bool navigation =
      std::ranges::any_of(tree_.menus.front(), [](const MenuItem& item) {
        return item.type == MenuItemType::kControls && item.label.empty();
      });
  SetChromeCorners(surface_,
                   UniformCorners(tiled_ || (navigation && !app_)
                                      ? kTokens.site_data_menu.panel_radius
                                      : kTokens.menu.radius));
  surface_.Padding(UniformThickness(app_ ? kTokens.app_menu.app_frame_padding
                                    : tiled_ ? kTokens.site_data_menu.gap
                                             : kTokens.menu.padding));
  surface_.BorderThickness(
      UniformThickness(tiled_ ? kTokens.site_data_menu.border_width
                              : kTokens.menu.border_width));
  content_.FlowDirection(direction);
  content_.RequestedTheme(theme);
  anchor_ = anchor;
  Build(path_.back());
  open_ = true;
  EnsureOwner();
  Update(viewport, scale, theme, direction);
  if (refresh) {
    if (LiveRows()) {
      if (focused_back && back_button_) {
        Focus(back_button_);
        return;
      }
      const auto found =
          focused_source ? live_rows_.find(*focused_source) : live_rows_.end();
      if (found != live_rows_.end() &&
          found->second.button->control.IsEnabled() &&
          found->second.button->control.Visibility() ==
              xaml::Visibility::Visible)
        Focus(found->second.button->control);
      else if (focused_source || focused_back)
        FocusFirst();
      return;
    }
    if (focused_command)
      for (const auto& button : buttons_)
        if (button->seen == *focused_command) {
          Focus(button->control);
          break;
        }
    return;
  }
  OpenWhenLoaded();
}

void AppMenuPresenter::EnsureOwner() {
  if (attached_)
    return;
  island_.Ensure();
  const auto& root = island_.Root();
  context_.brushes.Install(root);
  root.Children().Append(popup_);
  attached_ = true;
  const std::weak_ptr<int> weak = lifetime_;
  owner_loaded_ = root.Loaded(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
    if (!weak.expired())
      OpenWhenLoaded();
  });
  owner_sized_ =
      root.SizeChanged(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
        if (!weak.expired())
          OpenWhenLoaded();
      });
}

void AppMenuPresenter::Update(Rect viewport,
                              float scale,
                              xaml::ElementTheme theme,
                              xaml::FlowDirection direction) {
  if (!open_)
    return;
  if (viewport.empty()) {
    Close();
    return;
  }
  const bool changed_direction = content_.FlowDirection() != direction;
  content_.FlowDirection(direction);
  content_.RequestedTheme(theme);
  surface_.RequestedTheme(theme);
  popup_.RequestedTheme(theme);
  surface_.Background(context_.brushes.menu_background);
  popup_.SystemBackdrop(material_.For(context_.brushes.menu_backdrop_enabled(),
                                      context_.brushes.menu_material(),
                                      context_.brushes.dark()));
  if (changed_direction)
    Build(path_.back());
  scale_ = scale;
  island_.Show(viewport, scale, theme);
  OpenWhenLoaded();
}

void AppMenuPresenter::Reanchor(Rect anchor) {
  if (!open_ || anchor_ == anchor)
    return;
  anchor_ = anchor;
  Reposition();
}

void AppMenuPresenter::Reposition() noexcept {
  if (!open_ || positioning_)
    return;
  positioning_ = true;
  struct PositionScope {
    bool& active;
    ~PositionScope() { active = false; }
  } scope{positioning_};
  try {
    if (!island_.IsReady())
      return;
    const auto client = island_.ClientBounds();
    const auto viewport =
        app_ ? DisplayWorkArea(parent_, anchor_, scale_, client) : client;
    const auto available = PopupViewport(viewport);
    if (available.empty()) {
      Close();
      return;
    }
    const auto padding = surface_.Padding();
    const auto border = surface_.BorderThickness();
    const float inline_inset = static_cast<float>(padding.Left + padding.Right +
                                                  border.Left + border.Right);
    const float block_inset = static_cast<float>(padding.Top + padding.Bottom +
                                                 border.Top + border.Bottom);
    surface_.Width(
        site_info_
            ? std::min<double>(kTokens.site_info_menu.width, available.width)
        : translation_
            ? std::min<double>(kTokens.translation.panel_width, available.width)
        : tiled_ ? std::min<double>(kTokens.site_data_menu.panel_width,
                                    available.width)
                 : std::numeric_limits<double>::quiet_NaN());
    surface_.MaxWidth(available.width);
    surface_.MaxHeight(available.height);
    scroll_.MaxWidth(std::max(0.0f, available.width - inline_inset));
    scroll_.MaxHeight(std::max(0.0f, available.height - block_inset));
    surface_.Measure({available.width, available.height});
    const auto desired = surface_.DesiredSize();
    const bool right_to_left =
        content_.FlowDirection() == xaml::FlowDirection::RightToLeft;
    const auto frame =
        tiled_ ? PlaceSiteToolsPopup(client, anchor_,
                                     {desired.Width, desired.Height},
                                     right_to_left)
               : PlaceAnchoredPopup(viewport, anchor_,
                                    {desired.Width, desired.Height},
                                    right_to_left, kTokens, app_);
    if (frame.empty()) {
      Close();
      return;
    }
    surface_.Background(context_.glass.For(
        surface_, GlassRole::kMenu, context_.brushes.menu_background,
        static_cast<float>(surface_.CornerRadius().TopLeft)));
    context_.glass.Place(surface_, frame);
    frame_ = frame;
    surface_.Width(frame.width);
    surface_.MaxHeight(frame.height);
    scroll_.MaxWidth(std::max(0.0f, frame.width - inline_inset));
    scroll_.MaxHeight(std::max(0.0f, frame.height - block_inset));
    popup_.HorizontalOffset(frame.x - client.x);
    popup_.VerticalOffset(frame.y - client.y);
  } catch (...) {
    Close();
    platform::WriteDefaultLog(
        LogLevel::kError, "App menu could not be positioned inside the window");
  }
}

void AppMenuPresenter::OpenWhenLoaded() noexcept {
  if (!open_)
    return;
  try {
    if (!island_.IsReady())
      return;
    Reposition();
    if (open_ && !popup_.IsOpen())
      PreparePopupTypography(popup_,
                             popup_.Child().try_as<xaml::FrameworkElement>());
    popup_.IsOpen(true);
    if (open_)
      island_.Raise();
  } catch (...) {
    Close();
    platform::WriteDefaultLog(LogLevel::kError, "App menu could not open");
  }
}
}  // namespace kr::win
