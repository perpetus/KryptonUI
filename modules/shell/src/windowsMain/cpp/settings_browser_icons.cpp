#include "settings_browser_icons.hpp"

#include <shcore.h>
#include <shlwapi.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.h>

#include <algorithm>

#include "krypton/ui/platform/platform.hpp"
#include "native_appearance.hpp"
#include "window_app_icon.hpp"

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace kr::win {
namespace {
constexpr std::array<UiText, kBrowserIconCount> kLabels{
    UiText::kBrowserIconDefault,      UiText::kBrowserIconClassicBlue,
    UiText::kBrowserIconBlackGold,    UiText::kBrowserIconIridescentPearl,
    UiText::kBrowserIconNeonPurple,   UiText::kBrowserIconEmeraldTeal,
    UiText::kBrowserIconRubyRed,      UiText::kBrowserIconSunsetOrange,
    UiText::kBrowserIconRosePink,     UiText::kBrowserIconIcyChrome,
    UiText::kBrowserIconCosmicGalaxy,
};

// A radio choice drawn as a plain card: the frame's accent outline marks the
// selected icon, so the template has no check glyph. It keeps the radio
// group's keyboard and automation behaviour and adds hover and press fills.
controls::ControlTemplate MakeCardTemplate() {
  return xaml::Markup::XamlReader::Load(
             LR"(<ControlTemplate
    xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml" TargetType="RadioButton">
    <Grid x:Name="LayoutRoot" Background="Transparent" CornerRadius="{TemplateBinding CornerRadius}">
      <VisualStateManager.VisualStateGroups>
        <VisualStateGroup x:Name="CommonStates">
          <VisualState x:Name="Normal"/>
          <VisualState x:Name="PointerOver"><VisualState.Setters>
            <Setter Target="LayoutRoot.Background" Value="{ThemeResource SubtleFillColorSecondaryBrush}"/>
          </VisualState.Setters></VisualState>
          <VisualState x:Name="Pressed"><VisualState.Setters>
            <Setter Target="LayoutRoot.Background" Value="{ThemeResource SubtleFillColorTertiaryBrush}"/>
            <Setter Target="Presenter.Opacity" Value="0.86"/>
          </VisualState.Setters></VisualState>
          <VisualState x:Name="Disabled"><VisualState.Setters>
            <Setter Target="Presenter.Opacity" Value="0.4"/>
          </VisualState.Setters></VisualState>
        </VisualStateGroup>
        <VisualStateGroup x:Name="CheckStates">
          <VisualState x:Name="Checked"/>
          <VisualState x:Name="Unchecked"/>
          <VisualState x:Name="Indeterminate"/>
        </VisualStateGroup>
      </VisualStateManager.VisualStateGroups>
      <ContentPresenter x:Name="Presenter" Padding="{TemplateBinding Padding}"
        HorizontalContentAlignment="{TemplateBinding HorizontalContentAlignment}"
        VerticalContentAlignment="{TemplateBinding VerticalContentAlignment}"
        Content="{TemplateBinding Content}"
        ContentTemplate="{TemplateBinding ContentTemplate}"
        ContentTransitions="{TemplateBinding ContentTransitions}"/>
    </Grid>
</ControlTemplate>)")
      .as<controls::ControlTemplate>();
}

media::ImageSource DecodePreview(const wchar_t* name) {
  auto module = reinterpret_cast<HMODULE>(&__ImageBase);
  const auto resource = FindResourceW(module, name, RT_RCDATA);
  if (!resource)
    return nullptr;
  const auto data = LoadResource(module, resource);
  if (!data)
    return nullptr;
  winrt::com_ptr<IStream> memory;
  memory.attach(SHCreateMemStream(static_cast<const BYTE*>(LockResource(data)),
                                  SizeofResource(module, resource)));
  if (!memory)
    return nullptr;
  using winrt::Windows::Storage::Streams::IRandomAccessStream;
  IRandomAccessStream stream{nullptr};
  winrt::check_hresult(CreateRandomAccessStreamOverStream(
      memory.get(), BSOS_DEFAULT, winrt::guid_of<IRandomAccessStream>(),
      winrt::put_abi(stream)));
  xaml::Media::Imaging::BitmapImage bitmap;
  [[maybe_unused]] const auto loading = bitmap.SetSourceAsync(stream);
  return bitmap;
}
}  // namespace

BrowserIconSettings::BrowserIconSettings(ViewContext& context,
                                         const SettingsStyle& style)
    : context_(context), style_(style) {
  const auto& t = kTokens.settings_browser_icon;
  grid_.RowSpacing(t.card_gap);
  grid_.ColumnSpacing(t.card_gap);
  try {
    card_template_ = MakeCardTemplate();
  } catch (const winrt::hresult_error&) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Browser icon cards use the stock radio style");
  }
  for (std::size_t i = 0; i < cards_.size(); ++i) {
    auto& card = cards_[i];
    card.radio = controls::RadioButton();
    card.radio.GroupName(L"BrowserIcon");
    card.radio.MinWidth(0);
    card.radio.MinHeight(t.card_min_height);
    if (card_template_) {
      try {
        card.radio.Template(card_template_);
        // Materialize now so a template failure keeps the stock radio.
        card.radio.ApplyTemplate();
      } catch (const winrt::hresult_error&) {
        card.radio.ClearValue(controls::Control::TemplateProperty());
        card_template_ = nullptr;
        platform::WriteDefaultLog(
            LogLevel::kWarning, "Browser icon cards use the stock radio style");
      }
    }
    card.radio.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    card.radio.VerticalAlignment(xaml::VerticalAlignment::Stretch);
    card.radio.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    card.radio.VerticalContentAlignment(xaml::VerticalAlignment::Center);
    card.radio.Padding(UniformThickness(t.card_padding));
    SetChromeCorners(card.radio, UniformCorners(std::max(
                                     0.0f, kTokens.settings.card_radius -
                                               t.selected_border_width)));
    card.radio.UseSystemFocusVisuals(true);
    // Draw keyboard focus around the card's outline, not inside it.
    card.radio.FocusVisualMargin(UniformThickness(-t.selected_border_width));

    controls::StackPanel content;
    content.Spacing(t.label_gap);
    content.IsHitTestVisible(false);
    xaml::Automation::AutomationProperties::SetAccessibilityView(
        content, xaml::Automation::Peers::AccessibilityView::Raw);
    card.image = controls::Image();
    card.image.Width(t.preview_size);
    card.image.Height(t.preview_size);
    card.image.Stretch(media::Stretch::Uniform);
    card.image.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    card.label = Label(L"", kTokens.settings.body_size);
    card.label.Foreground(style_.text);
    card.label.TextWrapping(xaml::TextWrapping::Wrap);
    card.label.TextAlignment(xaml::TextAlignment::Center);
    content.Children().Append(card.image);
    content.Children().Append(card.label);
    card.radio.Content(content);
    card.frame = style_.Card(card.radio);
    card.frame.VerticalAlignment(xaml::VerticalAlignment::Stretch);
    grid_.Children().Append(card.frame);
    card.checked =
        card.radio.Checked(winrt::auto_revoke, [this, i](auto&&, auto&&) {
          if (!updating_selection_)
            Select(i);
        });
    card.context = card.radio.RightTapped(
        winrt::auto_revoke,
        [](auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
          args.Handled(true);
        });
    card.key = card.radio.PreviewKeyDown(
        winrt::auto_revoke,
        [this, i](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
          using winrt::Windows::System::VirtualKey;
          const bool rtl =
              grid_.FlowDirection() == xaml::FlowDirection::RightToLeft;
          auto next = static_cast<int>(i);
          switch (args.Key()) {
            case VirtualKey::Enter:
              if (!args.KeyStatus().WasKeyDown)
                Select(i);
              args.Handled(true);
              return;
            case VirtualKey::Left:
              next += rtl ? 1 : -1;
              break;
            case VirtualKey::Right:
              next += rtl ? -1 : 1;
              break;
            case VirtualKey::Up:
              next -= static_cast<int>(columns_);
              break;
            case VirtualKey::Down:
              next += static_cast<int>(columns_);
              break;
            default:
              return;
          }
          if (next >= 0 && static_cast<std::size_t>(next) < cards_.size())
            cards_[static_cast<std::size_t>(next)].radio.Focus(
                xaml::FocusState::Keyboard);
          args.Handled(true);
        });
  }
  resized_ =
      grid_.SizeChanged(winrt::auto_revoke,
                        [this](auto&&, const xaml::SizeChangedEventArgs& args) {
                          if (args.NewSize().Width > 0)
                            Reflow(args.NewSize().Width);
                        });
  Reflow(0);
}

void BrowserIconSettings::Reflow(double width) {
  const auto& t = kTokens.settings_browser_icon;
  const auto columns = static_cast<std::size_t>(
      std::clamp((width + t.card_gap) / (t.card_min_width + t.card_gap), 1.0,
                 static_cast<double>(t.max_columns)));
  if (columns_ == columns)
    return;
  columns_ = columns;
  grid_.ColumnDefinitions().Clear();
  grid_.RowDefinitions().Clear();
  for (std::size_t i = 0; i < columns; ++i)
    AddColumn(grid_, 1, xaml::GridUnitType::Star);
  for (std::size_t i = 0; i < cards_.size(); i += columns)
    AddRow(grid_, 1, xaml::GridUnitType::Auto);
  for (std::size_t i = 0; i < cards_.size(); ++i) {
    controls::Grid::SetColumn(cards_[i].frame, static_cast<int>(i % columns));
    controls::Grid::SetRow(cards_[i].frame, static_cast<int>(i / columns));
  }
}

void BrowserIconSettings::Render(BrowserIcon selected,
                                 const UiTextView& text,
                                 bool refresh_text) {
  for (std::size_t i = 0; i < cards_.size(); ++i) {
    auto& card = cards_[i];
    if (refresh_text || !text_ready_) {
      const auto label = NativeText(kLabels[i], text);
      card.label.Text(label);
      Accessible(card.radio, label);
    }
    if (!has_previews_)
      card.image.Source(
          DecodePreview(BrowserIconResource(static_cast<BrowserIcon>(i))));
  }
  has_previews_ = text_ready_ = true;
  if (!selection_ready_ || selected_ != selected) {
    selected_ = selected;
    selection_ready_ = true;
    SyncSelection();
  }
}

void BrowserIconSettings::Select(std::size_t index) {
  // The host owns the applied selection. A refused edit leaves the current card
  // checked.
  SyncSelection();
  if (static_cast<std::size_t>(selected_) != index)
    context_.delegate.OnAppearanceEdited(
        {AppearanceOption::kBrowserIcon, static_cast<std::uint32_t>(index)});
}

void BrowserIconSettings::SyncSelection() {
  updating_selection_ = true;
  struct Reset {
    bool& flag;
    ~Reset() { flag = false; }
  } reset{updating_selection_};
  const auto& t = kTokens.settings_browser_icon;
  for (std::size_t i = 0; i < cards_.size(); ++i) {
    auto& card = cards_[i];
    const bool checked = static_cast<std::size_t>(selected_) == i;
    const auto current = card.radio.IsChecked();
    if (checked != (current && current.Value()))
      card.radio.IsChecked(checked);
    const auto brush = checked ? style_.toggle_fill : style_.border;
    if (card.frame.BorderBrush() != brush)
      card.frame.BorderBrush(brush);
    // The selected outline is thicker. Padding absorbs the difference so the
    // card's content does not move.
    const float outline =
        checked ? t.selected_border_width : kTokens.settings.border_width;
    const auto thickness = UniformThickness(outline);
    if (card.frame.BorderThickness() != thickness)
      card.frame.BorderThickness(thickness);
    const auto inset =
        UniformThickness(std::max(0.0f, t.selected_border_width - outline));
    if (card.frame.Padding() != inset)
      card.frame.Padding(inset);
  }
}

void BrowserIconSettings::ReleasePreviews() {
  if (!has_previews_)
    return;
  for (const auto& card : cards_)
    card.image.Source(nullptr);
  has_previews_ = false;
}
}  // namespace kr::win
