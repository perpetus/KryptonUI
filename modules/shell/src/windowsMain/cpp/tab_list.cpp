#include "tab_list.hpp"

#include <windows.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.System.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <format>
#include <iterator>
#include <limits>
#include <optional>
#include <utility>

#include "icon_view.hpp"
#include "krypton/ui/core/env.hpp"
#include "krypton/ui/layout/horizontal_layout.hpp"
#include "krypton/ui/platform/platform.hpp"
#include "krypton/ui/presentation/folder_layout.hpp"
#include "live_folder_editor.hpp"
#include "native_appearance.hpp"
#include "native_input.hpp"
#include "native_typography.hpp"
#include "tab_preview_surface.hpp"

namespace kr::win {
bool TabList::FocusNative(TabId target) {
  const auto found = records_.find(target);
  if (found == records_.end())
    return false;
  tabs_.ScrollIntoView(found->second.item);
  const auto container =
      tabs_.ContainerFromItem(found->second.item).try_as<controls::Control>();
  return container && container.Focus(xaml::FocusState::Programmatic);
}
using namespace controls;
using winrt::Microsoft::UI::Input::PointerDeviceType;
using winrt::Windows::System::VirtualKey;
using xaml::CornerRadius;
using xaml::Thickness;
using xaml::Visibility;
namespace hosting = xaml::Hosting;
namespace {
bool OnRowButton(const IInspectable& source, const Grid& row) {
  for (auto element = source.try_as<xaml::DependencyObject>();
       element && element != row;
       element = media::VisualTreeHelper::GetParent(element)) {
    if (element.try_as<controls::Primitives::ButtonBase>() ||
        element.try_as<controls::TextBox>())
      return true;
  }
  return false;
}
}  // namespace

xaml::FrameworkElement TabList::TabRenameAnchor(TabId tab) const {
  if (!horizontal_)
    if (const auto tile = favorites_.TileElement(tab))
      return tile;
  const auto found = records_.find(tab);
  if (found != records_.end() && found->second.row)
    return found->second.row->background;
  return nullptr;
}

void TabList::EnsureTabRenameEditor() {
  if (rename_editor_)
    return;
  rename_title_ = TextBox();
  BindInterfaceFont(rename_title_, InterfaceFontDefault::kSystem);
  rename_title_.Header(winrt::box_value(rename_text_[0]));
  rename_save_ = Button();
  rename_save_.Content(winrt::box_value(rename_text_[1]));
  rename_reset_ = Button();
  rename_reset_.Content(winrt::box_value(rename_text_[2]));
  rename_error_ = Label(rename_text_[3], kTokens.type.size);
  rename_error_.TextWrapping(xaml::TextWrapping::Wrap);
  rename_error_.Foreground(context_.brushes.text);
  StackPanel actions;
  actions.Orientation(Orientation::Horizontal);
  actions.Spacing(kTokens.spacing.section_gap);
  actions.Children().Append(rename_save_);
  actions.Children().Append(rename_reset_);
  StackPanel content;
  content.Width(kTokens.tab_rename.width);
  content.Spacing(kTokens.spacing.section_gap);
  content.Children().Append(rename_title_);
  content.Children().Append(actions);
  content.Children().Append(rename_error_);
  rename_editor_ = Flyout();
  rename_editor_.Content(content);
  rename_editor_.AreOpenCloseAnimationsEnabled(false);
  rename_opened_ =
      rename_editor_.Opened(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (rename_tab_ && rename_title_.Focus(xaml::FocusState::Programmatic))
          rename_title_.SelectAll();
      });
  rename_closed_ =
      rename_editor_.Closed(winrt::auto_revoke, [this](auto&&, auto&&) {
        rename_tab_ = {};
        rename_anchor_ = {};
        rename_anchor_unloaded_.revoke();
        rename_open_ = false;
        context_.hover_changed();
      });
  rename_saved_ =
      rename_save_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
        SubmitTabRename(winrt::to_string(rename_title_.Text()));
      });
  rename_reset_clicked_ = rename_reset_.Click(
      winrt::auto_revoke, [this](auto&&, auto&&) { SubmitTabRename({}); });
}

void TabList::EnsureInlineTabRenameEditor() {
  if (inline_rename_)
    return;
  inline_rename_ = TextBox();
  inline_rename_.AllowFocusOnInteraction(true);
  inline_rename_.MinWidth(0);
  inline_rename_.MinHeight(0);
  inline_rename_.Padding(UniformThickness(kTokens.tab_rename.inline_padding));
  inline_rename_.VerticalAlignment(xaml::VerticalAlignment::Center);
  inline_rename_.UseSystemFocusVisuals(false);
  inline_rename_.IsSpellCheckEnabled(false);
  inline_rename_.Template(xaml::Markup::XamlReader::Load(LR"(
    <ControlTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
                     xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
                     TargetType="TextBox">
      <ScrollViewer x:Name="ContentElement" IsTabStop="False"
                    HorizontalScrollMode="Enabled" HorizontalScrollBarVisibility="Hidden"
                    VerticalScrollMode="Disabled" VerticalScrollBarVisibility="Disabled"
                    Padding="{TemplateBinding Padding}" Foreground="{TemplateBinding Foreground}" />
    </ControlTemplate>)")
                              .as<controls::ControlTemplate>());
  Accessible(inline_rename_, rename_text_[0]);
  const std::weak_ptr<int> weak = lifetime_;
  inline_rename_lost_focus_ = inline_rename_.LostFocus(
      winrt::auto_revoke, [this, weak](auto&&, auto&&) {
        if (weak.expired() || !inline_rename_host_)
          return;
        if (const auto root = inline_rename_.XamlRoot();
            !root || xaml::Input::FocusManager::GetFocusedElement(root) !=
                         inline_rename_)
          CloseTabRenameEditor();
      });
  inline_rename_key_ = inline_rename_.PreviewKeyDown(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
        if (!inline_rename_host_ || inline_rename_composing_)
          return;
        if (args.Key() == VirtualKey::Enter) {
          args.Handled(true);
          const auto title = winrt::to_string(inline_rename_.Text());
          if (rename_folder_)
            SubmitFolderRename(title);
          else
            SubmitTabRename(title);
        } else if (args.Key() == VirtualKey::Escape) {
          args.Handled(true);
          CloseTabRenameEditor();
        }
      });
  inline_rename_right_tap_ = inline_rename_.RightTapped(
      winrt::auto_revoke, [](auto&&, const auto& args) { args.Handled(true); });
  inline_composition_started_ = inline_rename_.TextCompositionStarted(
      winrt::auto_revoke,
      [this](auto&&, auto&&) { inline_rename_composing_ = true; });
  inline_composition_ended_ = inline_rename_.TextCompositionEnded(
      winrt::auto_revoke,
      [this](auto&&, auto&&) { inline_rename_composing_ = false; });
}

bool TabList::ShowInlineRename(TabRow& row,
                               const winrt::hstring& title,
                               const winrt::hstring& accessible_name) {
  try {
    EnsureInlineTabRenameEditor();
    BindInterfaceFont(inline_rename_);
    inline_rename_.FontSize(row.title.FontSize());
    inline_rename_.FontWeight(row.title.FontWeight());
    inline_rename_.Foreground(row.title.Foreground());
    inline_rename_.Margin(row.title.Margin());
    inline_rename_.Text(title);
    Accessible(inline_rename_, accessible_name);
    SetToolTip(inline_rename_, {});
    Grid::SetColumn(inline_rename_, Grid::GetColumn(row.title));
    Grid::SetColumnSpan(inline_rename_, Grid::GetColumnSpan(row.title));
    inline_rename_host_ = row.grid;
    inline_rename_label_ = row.title;
    inline_rename_host_.Children().Append(inline_rename_);
    inline_rename_label_.Visibility(Visibility::Collapsed);
    if (inline_rename_.Focus(xaml::FocusState::Programmatic) &&
        inline_rename_host_) {
      inline_rename_.SelectAll();
      return true;
    }
    CloseTabRenameEditor();
    return false;
  } catch (...) {
    CloseTabRenameEditor();
    throw;
  }
}

bool TabList::ShowTabRenameEditor(TabId tab,
                                  TabId anchor_id,
                                  std::string_view title) {
  const auto anchor = TabRenameAnchor(anchor_id);
  if (rename_open_ || !anchor || !anchor.IsLoaded() ||
      context_.bounds(anchor).empty() || !context_.delegate.OnTabRequested(tab))
    return false;
  rename_anchor_unloaded_ = anchor.Unloaded(
      winrt::auto_revoke, [this](auto&&, auto&&) { CloseTabRenameEditor(); });
  rename_tab_ = tab;
  rename_anchor_ = anchor_id;
  rename_open_ = true;
  ++rename_session_;
  const auto record = records_.find(anchor_id);
  if (record != records_.end() && record->second.row &&
      record->second.row->grid.Visibility() == Visibility::Visible &&
      record->second.row->title.Visibility() == Visibility::Visible) {
    auto& row = *record->second.row;
    return ShowInlineRename(
        row, title.empty() ? row.title.Text() : winrt::to_hstring(title),
        rename_text_[0]);
  }
  EnsureTabRenameEditor();
  rename_title_.Text(winrt::to_hstring(title));
  rename_reset_.IsEnabled(!title.empty());
  rename_error_.Visibility(Visibility::Collapsed);
  try {
    ShowChromeFlyout(rename_editor_, anchor);
  } catch (...) {
    rename_anchor_unloaded_.revoke();
    rename_open_ = false;
    rename_tab_ = {};
    rename_anchor_ = {};
    throw;
  }
  return true;
}

void TabList::CloseTabRenameEditor(bool return_focus) noexcept {
  if (!rename_open_)
    return;
  rename_tab_ = {};
  rename_anchor_ = {};
  rename_folder_ = {};
  rename_anchor_unloaded_.revoke();
  if (auto host = std::exchange(inline_rename_host_, nullptr)) {
    bool owned_focus = false;
    try {
      if (const auto root = inline_rename_.XamlRoot())
        owned_focus = xaml::Input::FocusManager::GetFocusedElement(root) ==
                      inline_rename_;
      auto label = std::exchange(inline_rename_label_, nullptr);
      std::uint32_t index = 0;
      if (host.Children().IndexOf(inline_rename_, index))
        host.Children().RemoveAt(index);
      label.Visibility(Visibility::Visible);
    } catch (...) {
    }
    inline_rename_composing_ = false;
    rename_open_ = false;
    if (lifetime_) {
      if (owned_focus && return_focus)
        context_.inline_tab_rename_ended();
      context_.hover_changed();
    }
    return;
  }
  try {
    if (rename_editor_)
      rename_editor_.Hide();
    else
      rename_open_ = false;
  } catch (...) {
    rename_open_ = false;
  }
}

void TabList::SubmitTabRename(std::string_view title) {
  if (!rename_tab_)
    return;
  if (context_.delegate.OnTabRenameSubmitted(rename_tab_, title))
    CloseTabRenameEditor();
  else if (inline_rename_host_)
    SetToolTip(inline_rename_, rename_text_[3]);
  else
    rename_error_.Visibility(Visibility::Visible);
}

TabList::TabList(ViewContext& context, bool& anchors_dirty)
    : context_(context), anchors_dirty_(anchors_dirty), favorites_(context) {
  BuildTabs();
}

TabList::~TabList() {
  lifetime_.reset();
  rename_opened_.revoke();
  rename_closed_.revoke();
  CloseTabRenameEditor();
  RemoveDrag();
}

void TabList::Render(const ShellViewModel& vm) {
  if (std::exchange(row_height_, vm.theme.customization.rows) != row_height_) {
    for (const auto& [key, row] : rows_)
      SizeHorizontalRow(*row);
  }
  const auto& single = kTokens.single_sidebar;
  const auto padding =
      vm.layout.toolbar_layout == ToolbarLayout::kSingle
          ? Thickness{0, single.essentials_top, 0, single.essentials_bottom}
          : UniformThickness(0);
  if (favorites_.Root().Padding() != padding)
    favorites_.Root().Padding(padding);
  folder_theme_ = vm.theme;
  const bool gray_sleeping =
      vm.gray_sleeping_tabs && !context_.brushes.high_contrast();
  if (std::exchange(gray_sleeping_tabs_, gray_sleeping) != gray_sleeping) {
    for (const auto& entry : records_) {
      if (entry.second.row)
        UpdateSleepingTint(*entry.second.row);
    }
  }
  // Selection changes update the retained icon without reconciling the list.
  if (!rendered_ || vm.changed.Has(Dirty::kTabs) ||
      vm.changed.Has(Dirty::kActiveTab) || vm.changed.Has(Dirty::kTheme)) {
    for (const auto& value : vm.folder_rows) {
      if (!value.folder)
        continue;
      const auto found = folder_records_.find(value.folder);
      if (found == folder_records_.end())
        continue;
      auto& record = found->second;
      const bool changed = record.contains_active != value.contains_active;
      record.contains_active = value.contains_active;
      if (record.row && record.row->folder_icon &&
          ((changed && record.row->folder_collapsed) ||
           vm.changed.Has(Dirty::kTheme))) {
        record.row->folder_icon->Update(
            !record.row->folder_collapsed, record.contains_active,
            record.row->data.url, folder_theme_, context_.brushes,
            context_.motion, rendered_ && !library_rows_,
            record.row->folder_live_kind);
      }
    }
  }
  if (!rendered_ || vm.changed.Has(Dirty::kSpaces)) {
    folder_workspaces_.clear();
    for (const auto& space : vm.spaces)
      folder_workspaces_.emplace_back(space.id, winrt::to_hstring(space.name));
  }
  preview_metrics_ = MeasureTabPreviewForLayout(vm.client, vm.layout);
  if (!horizontal_)
    SetHoverWidth(vm.layout.sidebar.width);
  // A drag ends with the window's activation, and when the Essentials it
  // reorders change underneath it.
  if (drag_.phase != DragPhase::kIdle &&
      (!vm.header.window_active ||
       (drag_.phase == DragPhase::kDragging &&
        (vm.changed.HasAny(Dirty::kTabs | Dirty::kMultiPage) ||
         !((horizontal_ ? vm.layout.tab_strip_visible
                        : vm.layout.sidebar_visible))))))
    CancelDrag();
  if (!horizontal_ && favorites_.Render(vm) &&
      drag_.phase == DragPhase::kDragging &&
      (drag_.source == DragSource::kEssential ||
       drag_.target.kind == DropTarget::Kind::kEssentials))
    CancelDrag();
  if (rename_tab_ && (!vm.header.window_active ||
                      !(horizontal_ ? vm.layout.tab_strip_visible
                                    : vm.layout.sidebar_visible) ||
                      !TabRenameAnchor(rename_anchor_) ||
                      !context_.delegate.OnTabRequested(rename_tab_)))
    CloseTabRenameEditor();
  if (rename_folder_ &&
      (!vm.header.window_active || !vm.layout.sidebar_visible || horizontal_ ||
       icon_only_ || narrow_rail_ ||
       !context_.delegate.OnFolderRequested(rename_folder_)))
    CloseTabRenameEditor();
  for (const auto& [key, row] : rows_) {
    row->preview->Configure(preview_metrics_);
    row->preview->Render(vm);
  }
  if (today_idle_ != vm.today_idle) {
    today_idle_ = vm.today_idle;
    UpdateClears();
  }
  if (rendered_ && !vm.changed.Has(Dirty::kTabs) &&
      !vm.changed.Has(Dirty::kActiveTab) && !vm.changed.Has(Dirty::kImages) &&
      !vm.changed.Has(Dirty::kMultiPage))
    return;
  if (rendered_ && !vm.changed.Has(Dirty::kTabs) &&
      !vm.changed.Has(Dirty::kImages)) {
    UpdateActiveTab(vm);
  } else {
    ReconcileTabs(vm);
    LayoutHorizontalRows();
  }
  if (horizontal_ && vm.layout.tab_strip_visible && active_tab_ &&
      (active_tab_ != scrolled_tab_ || vm.changed.Has(Dirty::kTabs)))
    if (const auto record = records_.find(active_tab_);
        record != records_.end()) {
      tabs_.ScrollIntoView(record->second.item);
      scrolled_tab_ = active_tab_;
    }
  rendered_ = true;
}

void TabList::SetHorizontal(bool horizontal) {
  if (horizontal_ == horizontal)
    return;
  CloseTabRenameEditor();
  auto& previous_panel = panels_[horizontal_ ? 1 : 0];
  if (!previous_panel)
    previous_panel = tabs_.ItemsPanel();
  CancelDrag();
  horizontal_ = horizontal;
  rendered_ = false;
  scrolled_tab_ = {};
  favorites_.ResetPointerState();
  tabs_.Header(horizontal ? nullptr : favorites_.Root().as<IInspectable>());
  auto& panel = panels_[horizontal ? 1 : 0];
  if (!panel)
    panel =
        xaml::Markup::XamlReader::Load(
            horizontal
                ? LR"(<ItemsPanelTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"><ItemsStackPanel Orientation="Horizontal" /></ItemsPanelTemplate>)"
                : LR"(<ItemsPanelTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"><ItemsStackPanel Orientation="Vertical" /></ItemsPanelTemplate>)")
            .as<controls::ItemsPanelTemplate>();
  tabs_.ItemsPanel(panel);
  // Keep the horizontal extent for virtualization and revealing the active
  // tab, while clipping overflow without a scrollbar or manual scrolling.
  ScrollViewer::SetHorizontalScrollBarVisibility(
      tabs_,
      horizontal ? ScrollBarVisibility::Hidden : ScrollBarVisibility::Disabled);
  ScrollViewer::SetVerticalScrollBarVisibility(
      tabs_,
      horizontal ? ScrollBarVisibility::Disabled : ScrollBarVisibility::Auto);
  ScrollViewer::SetHorizontalScrollMode(tabs_, ScrollMode::Disabled);
  ScrollViewer::SetVerticalScrollMode(
      tabs_, horizontal ? ScrollMode::Disabled : ScrollMode::Enabled);
  tab_scrolled_.revoke();
  tab_scroll_ = nullptr;
  tab_widths_ = {};
  held_widths_.reset();
  hover_width_ = -1;
  for (const auto& [key, row] : rows_) {
    row->hovered = false;
    row->preview->SetTarget({}, {}, {});
    row->container.Width(std::numeric_limits<double>::quiet_NaN());
    SizeHorizontalRow(*row);
  }
  UpdateClears();
}

void TabList::SetNewTabButton(const xaml::FrameworkElement& button) {
  // The action owns its container. An ItemsPanel swap or a recycled tab
  // template must never detach the button from the row that presents it.
  const auto& spacing = kTokens.spacing;
  new_tab_item_ = ListViewItem();
  new_tab_item_.Template(xaml::Markup::XamlReader::Load(LR"(
      <ControlTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
                       TargetType="ListViewItem">
        <ContentPresenter Content="{TemplateBinding Content}" />
      </ControlTemplate>)")
                             .as<controls::ControlTemplate>());
  new_tab_item_.Margin(Thickness{spacing.tab_inset, spacing.tab_gap,
                                 spacing.tab_inset, spacing.tab_gap});
  new_tab_item_.MinWidth(0);
  new_tab_item_.MinHeight(0);
  new_tab_item_.Height(spacing.tab_height);
  new_tab_item_.IsTabStop(false);
  new_tab_item_.AllowFocusOnInteraction(false);
  new_tab_item_.Content(button);
  new_tab_context_ = button.RightTapped(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
        const auto point = args.GetPosition(tabs_);
        const auto bounds = context_.bounds(tabs_);
        args.Handled(true);
        context_.request_menu(MenuKind::kNewTabContainers,
                              std::to_underlying(SidebarZone::kTabs),
                              {bounds.x + point.X, bounds.y + point.Y, 0, 0});
      });
}

void TabList::SetHovered(TabRow& row, bool hovered) {
  if (row.split && row.split->count) {
    context_.hover_changed();
    return;
  }
  row.hovered = hovered;
  if (!row.id && !row.folder)
    return;
  if (!library_rows_)
    context_.motion.PrepareBackground(row.background,
                                      context_.brushes.high_contrast());
  row.background.Background(
      row.active && Attached(row) ? context_.brushes.transparent
      : row.active
          ? context_.glass.For(row.background, GlassRole::kActiveTab,
                               context_.brushes.active, kTokens.radius.tab)
      : hovered ? context_.brushes.hover
                : context_.brushes.transparent);
  row.close.control.Opacity(row.active || hovered ? 1 : 0);
  row.close.control.IsHitTestVisible(row.content.close &&
                                     (row.active || hovered));
}

void TabList::ShowClear(TabRow& row, bool today_header) {
  row.today_header = today_header;
  if (today_header && !row.clear) {
    const auto& tokens = kTokens.clear_tabs;
    auto clear = std::make_unique<ClearTabsButton>();
    clear->root = Grid();
    AddColumn(clear->root, 1, xaml::GridUnitType::Star);
    AddColumn(clear->root, 0, xaml::GridUnitType::Auto);
    Grid::SetColumnSpan(clear->root,
                        static_cast<int>(row.grid.ColumnDefinitions().Size()));
    clear->line = Border();
    clear->line.Height(kTokens.spacing.separator_thickness);
    clear->line.VerticalAlignment(xaml::VerticalAlignment::Center);
    clear->line.Background(context_.brushes.separator);
    clear->label = Label(clear_text_, tokens.font_size);
    clear->label.FontWeight(kMedium);
    clear->label.Foreground(context_.brushes.text);
    // The icon set scales its geometry to the requested size. Shrinking the
    // element afterwards would crop that geometry at the row's trailing edge.
    auto icon = context_.icons.Path(IconRole::kArrowDown, tokens.icon_size);
    icon.Foreground(context_.brushes.text);
    clear->icon = icon;
    clear->content = StackPanel();
    clear->content.Orientation(Orientation::Horizontal);
    clear->content.Spacing(tokens.gap);
    clear->content.VerticalAlignment(xaml::VerticalAlignment::Center);
    clear->content.Margin(
        Thickness{tokens.padding_start, 0, tokens.padding_end, 0});
    clear->content.Children().Append(clear->label);
    clear->content.Children().Append(clear->icon);
    clear->content.OpacityTransition(xaml::ScalarTransition());
    clear->control = Button();
    clear->control.Content(clear->content);
    Grid::SetColumn(clear->control, 1);
    clear->control.MinWidth(0);
    clear->control.MinHeight(0);
    clear->control.VerticalAlignment(xaml::VerticalAlignment::Stretch);
    clear->control.Padding(UniformThickness(0));
    clear->control.BorderThickness(UniformThickness(0));
    SetChromeCorners(clear->control, UniformCorners(0));
    clear->control.Background(context_.brushes.transparent);
    for (const auto* key :
         {L"ButtonBackgroundPointerOver", L"ButtonBackgroundPressed",
          L"ButtonBorderBrushPointerOver", L"ButtonBorderBrushPressed"})
      clear->control.Resources().Insert(winrt::box_value(winrt::hstring(key)),
                                        context_.brushes.transparent);
    Accessible(clear->control, clear_text_);
    xaml::Automation::AutomationProperties::SetHelpText(clear->control,
                                                        clear_help_text_);
    SetToolTip(clear->control, clear_help_text_);
    clear->click = clear->control.Click(
        winrt::auto_revoke,
        [this](auto&&, auto&&) { context_.delegate.OnClearTabs(); });
    const auto hover = [this, native = &row](bool hovered) {
      native->clear->hovered = hovered;
      UpdateClear(*native);
    };
    clear->entered = clear->control.PointerEntered(
        winrt::auto_revoke, [hover](auto&&, auto&&) { hover(true); });
    clear->exited = clear->control.PointerExited(
        winrt::auto_revoke, [this, native = &row, hover](auto&&, auto&&) {
          // Descendant exits also reach the Button while crossing its label
          // and icon. Only leaving the whole control ends its hover.
          if (!context_.pointer_over(native->clear->control))
            hover(false);
        });
    // Only keyboard focus reveals the label; a click leaves it to the pointer.
    const auto focus = [this, native = &row] {
      auto& button = *native->clear;
      button.has_focus =
          button.control.FocusState() == xaml::FocusState::Keyboard;
      UpdateClear(*native);
    };
    clear->focused = clear->control.GotFocus(
        winrt::auto_revoke, [focus](auto&&, auto&&) { focus(); });
    clear->blurred = clear->control.LostFocus(
        winrt::auto_revoke, [focus](auto&&, auto&&) { focus(); });
    clear->root.Children().Append(clear->line);
    clear->root.Children().Append(clear->control);
    row.grid.Children().Append(clear->root);
    row.clear = std::move(clear);
  }
  UpdateClear(row);
}

void TabList::UpdateClear(TabRow& row) {
  if (!row.clear)
    return;
  auto& clear = *row.clear;
  const bool shown = row.today_header && !icon_only_ && !horizontal_;
  clear.root.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
  if (!row.today_header)
    return;
  row.divider.Visibility(shown ? Visibility::Collapsed : Visibility::Visible);
  // Disabled items disable their content, so this header is enabled while
  // it carries the button.
  row.container.IsEnabled(shown);
  if (!shown)
    return;
  // Run the separator under the label until the sidebar is hovered, then
  // ends it at the button and shows the label at half strength.
  const bool revealed = list_hovered_ || clear.has_focus;
  Grid::SetColumnSpan(clear.line, revealed ? 1 : 2);
  clear.line.Margin(Thickness{kTokens.spacing.tab_padding, 0,
                              kTokens.clear_tabs.padding_end, 0});
  clear.control.IsHitTestVisible(revealed);
  clear.icon.Visibility(today_idle_ ? Visibility::Visible
                                    : Visibility::Collapsed);
  clear.content.OpacityTransition().Duration(
      Ms(context_.motion.Enabled(context_.brushes.high_contrast())
             ? context_.motion.Duration(kTokens.clear_tabs.fade_ms)
             : 0));
  clear.content.Opacity(clear.hovered || clear.has_focus ? 1
                        : revealed ? kTokens.clear_tabs.sidebar_hover_opacity
                                   : 0);
}

void TabList::UpdateClears() {
  for (const auto& [key, row] : rows_)
    UpdateClear(*row);
}

void TabList::CloseWithPointer(const TabRow& row) {
  if (!row.id)
    return;
  if (horizontal_) {
    SetListHovered(true);
    held_widths_ = tab_widths_;
  }
  context_.delegate.OnTabClosed(row.id);
}

void TabList::CloseSplitPaneWithPointer(TabId tab) {
  if (horizontal_) {
    SetListHovered(true);
    held_widths_ = tab_widths_;
  }
  context_.delegate.OnSplitPaneClosed(tab);
}

void TabList::SetHoverWidth(float width) {
  if (hover_width_ == width)
    return;
  hover_width_ = width;
  // Cards wait longer as tabs, or the sidebar, widen.
  const auto& h = kTokens.horizontal_tabs;
  context_.tab_previews.SetShowDelay(
      horizontal_
          ? TabPreviewShowDelay(width, h.tab_pinned_width, h.tab_standard_width)
          : TabPreviewShowDelay(width, kTokens.sidebar.collapsed_width,
                                kTokens.sidebar.default_width));
}

void TabList::SetListHovered(bool hovered) {
  if (list_hovered_ == hovered)
    return;
  list_hovered_ = hovered;
  if (!hovered && held_widths_) {
    held_widths_.reset();
    LayoutHorizontalRows();
  }
  UpdateClears();
}

void TabList::CancelRenameGesture() noexcept {
  const auto press = std::exchange(rename_press_, {});
  if (press.phase == RenamePressPhase::kArmed)
    context_.tab_rename_trace(ShellView::TabRenameTrace::kGestureCanceled);
}

void TabList::CancelArmedRename() noexcept {
  if (rename_press_.phase != RenamePressPhase::kPressed)
    CancelRenameGesture();
}

void TabList::CancelPointerInteraction(bool cancel_rename) {
  if (cancel_rename)
    CancelRenameGesture();
  for (const auto& [key, row] : rows_)
    row->middle_target = {};
}

void TabList::ResetPointerState() {
  CancelDrag();
  favorites_.ResetPointerState();
  CancelPointerInteraction();
  for (const auto& [key, row] : rows_) {
    if (row->essential_audio)
      row->essential_audio->CancelPress();
    if (row->clear)
      row->clear->hovered = false;
  }
  SetListHovered(false);
  UpdateClears();
  DismissHover();
}

void TabList::RefreshPointerHover() {
  // Capture changes and routing between islands are not physical exits.
  // Reconcile once after the input event, when native hit testing has settled.
  const bool hovered = context_.pointer_over(tabs_);
  SetListHovered(hovered);
  for (const auto& [key, row] : rows_)
    if (row->split && row->split->count)
      RefreshSplitHover(*row, hovered && !IsDragging() &&
                                  context_.pointer_over(row->background));
  if (!hovered)
    DismissHover();
}

void TabList::DismissHover(std::uint32_t request) {
  favorites_.ClosePreviews(request);
  for (const auto& [key, row] : rows_) {
    // Stop pending hover delays too, so a scrolled-out or dismissed row cannot
    // open a card after the dismissal.
    if (!request || row->preview->RequestId() == request)
      row->preview->Close();
    if (!request && row->hovered) {
      if (row->split && row->split->count)
        RefreshSplitHover(*row, false);
      else
        SetHovered(*row, false);
    }
  }
}

xaml::Thickness TabList::VerticalRowMargin() const {
  const auto& s = kTokens.spacing;
  const auto inset = narrow_rail_ ? 0.0f : s.tab_inset;
  const auto page = page_row_inset_ < 0 ? inset : page_row_inset_;
  return {page_on_left_ ? page : inset, s.tab_gap, page_on_left_ ? inset : page,
          s.tab_gap};
}

void TabList::SetDockedFrame(bool sidebar_on_right,
                             float outset,
                             float row_inset) {
  // The outward edge of the list still uses the sidebar's regular padding.
  const xaml::Thickness margin{sidebar_on_right ? -outset : 0, 0,
                               sidebar_on_right ? 0 : -outset, 0};
  if (tabs_.Margin() != margin)
    tabs_.Margin(margin);
  if (page_on_left_ == sidebar_on_right && page_row_inset_ == row_inset)
    return;
  page_on_left_ = sidebar_on_right;
  page_row_inset_ = row_inset;
  if (horizontal_)
    return;
  const auto row_margin = VerticalRowMargin();
  for (const auto& [key, row] : rows_)
    if (row->container.Margin() != row_margin)
      row->container.Margin(row_margin);
  if (new_tab_item_)
    new_tab_item_.Margin(row_margin);
}

void TabList::SizeHorizontalRow(TabRow& row) {
  const auto& s = kTokens.spacing;
  const auto& h = kTokens.horizontal_tabs;
  const bool grouped = horizontal_ && row.slot.group != StripGroup::kNone;
  const bool attached = Attached(row);
  row.horizontal_hit_target = horizontal_;
  // Rows in one container touch; containers and loose tabs keep their gaps.
  // Horizontal hit targets span the strip's height, so a maximized tab can
  // be clicked at the screen's top edge.
  const Thickness margin =
      !horizontal_ ? VerticalRowMargin()
      : grouped    ? Thickness{row.slot.first ? h.group_gap : 0.0f, 0,
                               row.slot.last ? h.group_gap : 0.0f, 0}
                   : Thickness{s.tab_inset, 0, s.tab_inset, 0};
  if (row.container.Margin() != margin)
    row.container.Margin(margin);
  const double strip = tabs_.ActualHeight();
  const double pad = grouped ? h.group_padding : 0.0;
  const double pill =
      !horizontal_
          ? (narrow_rail_ ? kTokens.sidebar.narrow_rail_tile
                          : ResolveRowHeight(s.tab_height, row_height_))
          : std::max(0.0, static_cast<double>(
                              HorizontalTabHeight(static_cast<float>(strip))) -
                              2 * pad);
  const auto show = [](const xaml::UIElement& element, bool visible) {
    const auto value = visible ? Visibility::Visible : Visibility::Collapsed;
    if (element.Visibility() != value)
      element.Visibility(value);
  };
  // The container's fill behind its rows, rounded at the container's ends.
  show(row.group_fill, grouped);
  if (grouped) {
    const double radius = h.group_radius;
    const xaml::CornerRadius corners{
        row.slot.first ? radius : 0.0, row.slot.last ? radius : 0.0,
        row.slot.last ? radius : 0.0, row.slot.first ? radius : 0.0};
    if (row.group_fill.CornerRadius() != corners)
      SetChromeCorners(row.group_fill, corners);
    if (row.group_fill.Height() != pill + 2 * pad)
      row.group_fill.Height(pill + 2 * pad);
    if (row.group_fill.Background() != context_.brushes.pill)
      row.group_fill.Background(context_.brushes.pill);
  }
  // The attached active tab: from its pill's top to the strip's bottom edge,
  // with concave lower corners joining the row or page below.
  show(row.shape, attached);
  if (attached) {
    EnsureFlares(row);
    const double flare = h.active_flare;
    const double radius = kTokens.radius.tab;
    const Thickness shape_margin{flare, 0, flare, 0};
    if (row.shape.Margin() != shape_margin)
      row.shape.Margin(shape_margin);
    const xaml::CornerRadius corners{radius, radius, 0, 0};
    if (row.shape.CornerRadius() != corners)
      SetChromeCorners(row.shape, corners);
    const double height =
        std::max(pill, strip - std::max(0.0, (strip - pill) / 2));
    if (row.shape.Height() != height)
      row.shape.Height(height);
    const auto& shape_fill = context_.brushes.active;
    if (row.shape.Background() != shape_fill)
      row.shape.Background(shape_fill);
  }
  for (const auto& flare : row.flares)
    if (flare)
      show(flare, attached);
  const double side =
      !horizontal_ ? 0.0 : std::max(pad, attached ? h.active_flare : 0.0);
  const Thickness background_margin{side, 0, side, 0};
  if (row.background.Margin() != background_margin)
    row.background.Margin(background_margin);
  if (!row.id && !(horizontal_ && row.folder))
    return;
  if (row.background.Height() != pill)
    row.background.Height(pill);
  PlaceContainerMarker(row);
  const double button_height = std::min<double>(s.close_button_size, pill);
  if (row.close.control.Height() != button_height)
    row.close.control.Height(button_height);
  if (row.audio.control.Height() != button_height)
    row.audio.control.Height(button_height);
  if (!horizontal_)
    return;
  double width = row.data.essential ? h.tab_pinned_width
                 : row.data.active  ? tab_widths_.active
                                    : tab_widths_.inactive;
  if (row.folder) {
    const auto found = folder_records_.find(row.folder);
    width = found != folder_records_.end() ? found->second.chip_width : 0.0;
  }
  if (width > 0 && row.container.Width() != width)
    row.container.Width(width);
}

void TabList::EnsureFlares(TabRow& row) {
  if (row.flares[0])
    return;
  using winrt::Windows::Foundation::Point;
  const float r = kTokens.horizontal_tabs.active_flare;
  for (std::size_t side = 0; side < row.flares.size(); ++side) {
    // A square less the quarter disc centred on its outer top corner.
    const bool left = side == 0;
    media::PathFigure figure;
    figure.IsClosed(true);
    figure.IsFilled(true);
    figure.StartPoint(left ? Point{r, 0} : Point{0, 0});
    for (const auto at : left ? std::array{Point{r, r}, Point{0, r}}
                              : std::array{Point{0, r}, Point{r, r}}) {
      media::LineSegment line;
      line.Point(at);
      figure.Segments().Append(line);
    }
    media::ArcSegment arc;
    arc.Point(left ? Point{r, 0} : Point{0, 0});
    arc.Size({r, r});
    arc.SweepDirection(left ? media::SweepDirection::Counterclockwise
                            : media::SweepDirection::Clockwise);
    figure.Segments().Append(arc);
    media::PathGeometry geometry;
    geometry.Figures().Append(figure);
    xaml::Shapes::Path path;
    path.Data(geometry);
    path.Width(r);
    path.Height(r);
    path.HorizontalAlignment(left ? xaml::HorizontalAlignment::Left
                                  : xaml::HorizontalAlignment::Right);
    path.VerticalAlignment(xaml::VerticalAlignment::Bottom);
    path.IsHitTestVisible(false);
    path.Fill(context_.brushes.active);
    path.Visibility(Visibility::Collapsed);
    // Behind the row's content, above its container fill and shape.
    row.hit_target.Children().InsertAt(2, path);
    row.flares[side] = path;
  }
}

void TabList::SetAttachedActive(TabLayout layout) {
  if (attachment_layout_ == layout)
    return;
  attachment_layout_ = layout;
  for (auto& [id, record] : records_)
    if (record.row && record.row->data.active)
      UpdateTabRow(record, false);
}

void TabList::AssignStripSlots() {
  const auto group = [this](std::size_t begin, std::size_t end,
                            StripGroup kind) {
    for (auto i = begin; i < end; ++i)
      strip_items_[i].slot = {kind, i == begin, i + 1 == end};
  };
  group(0, essentials_end_, StripGroup::kEssentials);
  // Each top-level folder starts its own container.
  std::size_t start = essentials_end_;
  for (auto i = essentials_end_ + 1; i < folders_end_; ++i)
    if (strip_items_[i].folder && strip_items_[i].depth == 0) {
      group(start, i, StripGroup::kFolder);
      start = i;
    }
  group(start, folders_end_, StripGroup::kFolder);
  group(folders_end_, pinned_end_, StripGroup::kPinned);
  for (const auto& item : strip_items_) {
    if (item.folder) {
      if (const auto found = folder_records_.find(item.folder);
          found != folder_records_.end())
        found->second.slot = item.slot;
    } else if (const auto found = records_.find(item.tab);
               found != records_.end()) {
      found->second.slot = item.slot;
    }
  }
}

float TabList::FolderChipWidth(const winrt::hstring& title) {
  const auto& s = kTokens.spacing;
  const auto& h = kTokens.horizontal_tabs;
  if (!chip_measure_) {
    chip_measure_ = TextBlock();
    BindInterfaceFont(chip_measure_);
    SetChromeFontSize(chip_measure_, kTokens.type.size);
  }
  const auto inherited = tabs_.DataContext();
  if (chip_measure_.DataContext() != inherited)
    chip_measure_.DataContext(inherited);
  chip_measure_.Text(title);
  constexpr auto kUnbounded = std::numeric_limits<float>::infinity();
  chip_measure_.Measure({kUnbounded, kUnbounded});
  const float text = chip_measure_.DesiredSize().Width;
  return std::min(h.folder_chip_max_width,
                  std::ceil(2 * (s.tab_padding + h.group_padding) + text +
                            h.chevron_gap + h.folder_chevron_size));
}

void TabList::LayoutHorizontalRows() {
  if (!horizontal_)
    return;
  const auto& s = kTokens.spacing;
  const auto& h = kTokens.horizontal_tabs;
  // Essentials' icons, folder names and every margin take fixed space; the
  // tabs share the rest.
  float fixed = 0;
  std::size_t tabs = 0;
  bool active = false;
  for (const auto& item : strip_items_) {
    fixed += item.slot.group == StripGroup::kNone
                 ? 2 * s.tab_inset
                 : (item.slot.first ? h.group_gap : 0.0f) +
                       (item.slot.last ? h.group_gap : 0.0f);
    if (item.folder) {
      if (const auto found = folder_records_.find(item.folder);
          found != folder_records_.end())
        fixed += found->second.chip_width;
    } else if (item.essential) {
      fixed += h.tab_pinned_width;
    } else {
      ++tabs;
      active = active || item.tab == active_tab_;
    }
  }
  // HorizontalTabWidthsFor counts each tab's own margins.
  tab_widths_ =
      HorizontalTabWidthsFor(static_cast<float>(tabs_.ActualWidth()) - fixed +
                                 static_cast<float>(tabs) * 2 * s.tab_inset,
                             tabs, active);
  if (held_widths_) {
    // Tabs added meanwhile still make room; closed ones leave a gap.
    tab_widths_.active = std::min(tab_widths_.active, held_widths_->active);
    tab_widths_.inactive =
        std::min(tab_widths_.inactive, held_widths_->inactive);
  }
  SetHoverWidth(std::max(tab_widths_.active, tab_widths_.inactive));
  for (const auto& [id, record] : records_)
    if (record.row)
      record.row->slot = record.slot;
  for (const auto& [id, record] : folder_records_)
    if (record.row)
      record.row->slot = record.slot;
  for (const auto& [key, row] : rows_)
    if (row->id) {
      SizeHorizontalRow(*row);
      ApplyRowContent(*row);
    } else if (row->folder) {
      SizeHorizontalRow(*row);
    }
  if (horizontal_extent_changed_) {
    const std::size_t inactive = tabs - (active ? 1 : 0);
    horizontal_extent_changed_(fixed + (active ? tab_widths_.active : 0.0f) +
                               static_cast<float>(inactive) *
                                   tab_widths_.inactive);
  }
}

void TabList::SetIconOnly(bool icons, bool narrow) {
  if (icon_only_ == icons && narrow_rail_ == narrow)
    return;
  icon_only_ = icons;
  narrow_rail_ = narrow;
  if (new_tab_item_) {
    const auto& s = kTokens.spacing;
    new_tab_item_.Height(narrow ? kTokens.sidebar.narrow_rail_tile
                                : s.tab_height);
    new_tab_item_.Margin(VerticalRowMargin());
  }
  for (auto& [id, record] : folder_records_) {
    if (record.row) {
      record.row->configured = false;
      record.row->folder = {};
      UpdateFolderRow(record);
    }
  }
  for (auto&& [id, record] : records_)
    UpdateTabRow(record, false);
  for (const auto& [key, row] : rows_)
    if (!row->id && !row->folder)
      row->title.Visibility(Visibility::Collapsed);
  UpdateClears();
}

void TabList::SetText(UiTextView text) {
  rename_text_ = {NativeText(UiText::kRenameTab, text),
                  NativeText(UiText::kRenameTabSave, text),
                  NativeText(UiText::kRenameTabReset, text),
                  NativeText(UiText::kRenameTabError, text)};
  if (rename_editor_) {
    rename_title_.Header(winrt::box_value(rename_text_[0]));
    rename_save_.Content(winrt::box_value(rename_text_[1]));
    rename_reset_.Content(winrt::box_value(rename_text_[2]));
    rename_error_.Text(rename_text_[3]);
  }
  if (inline_rename_)
    Accessible(inline_rename_, rename_text_[0]);
  picker_labels_ = {NativeText(UiText::kWorkspaceGlyph, text),
                    NativeText(UiText::kWorkspaceChooseIcon, text),
                    NativeText(UiText::kWorkspaceSearchIcons, text),
                    NativeText(UiText::kWorkspaceIcons, text),
                    NativeText(UiText::kWorkspaceEmoji, text),
                    NativeText(UiText::kWorkspaceCustomEmoji, text)};

  for (std::size_t i = 0; i < kFolderTextKeys.size(); ++i)
    folder_text_[i] = NativeText(kFolderTextKeys[i], text);
  Accessible(tabs_, NativeText(UiText::kTabs, text));
  agent_working_text_ = NativeText(UiText::kAgentWorking, text);
  close_text_ = NativeText(UiText::kCloseTab, text);
  const auto pane_position = NativeText(UiText::kSplitPanePosition, text);
  const bool pane_text_changed = pane_position != pane_position_text_;
  pane_position_text_ = pane_position;
  pinned_reset_text_ = NativeText(UiText::kResetPinnedTab, text);
  mute_text_ = NativeText(UiText::kMuteTab, text);
  unmute_text_ = NativeText(UiText::kUnmuteTab, text);
  clear_text_ = NativeText(UiText::kClearTabs, text);
  clear_help_text_ = NativeText(UiText::kClearTabsHelp, text);
  favorites_.SetText(text);
  for (const auto& [key, row] : rows_) {
    SetButtonText(row->close, close_text_);
    if (row->split && row->split->count) {
      for (const auto& pane : row->split->panes) {
        if (pane) {
          SetButtonText(*pane->close, close_text_);
          if (pane_text_changed)
            pane->total = 0;
        }
      }
      if (pane_text_changed)
        UpdateSplitRow(*row);
    }
    if (row->pinned_reset) {
      Accessible(row->pinned_reset, pinned_reset_text_);
      SetToolTip(row->pinned_reset, pinned_reset_text_);
    }
    Accessible(row->agent_working, agent_working_text_);
    SetToolTip(row->agent_working, agent_working_text_);
    row->preview->SetText(text);
    if (row->essential_audio)
      row->essential_audio->SetText(mute_text_, unmute_text_);
    if (const auto& clear = row->clear) {
      clear->label.Text(clear_text_);
      Accessible(clear->control, clear_text_);
      xaml::Automation::AutomationProperties::SetHelpText(clear->control,
                                                          clear_help_text_);
      SetToolTip(clear->control, clear_help_text_);
    }
  }
  for (const auto& [id, record] : records_)
    if (record.row) {
      record.row->audio_text =
          record.row->data.muted ? unmute_text_ : mute_text_;
      SetButtonText(record.row->audio, record.row->audio_text);
    }
}

bool TabList::IsPreviewOpen() const {
  if (favorites_.IsPreviewOpen())
    return true;
  return std::ranges::any_of(
      rows_, [](const auto& entry) { return entry.second->preview->IsOpen(); });
}

void TabList::AppendAnchors(std::vector<Anchor>& anchors,
                            const ShellLayout& layout) {
  if (!horizontal_)
    favorites_.AppendAnchors(anchors, layout.sidebar_visible);
  const Rect viewport = horizontal_ ? layout.tab_strip : layout.sidebar;
  const bool visible =
      horizontal_ ? layout.tab_strip_visible : layout.sidebar_visible;
  WatchScroll();
  for (const auto& [id, record] : records_) {
    if (!record.row || !record.row->background.Parent())
      continue;
    const auto bounds = horizontal_ ? context_.bounds(record.row->hit_target)
                                    : context_.bounds(record.row->background);
    if (bounds.bottom() >= viewport.y && bounds.y < viewport.bottom() &&
        bounds.right() > viewport.x && bounds.x < viewport.right())
      anchors.push_back({AnchorKind::kTab, id.value, bounds, visible});
  }
}

void TabList::BuildTabs() {
  tabs_.Header(favorites_.Root());
  items_ = winrt::single_threaded_observable_vector<IInspectable>();
  tabs_.ItemsSource(items_);
  tabs_.SelectionMode(ListViewSelectionMode::None);
  tabs_.IsItemClickEnabled(true);
  tabs_.Background(context_.brushes.transparent);
  tabs_.BorderThickness(UniformThickness(0));
  tabs_.Padding(UniformThickness(0));
  ScrollViewer::SetHorizontalScrollBarVisibility(tabs_,
                                                 ScrollBarVisibility::Disabled);
  ScrollViewer::SetVerticalScrollBarVisibility(tabs_,
                                               ScrollBarVisibility::Auto);
  Accessible(tabs_, NativeText(UiText::kTabs));
  list_context_ = tabs_.RightTapped(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
        // Tab/folder rows consume their own requests before they reach here.
        // Section labels, gaps and the list's unused space share this zone.
        const auto point = args.GetPosition(tabs_);
        const auto bounds = context_.bounds(tabs_);
        context_.request_menu(MenuKind::kSidebar,
                              std::to_underlying(SidebarZone::kTabs),
                              {bounds.x + point.X, bounds.y + point.Y, 0, 0});
        args.Handled(true);
      });
  sized_ = tabs_.SizeChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
    LayoutHorizontalRows();
    if (horizontal_) {
      const auto active = records_.find(active_tab_);
      if (active != records_.end())
        tabs_.ScrollIntoView(active->second.item);
    }
  });
  list_entered_ = tabs_.PointerEntered(
      winrt::auto_revoke, [this](auto&&, auto&&) { SetListHovered(true); });
  list_exited_ = tabs_.PointerExited(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        // Rows' exits bubble here while the pointer is still over the list.
        const auto at = args.GetCurrentPoint(tabs_).Position();
        if (at.X < 0 || at.Y < 0 || at.X >= tabs_.ActualWidth() ||
            at.Y >= tabs_.ActualHeight())
          SetListHovered(false);
      });
  tab_click_ = tabs_.ItemClick(
      winrt::auto_revoke, [this](auto&&, const ItemClickEventArgs& args) {
        if (const auto tab = TabOf(args.ClickedItem())) {
          ActivateRow(tab);
        } else if (const auto value =
                       args.ClickedItem().try_as<foundation::IPropertyValue>();
                   value && value.Type() == foundation::PropertyType::Int64) {
          const FolderId id{std::bit_cast<std::uint64_t>(value.GetInt64())};
          if (const auto folder = context_.delegate.OnFolderRequested(id))
            (void)context_.delegate.OnFolderCommand(
                {.kind = FolderCommandKind::kCollapse,
                 .folder = id,
                 .collapsed = !folder->collapsed});
        }
      });
  // Rows move with a pointer drag the list captures (tab_list_drag.cpp).
  // The list still accepts system drops: URLs dragged from pages or other
  // applications land on the sidebar's URL drop target.
  tabs_.AllowDrop(true);
  InstallDrag();
  // WinUI owns ListViewItem.Content. A DataTemplate owns the row visuals;
  // ContainerContentChanging only updates that template's existing controls.
  // Setting Content here would race ItemsSource's realization/recycling.
  tabs_.ItemTemplate(xaml::Markup::XamlReader::Load(LR"(
      <DataTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
                    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
        <Grid x:Name="RowHitTarget">
        <Border x:Name="RowGroup" />
        <Border x:Name="RowShape" />
        <Border x:Name="RowBackground">
          <Grid>
          <Grid x:Name="RowContent">
            <Border x:Name="RowDivider" Grid.ColumnSpan="7" />
            <Border x:Name="RowGlyphHost" />
            <Image x:Name="RowImage" />
            <Button x:Name="RowAudio" Grid.Column="1" />
            <TextBlock x:Name="RowTitle" Grid.Column="3" />
            <Border x:Name="RowStatusHost" Grid.Column="4" />
            <Border x:Name="RowAgentWorkingHost" Grid.Column="5" />
            <Button x:Name="RowClose" Grid.Column="6" />
          </Grid>
          </Grid>
        </Border>
        </Grid>
      </DataTemplate>)")
                         .as<xaml::DataTemplate>());
  realize_tab_ = [this, weak = std::weak_ptr<int>(lifetime_)](
                     const ListViewBase&,
                     const ContainerContentChangingEventArgs& args) {
    if (weak.expired())
      return;
    try {
      auto container = args.ItemContainer().as<ListViewItem>();
      if (container == new_tab_item_) {
        drag_slots_dirty_ = true;
        anchors_dirty_ = true;
        args.Handled(true);
        return;
      }
      const auto key = winrt::get_abi(container);
      drag_slots_dirty_ = true;
      if (args.InRecycleQueue()) {
        if (const auto found = rows_.find(key); found != rows_.end()) {
          auto& row = *found->second;
          if (drag_.row == &row) {
            drag_.row = nullptr;
            if (drag_visuals_)
              drag_visuals_->DetachRow();
          }
          row.editing_folder = {};
          if (row.rename_picker)
            row.rename_picker->Close();
          if (row.rename_flyout)
            row.rename_flyout.Hide();
          if ((rename_anchor_ && rename_anchor_ == row.id) ||
              (rename_folder_ && rename_folder_ == row.folder))
            CloseTabRenameEditor();
          if (row.essential_audio)
            row.essential_audio->Update({}, false, {});
          row.middle_target = {};
          HideSplitRow(row);
          row.hovered = false;
          row.today_header = false;
          if (row.clear) {
            row.clear->hovered = false;
            row.clear->has_focus = false;
          }
          row.preview->SetTarget({}, {}, {});
          row.background.BackgroundTransition(nullptr);
          if (const auto item = records_.find(row.id);
              item != records_.end() && item->second.row == &row)
            item->second.row = nullptr;
          if (const auto folder = folder_records_.find(row.folder);
              folder != folder_records_.end() && folder->second.row == &row)
            folder->second.row = nullptr;
          row.folder = {};
          row.id = {};
          SetContainerMarker(row);
          if (row.folder_icon) {
            row.folder_icon->Reset();
            row.folder_icon->Root().Visibility(Visibility::Collapsed);
          }
        }
        return;
      }
      const auto content = container.ContentTemplateRoot().try_as<Grid>();
      const auto background =
          content ? content.FindName(L"RowBackground").try_as<Border>()
                  : Border{nullptr};
      if (!background) {
        if (args.Phase() < 2)
          args.RegisterUpdateCallback(args.Phase() + 1, realize_tab_);
        return;
      }
      auto& cached = rows_[key];
      if (!cached)
        cached = CreateTabRow(container, background, content);
      auto& row = *cached;
      if (const auto previous = records_.find(row.id);
          previous != records_.end() && previous->second.row == &row)
        previous->second.row = nullptr;
      row.preview->SetTarget({}, {}, {});
      row.background.BackgroundTransition(nullptr);
      if (const auto folder = folder_records_.find(row.folder);
          folder != folder_records_.end() && folder->second.row == &row)
        folder->second.row = nullptr;
      const auto value = args.Item().as<foundation::IPropertyValue>();
      const auto tab_id = TabOf(args.Item());
      if (row.essential_audio && tab_id != row.id)
        row.essential_audio->Update({}, false, {});
      const bool same_folder =
          row.folder && value.Type() == foundation::PropertyType::Int64 &&
          row.folder.value == std::bit_cast<std::uint64_t>(value.GetInt64());
      if (!same_folder) {
        if (row.folder)
          row.configured = false;
        row.folder = {};
        if (row.folder_icon) {
          row.folder_icon->Reset();
          row.folder_icon->Root().Visibility(Visibility::Collapsed);
        }
      }
      row.id = {};
      SetContainerMarker(row);
      UpdateSleepingTint(row);
      row.middle_target = {};
      if (value.Type() == foundation::PropertyType::Int64) {
        const FolderId id{std::bit_cast<std::uint64_t>(value.GetInt64())};
        const auto folder = folder_records_.find(id);
        if (folder != folder_records_.end()) {
          folder->second.row = &row;
          UpdateFolderRow(folder->second);
        }
        args.Handled(true);
        return;
      }
      if (!tab_id) {
        HideSplitRow(row);
        row.background.Background(context_.brushes.transparent);
        row.title.Text(L"");
        SetChromeFontSize(row.title, kTokens.type.size_small);
        row.title.Foreground(context_.brushes.muted);
        row.glyph.Visibility(Visibility::Collapsed);
        row.image.Visibility(Visibility::Collapsed);
        row.status.Visibility(Visibility::Collapsed);
        row.agent_working.Visibility(Visibility::Collapsed);
        UpdatePinnedReset(row, false);
        row.audio.control.Visibility(Visibility::Collapsed);
        row.close.control.Visibility(Visibility::Collapsed);
        row.title.Visibility(Visibility::Collapsed);
        row.background.Padding(UniformThickness(0));
        row.divider.Visibility(Visibility::Visible);
        row.background.Height(kTokens.spacing.separator_height);
        if (library_rows_)
          StyleLibraryDivider(row);
        container.IsEnabled(false);
        container.IsTabStop(false);
        ShowClear(row, !library_rows_ && SameItem(args.Item(), today_header_));
      } else {
        const auto found = records_.find(tab_id);
        if (found == records_.end())
          return;
        auto& record = found->second;
        auto tab = context_.delegate.OnTabRequested(record.id);
        if (!tab)
          return;
        if (library_rows_)
          tab->active = false;
        row.id = record.id;
        SetContainerMarker(row);
        record.row = &row;
        container.IsEnabled(true);
        container.IsTabStop(true);
        ShowClear(row, false);
        (void)UpdateTabRecord(record, *tab);
        UpdateTabRow(record, false);
      }
      args.Handled(true);
      anchors_dirty_ = true;
    } catch (const winrt::hresult_error& error) {
      OutputDebugStringW(error.message().c_str());
      platform::WriteDefaultLog(LogLevel::kError,
                                "WinUI tab realization failed");
    } catch (...) {
      platform::WriteDefaultLog(LogLevel::kError, "Tab realization failed");
    }
  };
  containers_ =
      tabs_.ContainerContentChanging(winrt::auto_revoke, realize_tab_);
}

std::unique_ptr<TabRow> TabList::CreateTabRow(const ListViewItem& container,
                                              const Border& background,
                                              const Grid& hit_target) {
  auto result = std::make_unique<TabRow>();
  auto& row = *result;
  row.container = container;
  container.AllowFocusOnInteraction(false);
  row.background = background;
  row.hit_target = hit_target;
  row.hit_target.Background(context_.brushes.transparent);
  row.grid = background.FindName(L"RowContent").as<Grid>();
  row.divider = background.FindName(L"RowDivider").as<Border>();
  row.group_fill = hit_target.FindName(L"RowGroup").as<Border>();
  row.shape = hit_target.FindName(L"RowShape").as<Border>();
  for (const auto& part : {row.group_fill, row.shape}) {
    part.IsHitTestVisible(false);
    part.Visibility(Visibility::Collapsed);
  }
  row.group_fill.VerticalAlignment(xaml::VerticalAlignment::Center);
  row.shape.VerticalAlignment(xaml::VerticalAlignment::Bottom);
  row.divider.Height(kTokens.spacing.separator_thickness);
  row.divider.Margin(Thickness{kTokens.spacing.separator_inset, 0,
                               kTokens.spacing.separator_inset, 0});
  row.divider.VerticalAlignment(xaml::VerticalAlignment::Center);
  row.divider.Background(context_.brushes.separator);
  row.glyph = context_.icons.Path(IconRole::kGlobe, kTokens.spacing.icon_size);
  background.FindName(L"RowGlyphHost").as<Border>().Child(row.glyph);
  row.image = background.FindName(L"RowImage").as<controls::Image>();
  row.title = background.FindName(L"RowTitle").as<TextBlock>();
  row.status = context_.icons.Path(IconRole::kInfo, kTokens.spacing.icon_size);
  background.FindName(L"RowStatusHost").as<Border>().Child(row.status);
  row.agent_working =
      context_.icons.Path(IconRole::kChat, kTokens.spacing.icon_size);
  background.FindName(L"RowAgentWorkingHost")
      .as<Border>()
      .Child(row.agent_working);
  row.agent_working.Visibility(Visibility::Collapsed);
  row.close.control = background.FindName(L"RowClose").as<Button>();
  row.audio.control = background.FindName(L"RowAudio").as<Button>();
  container.Padding(UniformThickness(0));
  container.Margin(VerticalRowMargin());
  // The native item minimum is wider than the collapsed rail's content area.
  // Let the virtualizing panel constrain the row to the available width.
  container.MinWidth(0);
  container.MinHeight(0);
  container.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
  SetChromeCorners(row.background, UniformCorners(kTokens.radius.tab));
  row.background.Height(kTokens.spacing.tab_height);
  row.background.Padding(Thickness{kTokens.spacing.tab_padding, 0, 0, 0});
  AddColumn(row.grid, kTokens.spacing.icon_size + kTokens.spacing.tab_icon_gap,
            xaml::GridUnitType::Pixel);
  AddColumn(row.grid, 0, xaml::GridUnitType::Auto);
  AddColumn(row.grid, 0, xaml::GridUnitType::Auto);
  AddColumn(row.grid, 1, xaml::GridUnitType::Star);
  AddColumn(row.grid, 0, xaml::GridUnitType::Auto);
  AddColumn(row.grid, 0, xaml::GridUnitType::Auto);
  AddColumn(row.grid, kTokens.spacing.close_button_size,
            xaml::GridUnitType::Pixel);
  for (const auto& icon : {row.glyph, row.status, row.agent_working}) {
    icon.VerticalAlignment(xaml::VerticalAlignment::Center);
    icon.Foreground(context_.brushes.muted);
  }
  Accessible(row.agent_working, agent_working_text_);
  SetToolTip(row.agent_working, agent_working_text_);
  // Close and audio icons follow the chrome's icon pack.
  row.close.icon.reset(new IconView(context_.icons, IconRole::kClose,
                                    kTokens.icon_packs.tab_close_size,
                                    context_.brushes.muted));
  row.close.control.Content(row.close.icon->Root());
  row.audio.icon.reset(new IconView(
      context_.icons, IconRole::kSpeaker, kTokens.spacing.icon_size,
      context_.brushes.muted, IconArtwork::kFixedFluent));
  row.audio.control.Content(row.audio.icon->Root());
  row.image.Width(kTokens.spacing.icon_size);
  row.image.Height(kTokens.spacing.icon_size);
  row.image.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  BindInterfaceFont(row.title);
  row.title.VerticalAlignment(xaml::VerticalAlignment::Center);
  row.title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  row.close.control.Width(kTokens.spacing.close_button_size);
  row.close.control.Height(kTokens.spacing.close_button_size);
  row.close.control.MinWidth(0);
  row.close.control.MinHeight(0);
  row.close.control.Padding(UniformThickness(0));
  row.close.control.BorderThickness(UniformThickness(0));
  row.close.control.Background(context_.brushes.transparent);
  SetChromeCorners(row.close.control, UniformCorners(kTokens.radius.button));
  SetButtonText(row.close, close_text_);
  row.close.click = row.close.control.Click(
      winrt::auto_revoke,
      [this, native = &row](auto&&, auto&&) { CloseWithPointer(*native); });
  row.audio.control.Width(kTokens.spacing.icon_size +
                          kTokens.spacing.tab_icon_gap);
  row.audio.control.Height(kTokens.spacing.close_button_size);
  row.audio.control.MinWidth(0);
  row.audio.control.MinHeight(0);
  row.audio.control.Padding(UniformThickness(0));
  row.audio.control.BorderThickness(UniformThickness(0));
  row.audio.control.Background(context_.brushes.transparent);
  SetChromeCorners(row.audio.control, UniformCorners(kTokens.radius.button));
  row.audio.click = row.audio.control.Click(
      winrt::auto_revoke, [this, native = &row](auto&&, auto&&) {
        if (native->id)
          context_.delegate.OnTabMuteToggled(native->id);
      });
  row.audio_tapped = row.audio.control.Tapped(
      winrt::auto_revoke,
      [](auto&&, const xaml::Input::TappedRoutedEventArgs& args) {
        args.Handled(true);
      });
  row.preview =
      std::make_unique<TabHoverCard>(context_, row.background, container);
  row.preview->Configure(preview_metrics_);
  row.context = row.hit_target.RightTapped(
      winrt::auto_revoke,
      [this, native = &row](
          auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
        if (native->folder) {
          ShowFolderMenu(*native);
          args.Handled(true);
        } else if (native->id) {
          context_.request_menu(MenuKind::kTab, native->id.value,
                                context_.bounds(native->background));
          args.Handled(true);
        }
      });
  row.keyboard_context = container.ContextRequested(
      winrt::auto_revoke,
      [this, native = &row](
          auto&&, const xaml::Input::ContextRequestedEventArgs& args) {
        foundation::Point pointer;
        if (GetKeyState(VK_SHIFT) >= 0 || TabRenameOwnsInput() ||
            GetCapture() || !context_.input.Owns(GetForegroundWindow()) ||
            args.TryGetPosition(nullptr, pointer))
          return;
        if (native->folder) {
          args.Handled(true);
          ShowFolderMenu(*native);
        } else if (native->id) {
          const auto anchor = context_.bounds(native->background);
          if (anchor.empty())
            return;
          args.Handled(true);
          context_.request_menu(MenuKind::kTab, native->id.value, anchor);
        }
      });
  // A left mouse press activates the tab, before any drag; the click that
  // follows changes nothing. Touch and keys activate through ItemClick.
  row.tapped = row.hit_target.Tapped(
      winrt::auto_revoke,
      [native = &row](auto&&, const xaml::Input::TappedRoutedEventArgs& args) {
        if (native->id &&
            args.PointerDeviceType() == PointerDeviceType::Mouse &&
            !OnRowButton(args.OriginalSource(), native->hit_target))
          args.Handled(true);
      });
  row.double_tapped = row.hit_target.DoubleTapped(
      winrt::auto_revoke,
      [this, native = &row](
          auto&&, const xaml::Input::DoubleTappedRoutedEventArgs& args) {
        // WinUI recognizes the double tap across pointer release and capture
        // transitions. Confirm its button and row using the current press.
        if (!native->id || rename_press_.tab != native->id ||
            native->data.essential || IsDragging() ||
            args.PointerDeviceType() != PointerDeviceType::Mouse ||
            OnRowButton(args.OriginalSource(), native->hit_target))
          return;
        args.Handled(true);
        if (rename_press_.phase == RenamePressPhase::kReleased) {
          rename_press_ = {};
          context_.delegate.OnTabRenameRequested(native->id);
        } else {
          rename_press_.phase = RenamePressPhase::kArmed;
          context_.tab_rename_trace(
              ShellView::TabRenameTrace::kAwaitingRelease);
        }
      });
  row.pressed = row.hit_target.PointerPressed(
      winrt::auto_revoke,
      [this, native = &row](auto&&,
                            const xaml::Input::PointerRoutedEventArgs& args) {
        if (!native->id || (native->split && native->split->count) ||
            args.Pointer().PointerDeviceType() !=
                winrt::Microsoft::UI::Input::PointerDeviceType::Mouse)
          return;
        const auto buttons =
            args.GetCurrentPoint(native->background).Properties();
        using winrt::Microsoft::UI::Input::PointerUpdateKind;
        if (buttons.PointerUpdateKind() ==
                PointerUpdateKind::LeftButtonPressed &&
            !buttons.IsRightButtonPressed() &&
            !buttons.IsMiddleButtonPressed() &&
            !OnRowButton(args.OriginalSource(), native->hit_target)) {
          if (!native->data.essential) {
            const auto origin = args.GetCurrentPoint(tabs_).Position();
            rename_press_ = {
                native->id, args.Pointer().PointerId(), {origin.X, origin.Y}};
            context_.tab_rename_trace(ShellView::TabRenameTrace::kArmed);
          }
        } else {
          CancelRenameGesture();
        }
        if (buttons.PointerUpdateKind() ==
            winrt::Microsoft::UI::Input::PointerUpdateKind::
                MiddleButtonPressed) {
          native->middle_target = native->id;
          native->middle_pointer = args.Pointer().PointerId();
        }
        if (!native->data.active && buttons.IsLeftButtonPressed() &&
            !buttons.IsRightButtonPressed() && !buttons.IsMiddleButtonPressed())
          ActivateRow(native->id);
      });
  // Resolve a completed middle click against the current tab and preferences.
  row.released = row.hit_target.PointerReleased(
      winrt::auto_revoke,
      [this, native = &row](auto&&,
                            const xaml::Input::PointerRoutedEventArgs& args) {
        if (args.GetCurrentPoint(native->background)
                .Properties()
                .PointerUpdateKind() !=
            winrt::Microsoft::UI::Input::PointerUpdateKind::
                MiddleButtonReleased)
          return;
        const auto target = std::exchange(native->middle_target, TabId{});
        if (!target || target != native->id ||
            native->middle_pointer != args.Pointer().PointerId() ||
            !context_.pointer_over(native->hit_target))
          return;
        if (!context_.delegate.TryMiddleClickSleep(native->id))
          CloseWithPointer(*native);
        args.Handled(true);
      });
  row.capture_lost = row.hit_target.PointerCaptureLost(
      winrt::auto_revoke,
      [native = &row](auto&&, auto&&) { native->middle_target = {}; });
  row.canceled = row.hit_target.PointerCanceled(
      winrt::auto_revoke,
      [this, native = &row](auto&&,
                            const xaml::Input::PointerRoutedEventArgs& args) {
        native->middle_target = {};
        if (rename_press_.tab == native->id &&
            rename_press_.pointer == args.Pointer().PointerId())
          CancelRenameGesture();
      });
  row.entered = row.hit_target.PointerEntered(
      winrt::auto_revoke,
      [this, native = &row](auto&&, auto&&) { SetHovered(*native, true); });
  row.exited = row.hit_target.PointerExited(
      winrt::auto_revoke, [this, native = &row](auto&&, auto&&) {
        if (!context_.pointer_over(native->hit_target)) {
          native->middle_target = {};
          SetHovered(*native, false);
        }
      });
  return result;
}

void TabList::UpdateSleepingTint(TabRow& row) {
  const bool dimmed =
      gray_sleeping_tabs_ && row.id && row.data.sleeping && !row.data.active;
  if (std::exchange(row.dimmed, dimmed) == dimmed)
    return;
  const double opacity = dimmed ? kTokens.sleeping_tab.opacity : 1.0;
  row.title.Opacity(opacity);
  row.image.Opacity(opacity);
  row.glyph.Opacity(opacity);
}

void TabList::UpdateTabRow(TabRecord& record, bool animate_background) {
  if (!record.row)
    return;
  auto& row = *record.row;
  if (row.folder) {
    row.configured = false;
    SetToolTip(row.background, L"");
    row.folder_live_kind = 0;
    row.folder_sign_in_required = false;
    row.folder_live_status.clear();
  }
  row.folder = {};
  if (row.folder_icon)
    row.folder_icon->Root().Visibility(Visibility::Collapsed);
  row.depth = record.depth;
  row.slot = record.slot;
  if (row.status.Margin() != Thickness{})
    row.status.Margin(Thickness{});
  if (!record.group)
    HideSplitRow(row);
  auto& data = row.data;
  const bool attached = Attached(row);
  const auto border = data.active && data.essential && !attached
                          ? context_.brushes.favorite_active_border
                          : context_.brushes.transparent;
  if (row.background.BorderBrush() != border)
    row.background.BorderBrush(border);
  const auto border_width = UniformThickness(
      data.essential ? kTokens.spacing.favorite_active_border_width : 0);
  if (row.background.BorderThickness() != border_width)
    row.background.BorderThickness(border_width);
  if (data.title_dirty) {
    data.native_title = winrt::to_hstring(data.title);
    data.title_dirty = false;
  }
  row.divider.Visibility(Visibility::Collapsed);
  row.active = data.active;
  UpdateSleepingTint(row);
  SetChromeFontSize(row.title, kTokens.type.size);
  const auto foreground =
      data.active ? context_.brushes.text : context_.brushes.chrome_text;
  if (row.title.Foreground() != foreground)
    row.title.Foreground(foreground);
  if (inline_rename_label_ == row.title &&
      inline_rename_.Foreground() != foreground)
    inline_rename_.Foreground(foreground);
  if (row.title.Text() != data.native_title) {
    row.title.Text(data.native_title);
    Accessible(row.background, data.native_title);
  }
  const auto background = data.active && attached ? context_.brushes.transparent
                          : data.active           ? context_.brushes.active
                          : row.hovered ? context_.brushes.hover
                                        : context_.brushes.transparent;
  if ((!row.split || !row.split->count) &&
      row.background.Background() != background) {
    if (animate_background)
      context_.motion.PrepareBackground(row.background,
                                        context_.brushes.high_contrast());
    else
      row.background.BackgroundTransition(nullptr);
    row.background.Background(background);
  }
  row.preview->SetTarget(record.id, data.title, data.url);
  const auto bitmap = Bitmap(data.favicon);
  if (row.image.Source() != bitmap)
    row.image.Source(bitmap);
  row.audio.icon->SetRole(data.muted ? IconRole::kSpeakerOff
                                     : IconRole::kSpeaker);
  const auto& audio_text = record.row->data.muted ? unmute_text_ : mute_text_;
  if (row.audio_text != audio_text) {
    row.audio_text = audio_text;
    SetButtonText(row.audio, audio_text);
  }
  if (data.crashed || data.attention)
    context_.icons.SetPathRole(
        row.status, data.crashed ? IconRole::kWarning : IconRole::kPin,
        kTokens.spacing.icon_size);
  row.close.control.Opacity(data.active || row.hovered ? 1 : 0);
  SizeHorizontalRow(row);
  ApplyRowContent(row);
  UpdateSplitRow(row, animate_background);
}

void TabList::UpdatePinnedReset(TabRow& row, bool visible) {
  if (!row.pinned_reset) {
    if (!visible)
      return;
    row.pinned_reset = Button();
    auto slash = Label(L"/", kTokens.type.size);
    slash.Foreground(context_.brushes.text);
    slash.IsHitTestVisible(false);
    row.pinned_reset.Content(slash);
    row.pinned_reset.HorizontalContentAlignment(
        xaml::HorizontalAlignment::Center);
    row.pinned_reset.VerticalContentAlignment(xaml::VerticalAlignment::Center);
    row.pinned_reset.VerticalAlignment(xaml::VerticalAlignment::Center);
    row.pinned_reset.MinWidth(kTokens.spacing.icon_size);
    row.pinned_reset.MinHeight(0);
    row.pinned_reset.Padding(UniformThickness(0));
    row.pinned_reset.Background(context_.brushes.transparent);
    row.pinned_reset.Foreground(context_.brushes.text);
    Accessible(row.pinned_reset, pinned_reset_text_);
    SetToolTip(row.pinned_reset, pinned_reset_text_);
    row.pinned_reset_clicked = row.pinned_reset.Click(
        winrt::auto_revoke, [this, native = &row](auto&&, auto&&) {
          if (native->id && native->data.away_from_pin)
            context_.delegate.OnPinnedTabReset(native->id);
        });
    Grid::SetColumn(row.pinned_reset, 2);
    row.grid.Children().Append(row.pinned_reset);
  }
  const auto visibility = visible ? Visibility::Visible : Visibility::Collapsed;
  if (row.pinned_reset.Visibility() != visibility)
    row.pinned_reset.Visibility(visibility);
}

void TabList::ApplyRowContent(TabRow& row) {
  if (row.split && row.split->count)
    return;
  const auto& data = row.data;
  const bool audio = data.muted || data.audible;
  const float width = data.active ? tab_widths_.active : tab_widths_.inactive;
  const auto content = horizontal_ && row.folder ? TabRowContent{}
                       : horizontal_ && data.essential
                           ? TabRowContent{.icon = true, .centered = true}
                       : horizontal_ && width > 0
                           ? HorizontalTabContent(width, data.active, audio)
                           : TabRowContent{.icon = true,
                                           .audio = audio,
                                           .close = !icon_only_ && !row.folder,
                                           .centered = icon_only_};
  if (!row.configured || row.content != content) {
    row.content = content;
    row.configured = true;
    using xaml::GridLength;
    using xaml::GridUnitType;
    const bool centered = content.centered;
    const auto columns = row.grid.ColumnDefinitions();
    columns.GetAt(0).Width(
        centered ? GridLength{1, GridUnitType::Star}
                 : GridLength{content.icon
                                  ? (row.folder ? kTokens.folder.size
                                                : kTokens.spacing.icon_size) +
                                        kTokens.spacing.tab_icon_gap
                                  : 0,
                              GridUnitType::Pixel});
    columns.GetAt(1).Width({0, GridUnitType::Auto});
    columns.GetAt(3).Width(centered ? GridLength{0, GridUnitType::Pixel}
                                    : GridLength{1, GridUnitType::Star});
    columns.GetAt(4).Width(
        {0, centered ? GridUnitType::Pixel : GridUnitType::Auto});
    columns.GetAt(6).Width(
        {content.close ? kTokens.spacing.close_button_size : 0,
         GridUnitType::Pixel});
    const auto alignment = centered ? xaml::HorizontalAlignment::Center
                                    : xaml::HorizontalAlignment::Left;
    row.glyph.HorizontalAlignment(alignment);
    row.image.HorizontalAlignment(alignment);
    row.audio.control.HorizontalAlignment(alignment);
    row.audio.control.HorizontalContentAlignment(alignment);
    row.audio.control.Width(centered ? kTokens.spacing.icon_size
                                     : kTokens.spacing.icon_size +
                                           kTokens.spacing.tab_icon_gap);
  }
  const float inset = content.centered ? 0 : FolderRowInset(row.depth);
  row.background.Padding(horizontal_ && row.folder
                             ? Thickness{kTokens.spacing.tab_padding, 0,
                                         kTokens.spacing.tab_padding, 0}
                             : Thickness{inset, 0, 0, 0});
  if (content.centered && inline_rename_host_ == row.grid)
    CloseTabRenameEditor();
  row.title.Visibility(content.centered || inline_rename_host_ == row.grid
                           ? Visibility::Collapsed
                           : Visibility::Visible);
  UpdatePinnedReset(row, !content.centered && !row.folder &&
                             data.away_from_pin &&
                             context_.delegate.CanResetPinnedTabs());
  row.status.Visibility(!content.centered && (data.crashed || data.attention)
                            ? Visibility::Visible
                            : Visibility::Collapsed);
  const auto agent_visibility = data.agent_working && !row.folder
                                    ? Visibility::Visible
                                    : Visibility::Collapsed;
  if (row.agent_working.Visibility() != agent_visibility) {
    row.agent_working.Visibility(agent_visibility);
  }
  row.close.control.Visibility(content.close ? Visibility::Visible
                                             : Visibility::Collapsed);
  const bool bitmap = static_cast<bool>(row.image.Source());
  row.image.Visibility(content.icon && bitmap ? Visibility::Visible
                                              : Visibility::Collapsed);
  row.glyph.Visibility(content.icon && !bitmap ? Visibility::Visible
                                               : Visibility::Collapsed);
  row.audio.control.Visibility(content.audio ? Visibility::Visible
                                             : Visibility::Collapsed);
  const bool show_essential_audio = horizontal_ && data.essential && audio;
  if (show_essential_audio && !row.essential_audio) {
    row.essential_audio =
        std::make_unique<EssentialAudioBadge>(context_, row.background);
    Grid::SetColumn(row.essential_audio->Root(), 0);
    row.grid.Children().Append(row.essential_audio->Root());
  }
  if (row.essential_audio)
    row.essential_audio->Update(show_essential_audio ? row.id : TabId{},
                                data.muted,
                                data.muted ? unmute_text_ : mute_text_);
  row.close.control.IsHitTestVisible(content.close &&
                                     (data.active || row.hovered));
  row.close.control.IsTabStop(data.active && content.close);
}

void TabList::UpdateActiveTab(const ShellViewModel& vm) {
  const TabId active =
      records_.contains(vm.active_tab_row) ? vm.active_tab_row : TabId{};
  if (active == active_tab_ && !vm.changed.Has(Dirty::kMultiPage))
    return;
  const auto previous = std::exchange(active_tab_, active);
  // The active tab's minimum width applies only to a shown, regular tab.
  if (horizontal_)
    LayoutHorizontalRows();
  for (const auto id : {previous, active})
    if (const auto item = records_.find(id); item != records_.end()) {
      if (item->second.row) {
        if (const auto data = context_.delegate.OnTabRequested(id))
          (void)UpdateTabRecord(item->second, *data);
        item->second.row->data.active = id == active;
        UpdateTabRow(item->second);
      }
    }
}

bool TabList::UpdateTabRecord(TabRecord& record, const TabItemVm& tab) {
  auto& data = record.row->data;
  const bool changed =
      data.title != tab.title || data.url != tab.url ||
      data.favicon != tab.favicon || data.active != tab.active ||
      data.audible != tab.audible || data.muted != tab.muted ||
      data.agent_working != tab.agent_working || data.crashed != tab.crashed ||
      data.attention != tab.attention || data.essential != tab.essential ||
      data.sleeping != tab.sleeping || data.away_from_pin != tab.away_from_pin;
  if (changed) {
    if (data.title != tab.title) {
      data.title = tab.title;
      data.title_dirty = true;
    }
    if (data.url != tab.url)
      data.url = tab.url;
    data.favicon = tab.favicon;
    data.active = tab.active;
    data.audible = tab.audible;
    data.agent_working = tab.agent_working;
    data.muted = tab.muted;
    data.crashed = tab.crashed;
    data.attention = tab.attention;
    data.essential = tab.essential;
    data.sleeping = tab.sleeping;
    data.away_from_pin = tab.away_from_pin;
  }
  return changed;
}

void TabList::ReconcileTabs(const ShellViewModel& vm) {
  const bool profile = !rendered_ && EnvFlag("KR_UI_PROFILE");
  const auto started = profile ? std::chrono::steady_clock::now()
                               : std::chrono::steady_clock::time_point{};
  active_tab_ = {};
  desired_.clear();
  ++generation_;
  images_dirty_ = vm.changed.Has(Dirty::kImages);
  strip_items_.clear();
  const auto append_tab = [&](const TabItemVm& tab, std::size_t depth) {
    if (horizontal_)
      strip_items_.push_back({.tab = tab.id, .essential = tab.essential});
    if (tab.active)
      active_tab_ = tab.id;
    const auto [entry, inserted] = records_.try_emplace(tab.id);
    auto& record = entry->second;
    record.id = tab.id;
    if (tab.split_group) {
      auto& identity = split_items_[tab.split_group];
      if (!identity.item)
        identity.item =
            winrt::box_value(winrt::to_hstring(tab.split_group.value));
      identity.seen = generation_;
      split_representatives_.insert_or_assign(winrt::get_abi(identity.item),
                                              tab.id);
      if (record.item != identity.item) {
        record.item = identity.item;
        record.row = nullptr;
        if (const auto container = tabs_.ContainerFromItem(identity.item)) {
          const auto list_item = container.try_as<controls::ListViewItem>();
          if (const auto found = rows_.find(winrt::get_abi(list_item));
              found != rows_.end()) {
            auto& row = *found->second;
            if (const auto previous = records_.find(row.id);
                previous != records_.end() && previous->second.row == &row)
              previous->second.row = nullptr;
            row.id = tab.id;
            SetContainerMarker(row);
            record.row = &row;
          }
        }
      }
    } else if (inserted || record.group) {
      record.item = winrt::box_value(tab.id.value);
      record.row = nullptr;
    }
    record.group = tab.split_group;
    const bool moved = record.depth != depth;
    record.depth = depth;
    record.seen = generation_;
    if (record.row) {
      if (UpdateTabRecord(record, tab) || moved || images_dirty_ ||
          !rendered_ || vm.changed.Has(Dirty::kMultiPage))
        UpdateTabRow(record);
    }
    desired_.push_back(record.item);
  };
  const auto append = [&](std::span<const TabItemVm> section,
                          IInspectable header) {
    if (section.empty())
      return;
    if (header)
      desired_.push_back(header);
    for (const auto& tab : section)
      append_tab(tab, 0);
  };
  const auto append_folders = [&] {
    for (const auto& value : vm.folder_rows) {
      if (value.tab) {
        if (auto tab = context_.delegate.OnTabRequested(value.tab)) {
          if (library_rows_)
            tab->active = false;
          append_tab(*tab, horizontal_ ? 0 : value.depth);
        }
        continue;
      }
      const auto [entry, inserted] = folder_records_.try_emplace(value.folder);
      auto& record = entry->second;
      if (inserted) {
        record.id = value.folder;
        record.item =
            winrt::box_value(std::bit_cast<std::int64_t>(value.folder.value));
      }
      record.seen = generation_;
      record.depth = value.depth;
      record.contains_active = value.contains_active;
      if (horizontal_) {
        strip_items_.push_back({.folder = value.folder, .depth = value.depth});
        if (auto title = FolderTitle(value.folder);
            title != record.chip_title || record.chip_width <= 0) {
          record.chip_width = FolderChipWidth(title);
          record.chip_title = std::move(title);
        }
      }
      UpdateFolderRow(record);
      desired_.push_back(record.item);
    }
  };
  if (horizontal_) {
    // Essentials, each folder and the loose pinned tabs in their own
    // containers, then the remaining tabs.
    append(vm.favorites, nullptr);
    essentials_end_ = desired_.size();
    append_folders();
    folders_end_ = desired_.size();
    append(vm.pinned, nullptr);
    pinned_end_ = desired_.size();
    append(vm.today, nullptr);
    AssignStripSlots();
  } else {
    append_folders();
    append(vm.pinned, library_rows_ ? nullptr : pinned_header_);
    if (!library_rows_ ||
        (!vm.today.empty() && (!vm.pinned.empty() || !vm.folder_rows.empty())))
      desired_.push_back(today_header_);
    const bool show_new =
        new_tab_item_ && vm.layout.tabs == TabLayout::kVertical;
    if (show_new && !narrow_rail_)
      desired_.push_back(new_tab_item_);
    append(vm.today, nullptr);
    if (show_new && narrow_rail_)
      desired_.push_back(new_tab_item_);
  }
  const bool order_changed = displayed_.size() != desired_.size() ||
                             !std::equal(displayed_.begin(), displayed_.end(),
                                         desired_.begin(), SameItem);
  if (displayed_.empty() && !desired_.empty()) {
    // Publish the initial collection in one notification. Later changes
    // retain keyed inserts, moves and removals.
    items_.ReplaceAll(desired_);
    displayed_.assign(desired_.begin(), desired_.end());
  } else if (order_changed) {
    if (library_rows_)
      QueueLibraryReposition();
    // Remove obsolete keys before reconciling positions. Leaving a closed
    // tab in the sequence would move every following tab around that key.
    const auto retained = [this, &vm](const IInspectable& item) {
      if (item == favorites_header_)
        return !horizontal_ && !vm.favorites.empty();
      if (item == pinned_header_)
        return !horizontal_ && !vm.pinned.empty();
      if (item == new_tab_item_)
        return vm.layout.tabs == TabLayout::kVertical;
      if (item == today_header_)
        return !horizontal_ && (!library_rows_ || (!vm.today.empty() &&
                                                   (!vm.pinned.empty() ||
                                                    !vm.folder_rows.empty())));
      const auto value = item.as<foundation::IPropertyValue>();
      if (value.Type() == foundation::PropertyType::Int64) {
        const auto folder = folder_records_.find(
            FolderId{std::bit_cast<std::uint64_t>(value.GetInt64())});
        return folder != folder_records_.end() &&
               folder->second.seen == generation_;
      }
      const auto found = records_.find(TabOf(item));
      return found != records_.end() && found->second.item == item &&
             found->second.seen == generation_;
    };
    for (std::size_t index = displayed_.size(); index-- > 0;) {
      if (!retained(displayed_[index])) {
        items_.RemoveAt(static_cast<std::uint32_t>(index));
        displayed_.erase(displayed_.begin() + index);
      }
    }

    for (std::size_t index = 0; index < desired_.size(); ++index) {
      if (index < displayed_.size() &&
          SameItem(displayed_[index], desired_[index]))
        continue;
      auto existing =
          std::find(displayed_.begin() + std::min(index, displayed_.size()),
                    displayed_.end(), desired_[index]);
      if (existing == displayed_.end()) {
        items_.InsertAt(static_cast<std::uint32_t>(index), desired_[index]);
        displayed_.insert(displayed_.begin() + index, desired_[index]);
        continue;
      }

      // A forward move shifts a contiguous range left by one. Move its
      // original first key once instead of moving every intervening key.
      const auto target = std::find(desired_.begin() + index + 1,
                                    desired_.end(), displayed_[index]);
      const auto target_index =
          static_cast<std::size_t>(target - desired_.begin());
      if (existing == displayed_.begin() + index + 1 &&
          target_index < displayed_.size() &&
          std::equal(displayed_.begin() + index + 1,
                     displayed_.begin() + target_index + 1,
                     desired_.begin() + index, SameItem)) {
        const auto moved = displayed_[index];
        items_.RemoveAt(static_cast<std::uint32_t>(index));
        items_.InsertAt(static_cast<std::uint32_t>(target_index), moved);
        std::rotate(displayed_.begin() + index, displayed_.begin() + index + 1,
                    displayed_.begin() + target_index + 1);
      } else {
        const auto existing_index =
            static_cast<std::uint32_t>(existing - displayed_.begin());
        const auto moved = *existing;
        items_.RemoveAt(existing_index);
        items_.InsertAt(static_cast<std::uint32_t>(index), moved);
        std::rotate(displayed_.begin() + index, existing, existing + 1);
      }
    }
  }
  std::erase_if(records_, [this](const auto& entry) {
    if (entry.second.seen != generation_ && entry.second.row)
      entry.second.row->preview->SetTarget({}, {}, {});
    return entry.second.seen != generation_;
  });
  std::erase_if(split_items_, [this](const auto& entry) {
    if (entry.second.seen == generation_)
      return false;
    split_representatives_.erase(winrt::get_abi(entry.second.item));
    return true;
  });
  std::erase_if(folder_records_, [this](const auto& entry) {
    return entry.second.seen != generation_;
  });
  anchors_dirty_ = true;
  if (profile) {
    const auto elapsed = std::chrono::duration<double, std::milli>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    platform::WriteDefaultLog(
        LogLevel::kInfo,
        std::format("first tab reconcile: {:.3f} ms; native image/title "
                    "preparation limited to realized rows",
                    elapsed));
  }
}

TabId TabList::TabOf(const IInspectable& item) const {
  const auto value = item.try_as<foundation::IPropertyValue>();
  if (!value)
    return {};
  if (value.Type() == foundation::PropertyType::UInt64)
    return TabId{value.GetUInt64()};
  if (value.Type() == foundation::PropertyType::String) {
    const auto split = split_representatives_.find(winrt::get_abi(item));
    if (split != split_representatives_.end())
      return split->second;
  }
  return {};
}

bool TabList::SameItem(const IInspectable& a, const IInspectable& b) {
  if (a == b)
    return true;
  const auto av = a.try_as<foundation::IPropertyValue>();
  const auto bv = b.try_as<foundation::IPropertyValue>();
  return av && bv && av.Type() == foundation::PropertyType::String &&
         bv.Type() == foundation::PropertyType::String &&
         av.GetString() == bv.GetString();
}

ScrollViewer TabList::FindScrollViewer(const xaml::DependencyObject& parent) {
  if (auto scroll = parent.try_as<ScrollViewer>())
    return scroll;
  const auto count = media::VisualTreeHelper::GetChildrenCount(parent);
  for (int index = 0; index < count; ++index) {
    if (auto scroll =
            FindScrollViewer(media::VisualTreeHelper::GetChild(parent, index)))
      return scroll;
  }
  return nullptr;
}

}  // namespace kr::win
