#include "workspace_picker_tabs.hpp"

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Windows.System.h>

#include <cmath>

#include "icon_view.hpp"
#include "krypton/ui/design/workspace_picker.generated.hpp"
#include "native_appearance.hpp"
#include "view_context.hpp"

namespace kr::win {
namespace {
constexpr auto& kPicker = design::kWorkspacePickerTokens.workspace_picker_tabs;
namespace keys = winrt::Windows::System;

// The highlight paints the tab's own Background, which the picker sets to its
// recoloured brush. The states change only opacity, so the template looks up
// no resources: keys in a control's Resources aren't visible to a runtime
// template's {ThemeResource} references, and the parse fails at layout.
controls::ControlTemplate HeaderTemplate() {
  return xaml::Markup::XamlReader::Load(
             LR"(
<ControlTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
                 xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
                 TargetType="TabViewItem">
  <Grid Background="Transparent">
    <VisualStateManager.VisualStateGroups>
      <VisualStateGroup x:Name="CommonStates">
        <VisualState x:Name="Normal"/>
        <VisualState x:Name="PointerOver">
          <VisualState.Setters>
            <Setter Target="TabFace.Opacity" Value="1"/>
          </VisualState.Setters>
        </VisualState>
        <VisualState x:Name="Pressed">
          <VisualState.Setters>
            <Setter Target="TabFace.Opacity" Value="1"/>
          </VisualState.Setters>
        </VisualState>
        <VisualState x:Name="Selected">
          <VisualState.Setters>
            <Setter Target="TabFace.Opacity" Value="1"/>
          </VisualState.Setters>
        </VisualState>
        <VisualState x:Name="PointerOverSelected">
          <VisualState.Setters>
            <Setter Target="TabFace.Opacity" Value="1"/>
          </VisualState.Setters>
        </VisualState>
        <VisualState x:Name="PressedSelected">
          <VisualState.Setters>
            <Setter Target="TabFace.Opacity" Value="1"/>
          </VisualState.Setters>
        </VisualState>
      </VisualStateGroup>
    </VisualStateManager.VisualStateGroups>
    <Border x:Name="TabFace" Background="{TemplateBinding Background}"
            CornerRadius="{TemplateBinding CornerRadius}" Opacity="0"/>
    <ContentPresenter x:Name="ContentPresenter" Margin="{TemplateBinding Padding}"
                      HorizontalAlignment="Center" VerticalAlignment="Center"/>
  </Grid>
</ControlTemplate>)")
      .as<controls::ControlTemplate>();
}
}  // namespace

WorkspacePickerTabs::WorkspacePickerTabs(ViewContext& context,
                                         bool allow_empty,
                                         bool icons_only,
                                         Task clear)
    : context_(context), icons_only_(icons_only) {
  root_.Width(kPicker.width);
  controls::Grid header;
  header.Padding({kPicker.header_inline, kPicker.header_block,
                  kPicker.header_inline, kPicker.header_block});
  AddColumn(header, kPicker.side_slot, xaml::GridUnitType::Pixel);
  AddColumn(header, 1, xaml::GridUnitType::Star);
  AddColumn(header, kPicker.side_slot, xaml::GridUnitType::Pixel);

  tabs_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  tabs_.AllowFocusOnInteraction(false);
  tabs_.IsAddTabButtonVisible(false);
  tabs_.CanDragTabs(false);
  tabs_.CanReorderTabs(false);
  tabs_.AllowDropTabs(false);
  tabs_.TabWidthMode(controls::TabViewWidthMode::SizeToContent);
  tabs_.Padding({});
  tabs_.Resources().Insert(winrt::box_value(L"TabViewBorderBrush"),
                           context_.brushes.transparent);
  const auto style = HeaderTemplate();
  for (std::size_t i = 0; i < headers_.size(); ++i) {
    auto& tab = headers_[i];
    tab.IsClosable(false);
    tab.AllowFocusOnInteraction(false);
    tab.MinHeight(kPicker.tab_min_height);
    tab.MinWidth(0);
    tab.Padding({kPicker.tab_padding, 0, kPicker.tab_padding, 0});
    SetChromeCorners(tab, UniformCorners(kPicker.tab_radius));
    tab.Margin({0, 0, i == 0 ? kPicker.tab_gap : 0, 0});
    tab.Template(style);
    tab.Background(highlight_);
    titles_[i] = Label(L"", kPicker.tab_text_size);
    titles_[i].FontWeight(kSemiBold);
    titles_[i].Foreground(context_.brushes.chrome_text);
    tab.Header(titles_[i]);
    if (i == 0 && icons_only_)
      continue;
    tabs_.TabItems().Append(tab);
  }
  if (icons_only_) {
    headers_[1].IsHitTestVisible(false);
    headers_[1].IsTabStop(false);
  }
  tabs_.SelectedItem(headers_[icons_only_ ? 1 : 0]);
  controls::Grid::SetColumn(tabs_, 1);
  header.Children().Append(tabs_);

  remove_ = PackButton(context_.icons, context_.brushes, IconRole::kRemove, L"",
                       std::move(clear), kTokens.spacing.icon_size);
  remove_->control.AllowFocusOnInteraction(false);
  remove_->control.Width(kPicker.side_slot);
  remove_->control.Height(kPicker.side_slot);
  remove_->control.MinWidth(0);
  remove_->control.MinHeight(0);
  remove_->control.Padding({});
  remove_->control.Opacity(allow_empty ? 1 : 0);
  remove_->control.IsHitTestVisible(allow_empty);
  remove_->control.IsTabStop(allow_empty);
  const auto view = allow_empty
                        ? xaml::Automation::Peers::AccessibilityView::Content
                        : xaml::Automation::Peers::AccessibilityView::Raw;
  xaml::Automation::AutomationProperties::SetAccessibilityView(remove_->control,
                                                               view);
  controls::Grid::SetColumn(remove_->control, 2);
  header.Children().Append(remove_->control);
  root_.Children().Append(header);

  viewport_.Width(kPicker.width);
  strip_.Width(icons_only_ ? kPicker.width : 2 * kPicker.width);
  strip_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  for (std::size_t i = 0; i < pages_.size(); ++i) {
    if (!i && icons_only_)
      continue;
    AddColumn(strip_, kPicker.width, xaml::GridUnitType::Pixel);
    controls::Grid::SetColumn(pages_[i], icons_only_ ? 0 : static_cast<int>(i));
    pages_[i].Spacing(kTokens.workspace_picker.gap);
    strip_.Children().Append(pages_[i]);
  }
  viewport_.Clip(clip_);
  viewport_.Children().Append(strip_);
  root_.Children().Append(viewport_);
  resized_ = viewport_.SizeChanged(
      winrt::auto_revoke, [this](auto&&, const auto& args) {
        clip_.Rect({0, 0, kPicker.width, args.NewSize().Height});
      });
  Display(icons_only_ ? 1u : 0u, false);
  changed_ = tabs_.SelectionChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
    if (!tabs_.SelectedItem())
      return;
    const auto index = tabs_.SelectedItem() == headers_[1] ? 1u : 0u;
    if (index == selected_)
      return;
    Display(index, true);
    if (on_change)
      on_change(ShowsIcons());
  });
  keys_ = tabs_.PreviewKeyDown(
      winrt::auto_revoke, [this](auto&&, const auto& args) {
        if (icons_only_ || (args.Key() != keys::VirtualKey::Left &&
                            args.Key() != keys::VirtualKey::Right))
          return;
        const auto next = ShowsIcons() ? 0u : 1u;
        args.Handled(true);
        tabs_.SelectedItem(headers_[next]);
        (void)headers_[next].Focus(xaml::FocusState::Keyboard);
      });
  RefreshTheme();
}

void WorkspacePickerTabs::Display(std::size_t index, bool animate) {
  selected_ = index;
  const bool motion =
      animate && context_.motion.Enabled(context_.brushes.high_contrast());
  if (motion)
    transition_.Duration(Ms(context_.motion.Duration(kPicker.page_slide_ms)));
  strip_.TranslationTransition(motion ? transition_ : nullptr);
  strip_.Translation({index && !icons_only_ ? -kPicker.width : 0, 0, 0});
  for (std::size_t i = 0; i < pages_.size(); ++i) {
    const bool visible = i == index;
    pages_[i].IsHitTestVisible(visible);
    xaml::Automation::AutomationProperties::SetAccessibilityView(
        pages_[i], visible ? xaml::Automation::Peers::AccessibilityView::Content
                           : xaml::Automation::Peers::AccessibilityView::Raw);
  }
}

void WorkspacePickerTabs::Select(bool icons) {
  const auto index = icons || icons_only_ ? 1u : 0u;
  if (index != selected_)
    tabs_.SelectedItem(headers_[index]);
}

void WorkspacePickerTabs::SetText(const winrt::hstring& emojis,
                                  const winrt::hstring& icons,
                                  const winrt::hstring& remove) {
  const std::array labels{emojis, icons};
  for (std::size_t i = 0; i < labels.size(); ++i)
    if (titles_[i].Text() != labels[i]) {
      titles_[i].Text(labels[i]);
      Accessible(headers_[i], labels[i]);
    }
  SetButtonText(*remove_, remove);
}

void WorkspacePickerTabs::RefreshTheme() {
  auto fill = context_.brushes.text.Color();
  if (context_.brushes.high_contrast()) {
    fill = context_.brushes.hover.Color();
  } else {
    fill.A = static_cast<std::uint8_t>(
        std::lround(kPicker.contrast_fill_opacity * 255));
  }
  if (highlight_.Color() != fill)
    highlight_.Color(fill);
}
}  // namespace kr::win
