#include "settings_appearance_options.hpp"

#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.System.h>

#include <algorithm>
#include <string>
#include <utility>

#include "icon_view.hpp"
#include "krypton/ui/design/appearance_controls.generated.hpp"
#include "native_appearance.hpp"
#include "settings_style.hpp"
#include "view_context.hpp"

namespace kr::win {
namespace {
constexpr auto& kAppearance =
    design::kAppearanceControlsTokens.appearance_controls;
namespace keys = winrt::Windows::System;

bool Checked(const controls::RadioButton& button) {
  const auto value = button.IsChecked();
  return value && value.Value();
}

void SetEnabled(const controls::Control& control, bool enabled) {
  if (control.IsEnabled() != enabled)
    control.IsEnabled(enabled);
}

void SetText(const controls::TextBlock& label, const winrt::hstring& value) {
  if (label.Text() != value)
    label.Text(value);
}
}  // namespace

AppearanceOptions::AppearanceOptions(ViewContext& context,
                                     const SettingsStyle& style)
    : context_(context), style_(style) {
  radio_template_ =
      xaml::Markup::XamlReader::Load(
          LR"(<ControlTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" TargetType="RadioButton"><ContentPresenter HorizontalAlignment="Stretch" VerticalAlignment="Stretch" Content="{TemplateBinding Content}"/></ControlTemplate>)")
          .as<controls::ControlTemplate>();
  for (const auto& panel : {packs, corners})
    panel.Margin(UniformThickness(kAppearance.card_gap));
  // Common shapes such as back, search and add are drawn almost alike by
  // every pack. These three differ the most between packs, so each card shows
  // its pack's own character.
  constexpr std::array roles{IconRole::kShare, IconRole::kChat,
                             IconRole::kSparkles};
  for (std::uint32_t i = 0; i < kIconPackCount; ++i) {
    controls::StackPanel icons;
    icons.Orientation(controls::Orientation::Horizontal);
    icons.Spacing(kAppearance.card_gap);
    for (const auto role : roles)
      icons.Children().Append(context_.icons.PreviewPath(
          static_cast<IconPack>(i), role, kAppearance.preview_icon_size));
    // A narrow card shrinks the row instead of clipping its outer icons.
    controls::Viewbox fit;
    fit.Stretch(media::Stretch::Uniform);
    fit.StretchDirection(controls::StretchDirection::DownOnly);
    fit.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    fit.Margin({kAppearance.card_gap, 0, kAppearance.card_gap, 0});
    fit.Child(icons);
    AddChoice(pack_group_, packs, AppearanceOption::kIconPack, i,
              UiText::kCount, fit);
    const auto name = winrt::to_hstring(design::icon_packs::kPackNames[i]);
    pack_group_.choices.back().title.Text(name);
    Accessible(pack_group_.choices.back().button, name);
  }
  constexpr std::array styles{CornerStyle::kSquare, CornerStyle::kSubtle,
                              CornerStyle::kRounded, CornerStyle::kRound};
  constexpr std::array labels{
      UiText::kAppearanceCornerSquare, UiText::kAppearanceCornerSubtle,
      UiText::kAppearanceCornerRounded, UiText::kAppearanceCornerRound};
  for (std::size_t i = 0; i < styles.size(); ++i) {
    xaml::Shapes::Path sample;
    sample.Width(kAppearance.preview_corner_size);
    sample.Height(kAppearance.preview_corner_size);
    sample.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    sample.Stroke(style_.text);
    sample.StrokeThickness(kAppearance.card_outline);
    const auto edge = kAppearance.preview_corner_size;
    const auto radius = ResolveRadius(kAppearance.card_radius, styles[i]);
    const xaml::Media::PathFigure figure;
    figure.StartPoint({0, edge});
    const xaml::Media::LineSegment left, top;
    left.Point({0, radius});
    top.Point({edge, 0});
    figure.Segments().Append(left);
    if (radius > 0) {
      const xaml::Media::ArcSegment arc;
      arc.Point({radius, 0});
      arc.Size({radius, radius});
      arc.SweepDirection(xaml::Media::SweepDirection::Clockwise);
      figure.Segments().Append(arc);
    }
    figure.Segments().Append(top);
    const xaml::Media::PathGeometry drawing;
    drawing.Figures().Append(figure);
    sample.Data(drawing);
    AddChoice(corner_group_, corners, AppearanceOption::kCornerStyle,
              static_cast<std::uint32_t>(styles[i]), labels[i], sample);
  }
  const auto segments = [&](Group& group, const controls::Border& frame,
                            AppearanceOption option,
                            std::array<UiText, 3> names) {
    controls::StackPanel panel;
    panel.Orientation(controls::Orientation::Horizontal);
    SetChromeCorners(frame, UniformCorners(kAppearance.segmented_radius));
    frame.BorderThickness(UniformThickness(kTokens.settings.border_width));
    frame.BorderBrush(style_.border);
    frame.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    frame.Child(panel);
    for (std::uint32_t i = 0; i < names.size(); ++i)
      AddChoice(group, panel, option, i, names[i]);
  };
  segments(row_group_, rows, AppearanceOption::kRowHeight,
           {UiText::kAppearanceRegular, UiText::kAppearanceCompact,
            UiText::kAppearanceSpacious});
  // Keep Compact, Regular, Spacious in visual order; their ABI values differ.
  const auto row_panel = rows.Child().as<controls::Panel>();
  row_panel.Children().RemoveAt(0);
  row_panel.Children().InsertAt(1, row_group_.choices.front().button);
  std::swap(row_group_.choices[0], row_group_.choices[1]);
  segments(motion_group_, motion, AppearanceOption::kReduceMotion,
           {UiText::kAppearanceSystem, UiText::kAppearanceAlways,
            UiText::kAppearanceNever});
  segments(speed_group_, speed, AppearanceOption::kAnimationSpeed,
           {UiText::kAppearanceStandard, UiText::kAppearanceSlow,
            UiText::kAppearanceQuick});
  const auto speed_panel = speed.Child().as<controls::Panel>();
  speed_panel.Children().RemoveAt(0);
  speed_panel.Children().InsertAt(1, speed_group_.choices.front().button);
  std::swap(speed_group_.choices[0], speed_group_.choices[1]);

  font.Orientation(controls::Orientation::Horizontal);
  font.HorizontalAlignment(xaml::HorizontalAlignment::Right);
  font.Spacing(kAppearance.card_gap);
  font_size_ = Label(L"", kTokens.settings.body_size);
  font_size_.VerticalAlignment(xaml::VerticalAlignment::Center);
  font_size_.Foreground(style_.text);
  for (const auto& button : {font_down_, font_up_}) {
    SettingsStyle::Button(button);
    button.Padding({});
    button.Width(kAppearance.step_button_size);
    button.Height(kAppearance.step_button_size);
    SetChromeCorners(button, UniformCorners(kAppearance.step_button_size / 2));
    button.AllowFocusOnInteraction(false);
  }
  font_down_.Content(winrt::box_value(L"\u2212"));
  font_up_.Content(winrt::box_value(L"+"));
  font.Children().Append(font_down_);
  font.Children().Append(font_size_);
  font.Children().Append(font_up_);
  controls::Border divider;
  divider.Width(kTokens.settings.border_width);
  divider.Background(style_.border);
  font.Children().Append(divider);
  down_ = font_down_.Click(winrt::auto_revoke,
                           [this](auto&&, auto&&) { StepFont(-1); });
  up_ = font_up_.Click(winrt::auto_revoke,
                       [this](auto&&, auto&&) { StepFont(1); });

  opacity.Orientation(controls::Orientation::Horizontal);
  opacity.HorizontalAlignment(xaml::HorizontalAlignment::Right);
  opacity.Spacing(kAppearance.card_gap);
  opacity_slider_.Minimum(kMinimumChromeOpacity);
  opacity_slider_.Maximum(kMaximumChromeOpacity);
  opacity_slider_.StepFrequency(1);
  opacity_slider_.Width(kAppearance.slider_width);
  for (const auto* key :
       {L"SliderTrackValueFill", L"SliderThumbBackground",
        L"SliderThumbBackgroundPointerOver", L"SliderThumbBackgroundPressed"})
    opacity_slider_.Resources().Insert(winrt::box_value(key), style_.text);
  percent_ = Label(L"", kTokens.settings.body_size);
  percent_.Foreground(style_.text);
  percent_.VerticalAlignment(xaml::VerticalAlignment::Center);
  opacity.Children().Append(opacity_slider_);
  opacity.Children().Append(percent_);
  opacity_changed_ = opacity_slider_.ValueChanged(
      winrt::auto_revoke, [this](auto&&, const auto& args) {
        if (!updating_)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kChromeOpacity,
               static_cast<std::uint32_t>(args.NewValue())});
      });
}

void AppearanceOptions::AddChoice(Group& group,
                                  const controls::Panel& parent,
                                  AppearanceOption option,
                                  std::uint32_t value,
                                  UiText key,
                                  const xaml::UIElement& preview) {
  auto& choice = group.choices.emplace_back();
  choice.label = key;
  choice.value = value;
  auto& button = choice.button;
  button.Template(radio_template_);
  button.GroupName(winrt::to_hstring(static_cast<std::uint32_t>(option)));
  button.AllowFocusOnInteraction(false);
  button.Padding({});
  button.MinWidth(0);
  button.MinHeight(0);
  auto& frame = choice.frame;
  SetChromeCorners(frame,
                   UniformCorners(preview ? kAppearance.card_radius
                                          : kAppearance.segmented_radius));
  frame.BorderThickness(
      UniformThickness(preview ? kAppearance.card_outline : 0));
  controls::StackPanel content;
  content.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  content.VerticalAlignment(xaml::VerticalAlignment::Center);
  content.Spacing(kAppearance.card_gap);
  if (preview) {
    frame.Height(kAppearance.card_height);
    button.Margin(UniformThickness(kAppearance.card_gap / 2));
    button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    content.Children().Append(preview);
  } else {
    frame.Padding(UniformThickness(kAppearance.segment_padding));
  }
  choice.title = Label(L"", kTokens.settings.body_size);
  BindInterfaceFont(choice.title, InterfaceFontDefault::kSettings);
  choice.title.TextAlignment(xaml::TextAlignment::Center);
  if (preview) {
    // Narrow windows wrap a long pack name instead of widening the row.
    choice.title.TextWrapping(xaml::TextWrapping::WrapWholeWords);
    choice.title.MaxLines(2);
    choice.title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  }
  content.Children().Append(choice.title);
  frame.Child(content);
  button.Content(frame);
  if (const auto grid = parent.try_as<controls::Grid>()) {
    const controls::ColumnDefinition column;
    column.Width({1, xaml::GridUnitType::Star});
    grid.ColumnDefinitions().Append(column);
    controls::Grid::SetColumn(
        button, static_cast<std::int32_t>(grid.ColumnDefinitions().Size() - 1));
  }
  parent.Children().Append(button);
  choice.checked =
      button.Checked(winrt::auto_revoke, [this, option, value](auto&&, auto&&) {
        if (!updating_)
          context_.delegate.OnAppearanceEdited({option, value});
      });
  choice.key = button.KeyDown(
      winrt::auto_revoke,
      [&group, value](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
        const bool prev = args.Key() == keys::VirtualKey::Left ||
                          args.Key() == keys::VirtualKey::Up;
        if (!prev && args.Key() != keys::VirtualKey::Right &&
            args.Key() != keys::VirtualKey::Down)
          return;
        const auto current =
            std::ranges::find(group.choices, value, &Choice::value);
        const auto count = group.choices.size();
        const auto index =
            static_cast<std::size_t>(current - group.choices.begin());
        const auto& next =
            group.choices[(index + (prev ? count - 1 : 1)) % count];
        args.Handled(true);
        if (next.button.Focus(xaml::FocusState::Keyboard))
          next.button.IsChecked(true);
      });
}

void AppearanceOptions::Update(Group& group,
                               std::uint32_t selected,
                               bool enabled,
                               UiTextView text,
                               bool text_changed) {
  for (auto& choice : group.choices) {
    if (text_changed && choice.label != UiText::kCount) {
      const auto title = NativeText(choice.label, text);
      choice.title.Text(title);
      Accessible(choice.button, title);
    }
    const bool active = choice.value == selected;
    const bool card = choice.frame.BorderThickness().Left != 0;
    SetEnabled(choice.button, enabled);
    if (Checked(choice.button) != active)
      choice.button.IsChecked(active);
    if (choice.button.IsTabStop() != active)
      choice.button.IsTabStop(active);
    const auto& ink = active ? style_.text : style_.secondary;
    if (choice.title.Foreground() != ink)
      choice.title.Foreground(ink);
    const auto weight =
        active ? kSemiBold : winrt::Windows::UI::Text::FontWeight{400};
    if (choice.title.FontWeight().Weight != weight.Weight)
      choice.title.FontWeight(weight);
    const auto& fill = active && !card ? style_.border : style_.surface;
    if (choice.frame.Background() != fill)
      choice.frame.Background(fill);
    const auto& outline = active && card ? style_.text : style_.border;
    if (choice.frame.BorderBrush() != outline)
      choice.frame.BorderBrush(outline);
  }
}

void AppearanceOptions::StepFont(int step) {
  const auto size = std::clamp(static_cast<int>(size_value_) + step,
                               static_cast<int>(kMinimumInterfaceFont),
                               static_cast<int>(kMaximumInterfaceFont));
  if (size == static_cast<int>(size_value_))
    return;
  context_.delegate.OnAppearanceEdited(
      {AppearanceOption::kInterfaceFontSize, static_cast<std::uint32_t>(size)});
}

void AppearanceOptions::Render(const AppearancePrefs& prefs,
                               UiTextView text,
                               bool text_changed,
                               bool packs_enabled) {
  updating_ = true;
  const auto options = prefs.customization;
  const auto enum_value = []<typename T>(T value) {
    return static_cast<std::uint32_t>(value);
  };
  Update(pack_group_, enum_value(prefs.icon_pack), packs_enabled, text,
         text_changed);
  Update(corner_group_, enum_value(options.corners), options.available, text,
         text_changed);
  Update(row_group_, enum_value(options.rows), options.available, text,
         text_changed);
  Update(motion_group_, enum_value(options.reduce_motion), options.available,
         text, text_changed);
  Update(speed_group_, enum_value(options.animation_speed),
         options.available &&
             context_.motion.Enabled(context_.brushes.high_contrast()),
         text, text_changed);
  const auto next_size =
      options.font_size
          ? options.font_size
          : static_cast<std::uint32_t>(kTokens.settings.body_size);
  const bool size_changed = std::exchange(size_value_, next_size) != next_size;
  SetEnabled(font_down_,
             options.available && size_value_ > kMinimumInterfaceFont);
  SetEnabled(font_up_,
             options.available && size_value_ < kMaximumInterfaceFont);
  const auto opacity_value =
      options.opacity ? options.opacity : DefaultChromeOpacity();
  if (opacity_slider_.Value() != opacity_value)
    opacity_slider_.Value(opacity_value);
  if (size_changed || text_changed)
    SetText(font_size_, winrt::hstring(std::to_wstring(size_value_) +
                                       std::wstring(NativeText(
                                           UiText::kAppearancePixels, text))));
  if (std::exchange(opacity_value_, options.opacity) != options.opacity ||
      text_changed)
    SetText(percent_,
            options.opacity
                ? winrt::hstring(std::to_wstring(opacity_value) + L"%")
                : NativeText(UiText::kMaterialDefault, text));
  if (text_changed) {
    Accessible(font_down_, NativeText(UiText::kAppearanceSmallerFont, text));
    Accessible(font_up_, NativeText(UiText::kAppearanceLargerFont, text));
    Accessible(opacity_slider_, NativeText(UiText::kAppearanceOpacity, text));
  }
  updating_ = false;
}

bool AppearanceOptions::Focus(UiText key) {
  const Group* group = nullptr;
  switch (key) {
    case UiText::kSettingsIcons:
      group = &pack_group_;
      break;
    case UiText::kAppearanceCorners:
      group = &corner_group_;
      break;
    case UiText::kAppearanceRowHeight:
      group = &row_group_;
      break;
    case UiText::kAppearanceReduceMotion:
      group = &motion_group_;
      break;
    case UiText::kAppearanceAnimationSpeed:
      group = &speed_group_;
      break;
    case UiText::kAppearanceOpacity:
      return opacity_slider_.Focus(xaml::FocusState::Programmatic);
    case UiText::kAppearanceFont:
      return font_up_.Focus(xaml::FocusState::Programmatic);
    default:
      return false;
  }
  for (const auto& choice : group->choices)
    if (Checked(choice.button))
      return choice.button.Focus(xaml::FocusState::Programmatic);
  return false;
}

}  // namespace kr::win
