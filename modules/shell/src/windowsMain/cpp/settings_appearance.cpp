#include "settings_appearance.hpp"

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include <algorithm>
#include <cmath>
#include <limits>

#include "krypton/ui/design/icon_roles.generated.hpp"
#include "krypton/ui/layout/horizontal_layout.hpp"
#include "native_appearance.hpp"

namespace kr::win {
controls::TextBlock AppearanceSettings::Text(UiText key, bool heading) {
  auto label = Label(L"", heading ? kTokens.settings.heading_size
                                  : kTokens.settings.body_size);
  BindInterfaceFont(label, InterfaceFontDefault::kSettings);
  label.TextWrapping(xaml::TextWrapping::Wrap);
  label.Foreground(style_.text);
  if (heading)
    label.FontWeight(kSemiBold);
  labels_.push_back({label, key});
  return label;
}
controls::Grid AppearanceSettings::Row(UiText key,
                                       const xaml::UIElement& control,
                                       UiText description) {
  controls::Grid row;
  AddColumn(row, 1, xaml::GridUnitType::Star);
  AddColumn(row, 0, xaml::GridUnitType::Auto);
  AddRow(row, 0, xaml::GridUnitType::Auto);
  AddRow(row, 0, xaml::GridUnitType::Auto);
  row.ColumnSpacing(kTokens.settings.control_gap);
  row.Padding({kTokens.settings.row_inset, kTokens.settings.row_padding,
               kTokens.settings.row_inset, kTokens.settings.row_padding});
  row.MinHeight(kTokens.settings.row_min_height);
  row.BorderBrush(style_.border);
  if (const auto native = control.try_as<controls::Control>()) {
    SetChromeFontSize(native, kTokens.settings.body_size);
    BindInterfaceFont(native, InterfaceFontDefault::kSettings);
  }
  auto label = Text(key);
  label.VerticalAlignment(xaml::VerticalAlignment::Center);
  xaml::Automation::AutomationProperties::SetLabeledBy(control, label);
  controls::StackPanel labels;
  labels.VerticalAlignment(xaml::VerticalAlignment::Center);
  labels.Spacing(kTokens.settings.heading_gap / 2);
  labels.Children().Append(label);
  controls::TextBlock help{nullptr};
  if (description != UiText::kCount) {
    help = Text(description);
    SetChromeFontSize(help, kTokens.settings.description_size);
    help.Foreground(style_.secondary);
    labels.Children().Append(help);
  }
  row.Children().Append(labels);
  auto layout = control.as<xaml::FrameworkElement>();
  if (const auto toggle = control.try_as<controls::ToggleSwitch>())
    style_.Toggle(toggle);
  else if (const auto dropdown = control.try_as<controls::ComboBox>())
    style_.Dropdown(dropdown);
  controls::Grid::SetColumn(layout, 1);
  row.Children().Append(layout);
  SettingRow entry{.grid = row,
                   .label = label,
                   .labels = labels,
                   .detail = help,
                   .control = layout,
                   .input = control.as<xaml::FrameworkElement>()};
  entry.resized = row.SizeChanged(winrt::auto_revoke,
                                  [this](auto&&, auto&&) { ReflowRows(); });
  rows_.push_back(std::move(entry));
  return row;
}

AppearanceSettings::AppearanceSettings(ViewContext& context,
                                       const SettingsStyle& style)
    : context_(context), style_(style), options_(context, style) {
  root_.Spacing(kTokens.settings.section_gap);
  constexpr std::array headings{
      UiText::kSettingsTheme,        UiText::kAppearanceIcons,
      UiText::kAppearanceCorners,    UiText::kAppearanceInterface,
      UiText::kSettingsLayout,       UiText::kSettingsSidebarGroup,
      UiText::kSettingsAddressGroup, UiText::kSettingsTabsGroup,
      UiText::kSettingsWindowGroup,  UiText::kSettingsTabPreviewsGroup};
  for (std::size_t index = 0; index < sections_.size(); ++index) {
    sections_[index].Spacing(kTokens.settings.heading_gap);
    auto heading = Text(headings[index], true);
    heading.Margin({kTokens.settings.row_inset, 0, 0, 0});
    sections_[index].Children().Append(heading);
    if (index == kLayout) {
      groups_[index].Spacing(kTokens.settings.heading_gap);
      sections_[index].Children().Append(groups_[index]);
    } else {
      sections_[index].Children().Append(style_.Card(groups_[index]));
    }
    root_.Children().Append(sections_[index]);
  }
  sections_[kWindow].Children().Append(style_.Card(frameless_));
  tab_behavior_.Spacing(kTokens.settings.heading_gap);
  auto tab_heading = Text(UiText::kSettingsTabBehaviorGroup, true);
  tab_heading.Margin({kTokens.settings.row_inset, 0, 0, 0});
  tab_behavior_.Children().Append(tab_heading);
  tab_behavior_.Children().Append(style_.Card(behavior_rows_));
  for (auto& item : schemes_) {
    item = style_.DropdownItem();
    scheme_.Items().Append(item);
  }
  for (auto& item : materials_) {
    item = style_.DropdownItem();
    material_.Items().Append(item);
  }
  groups_[kTheme].Children().Append(Row(UiText::kSettingsColorScheme, scheme_));
  groups_[kTheme].Children().Append(
      Row(UiText::kSettingsMenuMaterial, material_, UiText::kSettingsMenuHelp));
  for (auto& item : menu_densities_) {
    item = style_.DropdownItem();
    menu_density_.Items().Append(item);
  }
  groups_[kTheme].Children().Append(Row(UiText::kSettingsMenuDensity,
                                        menu_density_,
                                        UiText::kSettingsMenuDensityDetail));
  menu_density_changed_ = menu_density_.SelectionChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) {
        const auto index = menu_density_.SelectedIndex();
        if (!reconciling_ && index >= 0)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kMenuDensity,
               static_cast<std::uint32_t>(index)});
      });
  menu_density_closed_ = menu_density_.DropDownClosed(
      winrt::auto_revoke,
      [this, weak = std::weak_ptr(lifetime_)](auto&&, auto&&) {
        if (!weak.expired())
          context_.hover_changed();
      });
  for (auto& choice : window_material_choices_) {
    choice = style_.DropdownItem();
    window_material_.Items().Append(choice);
  }
  groups_[kWindow].Children().Append(
      Row(UiText::kSettingsWindowMaterial, window_material_,
          UiText::kSettingsWindowMaterialDetail));
  opacity_row_ = Row(UiText::kAppearanceOpacity, options_.opacity,
                     UiText::kAppearanceOpacityDescription);
  groups_[kWindow].Children().Append(opacity_row_);
  window_material_changed_ = window_material_.SelectionChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) {
        const int index = window_material_.SelectedIndex();
        if (!reconciling_ && index >= 0)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kWindowMaterial,
               static_cast<std::uint32_t>(index)});
      });
  show_shadows_.OnContent(winrt::box_value(L""));
  show_shadows_.OffContent(winrt::box_value(L""));
  groups_[kTheme].Children().Append(Row(UiText::kSettingsShowShadows,
                                        show_shadows_,
                                        UiText::kSettingsShowShadowsHelp));
  shadows_changed_ =
      show_shadows_.Toggled(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kShowShadows, show_shadows_.IsOn() ? 1u : 0u});
      });
  groups_[kIcons].Children().Append(options_.packs);
  groups_[kCorners].Children().Append(options_.corners);
  style_.Dropdown(font_picker_);
  font_picker_.IsEnabled(false);
  options_.font.Children().Append(font_picker_);
  font_row_ = Row(UiText::kAppearanceFont, options_.font,
                  UiText::kSettingsInterfaceFontDetail);
  row_height_row_ = Row(UiText::kAppearanceRowHeight, options_.rows);
  reduce_motion_row_ = Row(UiText::kAppearanceReduceMotion, options_.motion);
  animation_speed_row_ = Row(UiText::kAppearanceAnimationSpeed, options_.speed);
  for (const auto& row :
       {font_row_, row_height_row_, reduce_motion_row_, animation_speed_row_})
    groups_[kFont].Children().Append(row);
  BuildInterfaceSwitch();
  groups_[kIcons].Children().Append(
      Row(UiText::kSettingsTwoToneIcons, two_tone_icons_,
          UiText::kSettingsTwoToneIconsDescription));
  two_tone_changed_ =
      two_tone_icons_.Toggled(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kTwoToneIcons,
               two_tone_icons_.IsOn() ? 1u : 0u});
      });
  groups_[kTheme].Children().Append(
      Row(UiText::kSettingsWindowsAccent, windows_accent_,
          UiText::kSettingsWindowsAccentDescription));
  windows_accent_changed_ =
      windows_accent_.Toggled(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kWindowsAccent,
               windows_accent_.IsOn() ? 1u : 0u});
      });
  scheme_changed_ =
      scheme_.SelectionChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_ && scheme_.SelectedIndex() >= 0)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kColorScheme,
               static_cast<std::uint32_t>(scheme_.SelectedIndex())});
      });
  material_changed_ =
      material_.SelectionChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_ && material_.SelectedIndex() >= 0)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kMenuMaterial,
               static_cast<std::uint32_t>(material_.SelectedIndex())});
      });
  for (auto& item : search_bar_choices_) {
    item = style_.DropdownItem();
    search_bar_.Items().Append(item);
  }
  const auto search_row = Row(UiText::kSettingsSearchBarBehavior, search_bar_);
  search_bar_changed_ =
      search_bar_.SelectionChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_ && search_bar_.SelectedIndex() >= 0)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kSearchBarBehavior,
               static_cast<std::uint32_t>(search_bar_.SelectedIndex())});
      });
  search_bar_menu_backdrop_.OnContent(winrt::box_value(L""));
  search_bar_menu_backdrop_.OffContent(winrt::box_value(L""));
  search_bar_menu_backdrop_.VerticalAlignment(xaml::VerticalAlignment::Center);
  const auto search_backdrop_row =
      Row(UiText::kSettingsSearchBarMenuBackdrop, search_bar_menu_backdrop_);
  search_bar_backdrop_changed_ = search_bar_menu_backdrop_.Toggled(
      winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kSearchBarMenuBackdrop,
               search_bar_menu_backdrop_.IsOn() ? 1u : 0u});
      });
  for (auto& item : new_tab_choices_) {
    item = style_.DropdownItem();
  }
  new_tab_.Items().Append(new_tab_choices_[0]);
  new_tab_.Items().Append(new_tab_choices_[1]);
  behavior_rows_.Children().Append(
      Row(UiText::kSettingsNewTabBehavior, new_tab_));
  new_tab_changed_ =
      new_tab_.SelectionChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_ && new_tab_.SelectedIndex() >= 0)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kNewTabBehavior,
               static_cast<std::uint32_t>(new_tab_.SelectedIndex())});
      });
  new_tabs_at_top_.OnContent(winrt::box_value(L""));
  new_tabs_at_top_.OffContent(winrt::box_value(L""));
  new_tabs_at_top_row_ =
      Row(UiText::kNewTabsAtTop, new_tabs_at_top_, UiText::kNewTabsAtTopHelp);
  behavior_rows_.Children().Append(new_tabs_at_top_row_);
  new_tabs_at_top_changed_ =
      new_tabs_at_top_.Toggled(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_)
          context_.delegate.OnSettingsLayoutEdited(
              {LayoutOption::kNewTabsAtTop, new_tabs_at_top_.IsOn()});
      });
  style_.Dropdown(archive_tabs_);
  archive_closed_ = archive_tabs_.DropDownClosed(
      winrt::auto_revoke,
      [this, weak = std::weak_ptr(lifetime_)](auto&&, auto&&) {
        if (!weak.expired())
          context_.hover_changed();
      });
  for (auto& choice : archive_choices_) {
    choice = style_.DropdownItem();
    archive_tabs_.Items().Append(choice);
  }
  behavior_rows_.Children().Append(Row(UiText::kArchiveInactiveTabs,
                                       archive_tabs_,
                                       UiText::kArchiveInactiveTabsHelp));
  archive_changed_ = archive_tabs_.SelectionChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_ && archive_tabs_.SelectedIndex() >= 0)
          context_.delegate.OnBrowserSettingEdited(
              BrowserSetting::kArchiveInactiveTabs,
              static_cast<std::uint32_t>(archive_tabs_.SelectedIndex()));
      });
  middle_click_row_ = Row(UiText::kMiddleClickPinned, middle_click_);
  behavior_rows_.Children().Append(middle_click_row_);
  middle_click_changed_ = middle_click_.SelectionChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_ && middle_click_.SelectedIndex() >= 0)
          context_.delegate.OnSettingsLayoutEdited(
              {LayoutOption::kMiddleClickSleep,
               middle_click_.SelectedIndex() == 1});
      });
  switcher_awake_.OnContent(winrt::box_value(L""));
  switcher_awake_.OffContent(winrt::box_value(L""));
  const auto awake_row = Row(UiText::kTabSwitcherAwakeOnly, switcher_awake_,
                             UiText::kTabSwitcherAwakeHelp);
  switcher_awake_changed_ =
      switcher_awake_.Toggled(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kSwitcherAwakeOnly,
               switcher_awake_.IsOn() ? 1u : 0u});
      });
  gray_sleeping_.OnContent(winrt::box_value(L""));
  gray_sleeping_.OffContent(winrt::box_value(L""));
  groups_[kTabs].Children().Append(Row(UiText::kGraySleepingTabs,
                                       gray_sleeping_,
                                       UiText::kGraySleepingTabsHelp));
  groups_[kTabs].Children().Append(awake_row);
  gray_sleeping_changed_ =
      gray_sleeping_.Toggled(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kGraySleepingTabs,
               gray_sleeping_.IsOn() ? 1u : 0u});
      });
  groups_[kLayout].Children().Append(Text(UiText::kHorizontalTabs));
  groups_[kLayout].Children().Append(horizontal_);
  groups_[kLayout].Children().Append(Text(UiText::kVerticalTabs));
  groups_[kLayout].Children().Append(vertical_);
  tiles_.reserve(SettingsLayouts().size());
  BuildLayouts(true, horizontal_);
  BuildLayouts(false, vertical_);
  for (const auto& option : SettingsLayoutOptions()) {
    ToggleRow entry;
    entry.option = option.option;
    entry.control = controls::ToggleSwitch();
    entry.control.OnContent(winrt::box_value(L""));
    entry.control.OffContent(winrt::box_value(L""));
    entry.control.VerticalAlignment(xaml::VerticalAlignment::Center);
    auto group = groups_[kWindow];
    auto description = UiText::kCount;
    switch (option.option) {
      case LayoutOption::kSeamlessToolbar:
        group = groups_[kLayout];
        description = UiText::kSettingsSeamlessToolbarDetail;
        break;
      case LayoutOption::kSidebarRight:
      case LayoutOption::kNarrowSidebarRail:
        group = groups_[kSidebar];
        if (option.option == LayoutOption::kNarrowSidebarRail)
          description = UiText::kSettingsNarrowRailDetail;
        break;
      case LayoutOption::kCenteredAddress:
      case LayoutOption::kMinimalAddress:
        group = groups_[kAddress];
        break;
      case LayoutOption::kCompactMode:
        description = UiText::kSettingsFramelessDetail;
        [[fallthrough]];
      case LayoutOption::kPinSidebar:
      case LayoutOption::kPinTop:
        group = frameless_;
        if (option.option == LayoutOption::kPinTop)
          description = UiText::kSettingsFramelessPinTopOnlySidebar;
        break;
      default:
        break;
    }
    entry.row = Row(option.label, entry.control, description);
    if (option.option == LayoutOption::kSeamlessToolbar)
      seamless_detail_ = rows_.back().detail;
    if (option.option == LayoutOption::kPinTop)
      pin_top_detail_ = rows_.back().detail;
    if (option.option == LayoutOption::kPinSidebar ||
        option.option == LayoutOption::kPinTop ||
        option.option == LayoutOption::kSeamlessToolbar) {
      auto padding = entry.row.Padding();
      padding.Left += kTokens.settings.row_inset;
      entry.row.Padding(padding);
    }
    entry.changed = entry.control.Toggled(
        winrt::auto_revoke,
        [this, kind = option.option](auto&& sender, auto&&) {
          if (!reconciling_)
            context_.delegate.OnSettingsLayoutEdited(
                {kind, sender.template as<controls::ToggleSwitch>().IsOn()});
        });
    group.Children().Append(entry.row);
    toggles_.push_back(std::move(entry));
  }
  for (auto& choice : page_margin_choices_) {
    choice = style_.DropdownItem();
    page_margins_.Items().Append(choice);
  }
  groups_[kWindow].Children().Append(Row(UiText::kSettingsPageMargins,
                                         page_margins_,
                                         UiText::kSettingsPageMarginsDetail));
  frameless_margins_detail_ = Text(UiText::kSettingsPageMarginsFrameless);
  SetChromeFontSize(frameless_margins_detail_,
                    kTokens.settings.description_size);
  frameless_margins_detail_.Foreground(style_.secondary);
  rows_.back().labels.Children().Append(frameless_margins_detail_);
  page_margins_changed_ = page_margins_.SelectionChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) {
        const int index = page_margins_.SelectedIndex();
        if (!reconciling_ && index >= 0)
          context_.delegate.OnSettingsLayoutEdited(
              {.option = LayoutOption::kPageMargins,
               .page_margins = static_cast<PageMargins>(index)});
      });
  sidebar_width_.SpinButtonPlacementMode(
      controls::NumberBoxSpinButtonPlacementMode::Compact);
  sidebar_width_row_ = Row(UiText::kSettingsSidebarWidth, sidebar_width_);
  groups_[kSidebar].Children().InsertAt(1, sidebar_width_row_);
  width_changed_ =
      sidebar_width_.ValueChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_ && std::isfinite(sidebar_width_.Value()))
          context_.delegate.OnSidebarResized(
              static_cast<float>(sidebar_width_.Value()));
      });
  groups_[kAddress].Children().Append(search_row);
  groups_[kAddress].Children().Append(search_backdrop_row);
  address_glow_.OnContent(winrt::box_value(L""));
  address_glow_.OffContent(winrt::box_value(L""));
  groups_[kAddress].Children().Append(Row(UiText::kSettingsAddressGlow,
                                          address_glow_,
                                          UiText::kSettingsAddressGlowDetail));
  glow_changed_ = address_glow_.Toggled(winrt::auto_revoke, [this](auto&&,
                                                                   auto&&) {
    if (!reconciling_)
      context_.delegate.OnAppearanceEdited(
          {AppearanceOption::kShowAddressGlow, address_glow_.IsOn() ? 1u : 0u});
  });
  for (const auto& item :
       {std::pair{hover_images_, UiText::kSettingsHoverImages},
        std::pair{hover_memory_, UiText::kSettingsHoverMemory}}) {
    item.first.OnContent(winrt::box_value(L""));
    item.first.OffContent(winrt::box_value(L""));
    groups_[kTabPreviews].Children().Append(Row(
        item.second, item.first,
        item.second == UiText::kSettingsHoverImages ? UiText::kSettingsHoverHelp
                                                    : UiText::kCount));
  }
  images_changed_ =
      hover_images_.Toggled(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kHoverImages, hover_images_.IsOn() ? 1u : 0u});
      });
  memory_changed_ =
      hover_memory_.Toggled(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kHoverMemory, hover_memory_.IsOn() ? 1u : 0u});
      });
}

void AppearanceSettings::BuildLayouts(bool horizontal, controls::Grid group) {
  group.ColumnSpacing(kTokens.spacing.tab_padding);
  int column = 0;
  for (const auto& choice : SettingsLayouts()) {
    if (choice.horizontal != horizontal)
      continue;
    LayoutTile tile;
    tile.choice = choice.choice;
    tile.control = controls::RadioButton();
    tile.control.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    tile.control.MinWidth(0);
    tile.control.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
    tile.control.GroupName(L"krypton-browser-layout");
    tile.control.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    tile.frame = controls::Border();
    const auto& preview_style = kTokens.settings_layout_preview;
    tile.frame.MaxWidth(preview_style.card_width);
    SetChromeCorners(tile.frame, UniformCorners(kTokens.radius.tab));
    tile.frame.Padding(UniformThickness(kTokens.spacing.tab_padding));
    tile.frame.BorderThickness(UniformThickness(kTokens.menu.border_width));
    controls::StackPanel content;
    content.Spacing(kTokens.spacing.tab_icon_gap);
    const auto diagram =
        MakeLayoutPreview(choice.choice, style_.layout_preview);
    diagram.MaxWidth(preview_style.diagram_width);
    diagram.MaxHeight(preview_style.diagram_height);
    content.Children().Append(diagram);
    tile.label = Text(choice.label);
    content.Children().Append(tile.label);
    tile.frame.Child(content);
    tile.control.Content(tile.frame);
    AddColumn(group, 1, xaml::GridUnitType::Star);
    controls::Grid::SetColumn(tile.control, column++);
    tile.checked = tile.control.Checked(
        winrt::auto_revoke, [this, selected = choice.choice](auto&&, auto&&) {
          if (!reconciling_)
            context_.delegate.OnSettingsLayoutSelected(selected);
        });
    group.Children().Append(tile.control);
    tiles_.push_back(std::move(tile));
  }
}

void AppearanceSettings::ReflowRows() {
  if (reflowing_rows_)
    return;
  reflowing_rows_ = true;
  struct Reset {
    bool& value;
    ~Reset() { value = false; }
  } reset{reflowing_rows_};
  const auto infinity = std::numeric_limits<float>::infinity();
  for (auto& entry : rows_) {
    const auto padding = entry.grid.Padding();
    const auto available = static_cast<float>(entry.grid.ActualWidth() -
                                              padding.Left - padding.Right);
    if (available <= 0)
      continue;
    entry.label.Measure({infinity, infinity});
    entry.control.MaxWidth(std::numeric_limits<double>::infinity());
    entry.control.Measure({infinity, infinity});
    const bool stacked =
        !SettingsRowFits(available, entry.label.DesiredSize().Width,
                         entry.control.DesiredSize().Width,
                         static_cast<float>(entry.grid.ColumnSpacing()));
    entry.control.MaxWidth(available);
    if (entry.stacked == stacked)
      continue;
    entry.stacked = stacked;
    controls::Grid::SetRow(entry.control, stacked ? 1 : 0);
    controls::Grid::SetColumn(entry.control, stacked ? 0 : 1);
    controls::Grid::SetColumnSpan(entry.control, stacked ? 2 : 1);
    controls::Grid::SetColumnSpan(entry.labels, stacked ? 2 : 1);
    entry.grid.RowSpacing(stacked ? kTokens.spacing.tab_icon_gap : 0);
  }
}

void AppearanceSettings::RequestFonts() {
  fonts_requested_ = true;
  text_ready_ = false;
  font_changed_ =
      font_picker_.SelectionChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
        const auto choice = font_picker_.SelectedIndex();
        if (reconciling_ || !fonts_ready_ || choice < 0 ||
            static_cast<std::size_t>(choice) >= fonts_.size())
          return;
        const auto& name = fonts_[choice].family;
        if (choice != 0 && name.empty())
          return;
        if (context_.retry_interface_font)
          context_.retry_interface_font(name);
        context_.delegate.OnInterfaceFontSelected(name);
      });
  font_closed_ = font_picker_.DropDownClosed(
      winrt::auto_revoke,
      [this, weak = std::weak_ptr(lifetime_)](auto&&, auto&&) {
        if (!weak.expired())
          context_.hover_changed();
      });
  RequestFontChoices(
      root_.DispatcherQueue(),
      [this, weak = std::weak_ptr(lifetime_)](std::vector<FontChoice> choices) {
        if (!weak.expired())
          SetFontChoices(std::move(choices));
      });
}

void AppearanceSettings::SetFontChoices(std::vector<FontChoice> choices) {
  try {
    // The ComboBox realises the text visuals from the retained choice data.
    font_picker_.ItemTemplate(
        xaml::Markup::XamlReader::Load(
            LR"(<DataTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"><TextBlock Text="{Binding [Label]}" AutomationProperties.Name="{Binding [Label]}" FontFamily="{Binding [Family]}" VerticalAlignment="Center" TextTrimming="CharacterEllipsis"/></DataTemplate>)")
            .as<xaml::DataTemplate>());
    auto items = winrt::single_threaded_observable_vector<IInspectable>();
    default_font_ = style_.DropdownItem();
    bundled_fonts_ = style_.DropdownItem();
    installed_fonts_ = style_.DropdownItem();
    bundled_fonts_.IsEnabled(false);
    installed_fonts_.IsEnabled(false);
    default_font_.Content(winrt::box_value(font_default_label_));
    bundled_fonts_.Content(winrt::box_value(font_bundled_label_));
    installed_fonts_.Content(winrt::box_value(font_installed_label_));
    items.Append(default_font_);
    fonts_.emplace_back();
    bool bundled = false, installed = false;
    for (auto& choice : choices) {
      if (choice.bundled) {
        if (!bundled) {
          bundled = true;
          items.Append(bundled_fonts_);
          fonts_.emplace_back();
        }
      } else {
        if (!installed) {
          installed = true;
          items.Append(installed_fonts_);
          fonts_.emplace_back();
        }
      }
      winrt::Windows::Foundation::Collections::PropertySet item;
      item.Insert(L"Label", winrt::box_value(winrt::to_hstring(choice.label)));
      auto font = CachedInterfaceFont(choice.source);
      if (!font)
        font = CachedInterfaceFont(
            winrt::to_hstring(kTokens.settings.font_family));
      item.Insert(L"Family", font);
      items.Append(item);
      fonts_.push_back(std::move(choice));
    }
    font_picker_.ItemsSource(items);
    fonts_ready_ = true;
    ReconcileFontSelection();
    font_picker_.IsEnabled(true);
  } catch (const winrt::hresult_error&) {
    font_picker_.IsEnabled(false);
  }
}

void AppearanceSettings::ReconcileFontSelection() {
  if (!fonts_ready_)
    return;
  const auto match =
      std::ranges::find(fonts_, selected_font_, &FontChoice::family);
  const auto index = match == fonts_.end() || match->source.empty()
                         ? 0
                         : static_cast<int>(match - fonts_.begin());
  if (font_picker_.SelectedIndex() != index) {
    const bool prior = std::exchange(reconciling_, true);
    font_picker_.SelectedIndex(index);
    reconciling_ = prior;
  }
}

void AppearanceSettings::Render(const ShellViewModel::SettingsVm& vm,
                                UiTextView text,
                                const ThemeVm& theme,
                                bool refresh_text) {
  reconciling_ = true;
  struct Reset {
    bool& value;
    ~Reset() { value = false; }
  } reset{reconciling_};
  const auto show = [](const xaml::UIElement& element, bool visible) {
    const auto state =
        visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
    if (element.Visibility() != state)
      element.Visibility(state);
  };
  const bool appearance = vm.state.appearance_editable;
  const bool layout = vm.state.layout_editable;
  const bool vertical = TabLayoutOf(vm.layout.flags) == TabLayout::kVertical;
  const bool advanced = appearance && vm.appearance.customization.available;
  show(sections_[kTheme], appearance);
  show(sections_[kIcons], appearance);
  show(sections_[kCorners], advanced);
  const bool show_fonts =
      vm.appearance_visible && appearance && vm.interface_font.has_value();
  show(font_row_, advanced || show_fonts);
  show(font_picker_, show_fonts);
  show(row_height_row_, advanced);
  show(reduce_motion_row_, advanced);
  show(animation_speed_row_, advanced);
  if (show_fonts && !fonts_requested_)
    RequestFonts();
  if (show_fonts && selected_font_ != *vm.interface_font) {
    selected_font_ = *vm.interface_font;
    ReconcileFontSelection();
  }
  show(sections_[kLayout], layout);
  show(sections_[kSidebar], layout && vertical);
  show(sections_[kAddress], layout || appearance);
  show(sections_[kTabs], appearance);
  show(sections_[kWindow], layout || appearance);
  show(opacity_row_, advanced && vm.appearance.window_material ==
                                     WindowMaterialKind::kAcrylic);
  show(sections_[kTabPreviews], appearance);
  const bool text_changed = !text_ready_ || refresh_text;
  const bool switchable = RenderInterfaceSwitch(vm.browser, text, text_changed);
  show(sections_[kFont], advanced || show_fonts || switchable);
  if (text_changed) {
    font_default_label_ = NativeText(UiText::kMaterialDefault, text);
    font_bundled_label_ = NativeText(UiText::kSettingsBundledFonts, text);
    font_installed_label_ = NativeText(UiText::kSettingsInstalledFonts, text);
    if (fonts_ready_) {
      default_font_.Content(winrt::box_value(font_default_label_));
      bundled_fonts_.Content(winrt::box_value(font_bundled_label_));
      installed_fonts_.Content(winrt::box_value(font_installed_label_));
    }
    for (const auto& entry : labels_) {
      const auto value = NativeText(entry.key, text);
      if (entry.label.Text() != value)
        entry.label.Text(value);
    }
    const auto schemes = SettingsColorSchemes(),
               materials = SettingsMenuMaterials();
    for (std::size_t i = 0; i < schemes.size(); ++i)
      schemes_[i].Content(winrt::box_value(NativeText(schemes[i], text)));
    for (std::size_t i = 0; i < materials.size(); ++i)
      materials_[i].Content(winrt::box_value(NativeText(materials[i], text)));
    constexpr std::array densities{UiText::kSettingsMenuDensityMinimal,
                                   UiText::kSettingsMenuDensityCompact,
                                   UiText::kSettingsMenuDensityNormal};
    for (std::size_t i = 0; i < densities.size(); ++i)
      menu_densities_[i].Content(
          winrt::box_value(NativeText(densities[i], text)));
    text_ready_ = true;
  }
  constexpr std::array search_bar_labels{UiText::kSearchBarNormal,
                                         UiText::kSearchBarFloatingOnType,
                                         UiText::kSearchBarAlwaysFloating};
  for (std::size_t i = 0; i < search_bar_labels.size(); ++i)
    search_bar_choices_[i].Content(
        winrt::box_value(NativeText(search_bar_labels[i], text)));
  const auto show_row = [&](const xaml::FrameworkElement& control,
                            bool visible) {
    for (const auto& entry : rows_)
      if (entry.input == control) {
        show(entry.grid, visible);
        return;
      }
  };
  for (const auto& control : std::array<xaml::FrameworkElement, 3>{
           search_bar_, search_bar_menu_backdrop_, address_glow_})
    show_row(control, appearance);
  address_glow_.IsEnabled(appearance);
  const bool glow = !vm.appearance.flags.Has(AppearanceFlag::kHideAddressGlow);
  if (address_glow_.IsOn() != glow)
    address_glow_.IsOn(glow);
  search_bar_.IsEnabled(vm.state.appearance_editable);
  const auto search_behavior =
      static_cast<int>(SelectedSearchBarBehavior(vm.appearance));
  if (search_bar_.SelectedIndex() != search_behavior)
    search_bar_.SelectedIndex(search_behavior);
  Accessible(search_bar_, NativeText(UiText::kSettingsSearchBarBehavior, text));
  search_bar_menu_backdrop_.IsEnabled(vm.state.appearance_editable);
  search_bar_menu_backdrop_.IsOn(
      vm.appearance.flags.Has(AppearanceFlag::kSearchBarMenuBackdrop));
  Accessible(search_bar_menu_backdrop_,
             NativeText(UiText::kSettingsSearchBarMenuBackdrop, text));
  constexpr std::array new_tab_labels{UiText::kNewTabOpensSearchBar,
                                      UiText::kNewTabOpensPage,
                                      UiText::kNewTabOpensAgentChat};
  for (std::size_t i = 0; i < new_tab_labels.size(); ++i)
    new_tab_choices_[i].Content(
        winrt::box_value(NativeText(new_tab_labels[i], text)));
  show_row(new_tab_, appearance);
  new_tab_.IsEnabled(appearance);
  const bool agent_chat =
      vm.appearance.flags.Has(AppearanceFlag::kAgentChatAvailable);
  const auto items = new_tab_.Items();
  constexpr auto chat_index =
      static_cast<std::uint32_t>(NewTabBehavior::kAgentChat);
  if (agent_chat && items.Size() == chat_index) {
    items.Append(new_tab_choices_[chat_index]);
  } else if (!agent_chat && items.Size() > chat_index) {
    items.RemoveAt(chat_index);
  }
  const auto new_tab = static_cast<int>(SelectedNewTabBehavior(vm.appearance));
  if (new_tab_.SelectedIndex() != new_tab)
    new_tab_.SelectedIndex(new_tab);
  Accessible(new_tab_, NativeText(UiText::kSettingsNewTabBehavior, text));
  Accessible(new_tabs_at_top_, NativeText(UiText::kNewTabsAtTop, text));
  constexpr std::array archive_labels{
      UiText::kArchiveNever, UiText::kArchiveAfter12Hours,
      UiText::kArchiveAfter24Hours, UiText::kArchiveAfter7Days,
      UiText::kArchiveAfter30Days};
  if (text_changed) {
    for (std::size_t i = 0; i < archive_labels.size(); ++i)
      archive_choices_[i].Content(
          winrt::box_value(NativeText(archive_labels[i], text)));
    Accessible(archive_tabs_, NativeText(UiText::kArchiveInactiveTabs, text));
  }
  constexpr auto archive_control = SettingsControl::kArchiveInactiveTabs;
  constexpr auto archive_setting = BrowserSetting::kArchiveInactiveTabs;
  const auto* browser = vm.browser;
  const bool show_archive = browser && browser->Supports(archive_control);
  show_row(archive_tabs_, show_archive);
  if (show_archive) {
    archive_tabs_.IsEnabled(browser->editable &&
                            !browser->Managed(archive_control) &&
                            !browser->Pending(archive_setting));
    const auto value =
        static_cast<int>(browser->value.ValueOf(archive_setting));
    if (archive_tabs_.SelectedIndex() != value)
      archive_tabs_.SelectedIndex(value);
  }
  switcher_awake_.IsEnabled(vm.state.appearance_editable);
  switcher_awake_.IsOn(
      vm.appearance.flags.Has(AppearanceFlag::kSwitcherAwakeOnly));
  Accessible(switcher_awake_, NativeText(UiText::kTabSwitcherAwakeOnly, text));
  gray_sleeping_.IsEnabled(vm.state.appearance_editable);
  gray_sleeping_.IsOn(
      !vm.appearance.flags.Has(AppearanceFlag::kFullColorSleepingTabs));
  Accessible(gray_sleeping_, NativeText(UiText::kGraySleepingTabs, text));
  show_shadows_.IsEnabled(vm.state.appearance_editable);
  show_shadows_.IsOn(!vm.appearance.flags.Has(AppearanceFlag::kHideShadows));
  Accessible(show_shadows_, NativeText(UiText::kSettingsShowShadows, text));
  scheme_.IsEnabled(vm.state.appearance_editable);
  material_.IsEnabled(vm.state.appearance_editable);
  menu_density_.IsEnabled(appearance);
  const int density = static_cast<int>(MenuDensityOf(vm.appearance.flags));
  if (menu_density_.SelectedIndex() != density)
    menu_density_.SelectedIndex(density);
  options_.Render(vm.appearance, text, text_changed,
                  vm.state.icon_pack_editable);
  two_tone_icons_.IsEnabled(vm.state.appearance_editable);
  const bool two_tone =
      !vm.appearance.flags.Has(AppearanceFlag::kMonochromeIcons);
  if (two_tone_icons_.IsOn() != two_tone)
    two_tone_icons_.IsOn(two_tone);
  Accessible(two_tone_icons_, NativeText(UiText::kSettingsTwoToneIcons, text));
  windows_accent_.IsEnabled(vm.state.appearance_editable);
  const bool windows_accent =
      vm.appearance.flags.Has(AppearanceFlag::kWindowsAccent);
  if (windows_accent_.IsOn() != windows_accent)
    windows_accent_.IsOn(windows_accent);
  Accessible(windows_accent_, NativeText(UiText::kSettingsWindowsAccent, text));
  if (scheme_.SelectedIndex() != static_cast<int>(vm.appearance.scheme))
    scheme_.SelectedIndex(static_cast<int>(vm.appearance.scheme));
  if (material_.SelectedIndex() !=
      static_cast<int>(vm.appearance.menu_material))
    material_.SelectedIndex(static_cast<int>(vm.appearance.menu_material));
  Accessible(scheme_, NativeText(UiText::kSettingsColorScheme, text));
  Accessible(material_, NativeText(UiText::kSettingsMenuMaterial, text));
  if (text_changed) {
    constexpr std::array labels{
        UiText::kWindowMaterialSolid, UiText::kWindowMaterialMica,
        UiText::kWindowMaterialMicaAlt, UiText::kWindowMaterialAcrylic};
    for (std::size_t i = 0; i < labels.size(); ++i)
      window_material_choices_[i].Content(
          winrt::box_value(NativeText(labels[i], text)));
  }
  const int window_material = static_cast<int>(vm.appearance.window_material);
  if (window_material_.SelectedIndex() != window_material)
    window_material_.SelectedIndex(window_material);
  if (window_material_.IsEnabled() != appearance)
    window_material_.IsEnabled(appearance);
  for (auto& tile : tiles_) {
    const bool selected = tile.choice == vm.selected_layout;
    tile.control.IsEnabled(vm.state.layout_editable);
    const auto checked = tile.control.IsChecked();
    if (!checked || checked.Value() != selected)
      tile.control.IsChecked(selected);
    auto& brushes = context_.brushes;
    const auto border = !selected                 ? brushes.menu_border
                        : brushes.high_contrast() ? brushes.active
                                                  : brushes.For(theme.accent);
    if (tile.frame.BorderBrush() != border)
      tile.frame.BorderBrush(border);
    Accessible(tile.control, tile.label.Text());
  }
  const bool pin_top_inapplicable = layout && SingleFrameless(vm.layout.flags);
  if (text_changed) {
    constexpr std::array names{UiText::kSettingsPageMarginsStandard,
                               UiText::kSettingsPageMarginsCompact,
                               UiText::kSettingsPageMarginsMinimal};
    for (std::size_t index = 0; index < names.size(); ++index)
      page_margin_choices_[index].Content(
          winrt::box_value(NativeText(names[index], text)));
  }
  const bool frameless = Frameless(vm.layout.flags);
  if (page_margins_.IsEnabled() != (layout && !frameless))
    page_margins_.IsEnabled(layout && !frameless);
  show(frameless_margins_detail_, frameless);
  for (const auto& row : rows_)
    if (row.input == page_margins_) {
      show(row.detail, !frameless);
      break;
    }
  const auto margins = static_cast<int>(PageMarginsOf(vm.layout.flags));
  if (page_margins_.SelectedIndex() != margins)
    page_margins_.SelectedIndex(margins);
  show(pin_top_detail_, pin_top_inapplicable);
  for (auto& row : toggles_) {
    const bool available =
        layout && LayoutOptionAvailable(vm.layout, row.option);
    if (row.option == LayoutOption::kSeamlessToolbar) {
      const auto detail =
          NativeText(available ? UiText::kSettingsSeamlessToolbarDetail
                               : UiText::kSettingsSeamlessToolbarUnavailable,
                     text);
      if (seamless_detail_.Text() != detail)
        seamless_detail_.Text(detail);
    }
    show(row.row,
         available ||
             (layout && row.option == LayoutOption::kSeamlessToolbar) ||
             (row.option == LayoutOption::kPinTop && pin_top_inapplicable));
    if (row.control.IsEnabled() != available)
      row.control.IsEnabled(available);
    const bool on = LayoutOptionValue(vm.layout, row.option);
    if (row.control.IsOn() != on)
      row.control.IsOn(on);
  }
  sidebar_width_row_.Visibility(vertical ? xaml::Visibility::Visible
                                         : xaml::Visibility::Collapsed);
  const bool can_place_tabs =
      vm.state.layout_editable &&
      LayoutOptionAvailable(vm.layout, LayoutOption::kNewTabsAtTop);
  new_tabs_at_top_row_.Visibility(can_place_tabs ? xaml::Visibility::Visible
                                                 : xaml::Visibility::Collapsed);
  new_tabs_at_top_.IsEnabled(can_place_tabs);
  new_tabs_at_top_.IsOn(
      LayoutOptionValue(vm.layout, LayoutOption::kNewTabsAtTop));
  const bool can_sleep =
      vm.state.layout_editable && vm.browser->sleep_available;
  middle_click_row_.Visibility(can_sleep ? xaml::Visibility::Visible
                                         : xaml::Visibility::Collapsed);
  middle_click_.IsEnabled(can_sleep);
  if (refresh_text || middle_click_.Items().Size() == 0) {
    middle_click_.Items().Clear();
    middle_click_.Items().Append(
        winrt::box_value(NativeText(UiText::kMiddleClickClose, text)));
    middle_click_.Items().Append(
        winrt::box_value(NativeText(UiText::kMiddleClickSleep, text)));
  }
  middle_click_.SelectedIndex(
      vm.layout.flags.Has(LayoutFlag::kMiddleClickSleep) ? 1 : 0);
  sidebar_width_.IsEnabled(vm.state.layout_editable);
  sidebar_width_.Minimum(vm.minimum_sidebar_width);
  sidebar_width_.Maximum(kTokens.sidebar.max_width);
  sidebar_width_.Value(vm.layout.sidebar_width > 0
                           ? vm.layout.sidebar_width
                           : kTokens.sidebar.default_width);
  Accessible(sidebar_width_, NativeText(UiText::kSettingsSidebarWidth, text));
  hover_images_.IsEnabled(vm.state.appearance_editable);
  hover_memory_.IsEnabled(vm.state.appearance_editable);
  hover_images_.IsOn(
      !vm.appearance.flags.Has(AppearanceFlag::kHideHoverImages));
  hover_memory_.IsOn(
      !vm.appearance.flags.Has(AppearanceFlag::kHideHoverMemory));
  Accessible(hover_images_, NativeText(UiText::kSettingsHoverImages, text));
  Accessible(hover_memory_, NativeText(UiText::kSettingsHoverMemory, text));
  show(tab_behavior_, vm.state.section == SettingsSection::kGeneral &&
                          (appearance || can_sleep));
  const auto divide = [](const controls::StackPanel& group) {
    bool first = true;
    for (const auto& child : group.Children()) {
      if (const auto row = child.try_as<controls::Grid>();
          row && row.Visibility() == xaml::Visibility::Visible) {
        const xaml::Thickness divider{
            0, first ? 0 : kTokens.settings.border_width, 0, 0};
        if (row.BorderThickness() != divider)
          row.BorderThickness(divider);
        first = false;
      }
    }
  };
  for (std::size_t index = 0; index < groups_.size(); ++index)
    if (index != kLayout)
      divide(groups_[index]);
  divide(frameless_);
  divide(behavior_rows_);
  if (text_changed)
    ReflowRows();
}
bool AppearanceSettings::Focus(UiText key) {
  if (key == UiText::kSettingsInterfaceFont && fonts_ready_) {
    font_picker_.StartBringIntoView();
    return font_picker_.Focus(xaml::FocusState::Programmatic);
  }
  if (options_.Focus(key))
    return true;
  if (key == UiText::kSettingsLayout && !tiles_.empty()) {
    tiles_.front().control.StartBringIntoView();
    return tiles_.front().control.Focus(xaml::FocusState::Programmatic);
  }
  for (const auto& label : labels_)
    if (label.key == key)
      for (const auto& row : rows_)
        if (row.label == label.label) {
          row.grid.StartBringIntoView();
          return row.input.Focus(xaml::FocusState::Programmatic);
        }
  return false;
}
}  // namespace kr::win
