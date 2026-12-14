#include "settings_shortcuts.hpp"

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>

#include <utility>

#include "krypton/ui/presentation/menu_shortcut.hpp"
#include "krypton/ui/presentation/settings.hpp"
#include "native_appearance.hpp"

namespace kr::win {
namespace {
using winrt::Windows::System::VirtualKey;

void Show(const xaml::UIElement& element, bool visible) {
  const auto target =
      visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
  if (element.Visibility() != target)
    element.Visibility(target);
}

bool Modifier(VirtualKey key) {
  switch (key) {
    case VirtualKey::Control:
    case VirtualKey::LeftControl:
    case VirtualKey::RightControl:
    case VirtualKey::Menu:
    case VirtualKey::LeftMenu:
    case VirtualKey::RightMenu:
    case VirtualKey::Shift:
    case VirtualKey::LeftShift:
    case VirtualKey::RightShift:
    case VirtualKey::LeftWindows:
    case VirtualKey::RightWindows:
      return true;
    default:
      return false;
  }
}

std::uint32_t Modifiers() {
  using winrt::Microsoft::UI::Input::InputKeyboardSource;
  using winrt::Windows::UI::Core::CoreVirtualKeyStates;
  const auto down = [](VirtualKey key) {
    return (InputKeyboardSource::GetKeyStateForCurrentThread(key) &
            CoreVirtualKeyStates::Down) != CoreVirtualKeyStates::None;
  };
  return (down(VirtualKey::Control) ? 1u : 0u) |
         (down(VirtualKey::Menu) ? 2u : 0u) |
         (down(VirtualKey::Shift) ? 4u : 0u) |
         (down(VirtualKey::LeftWindows) || down(VirtualKey::RightWindows) ? 8u
                                                                          : 0u);
}
}  // namespace

ShortcutSettings::ShortcutSettings(ViewContext& context,
                                   const SettingsStyle& style)
    : context_(context), style_(style) {
  const auto& tokens = kTokens.settings;
  root_.Spacing(tokens.heading_gap);
  groups_panel_.Spacing(tokens.heading_gap);
  reset_all_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  SettingsStyle::Button(reset_all_);
  empty_.Foreground(style_.secondary);
  status_.Foreground(style_.text);
  status_.TextWrapping(xaml::TextWrapping::Wrap);
  xaml::Automation::AutomationProperties::SetLiveSetting(
      status_, xaml::Automation::Peers::AutomationLiveSetting::Polite);
  controls::Grid display;
  display.Padding(UniformThickness(tokens.row_inset));
  display.ColumnSpacing(tokens.control_gap);
  AddColumn(display, 1, xaml::GridUnitType::Star);
  AddColumn(display, 0, xaml::GridUnitType::Auto);
  controls::StackPanel labels;
  labels.Spacing(tokens.label_gap);
  SetChromeFontSize(symbols_title_, tokens.body_size);
  symbols_title_.Foreground(style_.text);
  symbols_title_.TextWrapping(xaml::TextWrapping::Wrap);
  SetChromeFontSize(symbols_help_, tokens.description_size);
  symbols_help_.Foreground(style_.secondary);
  symbols_help_.TextWrapping(xaml::TextWrapping::Wrap);
  labels.Children().Append(symbols_title_);
  labels.Children().Append(symbols_help_);
  style_.Toggle(symbols_toggle_);
  xaml::Automation::AutomationProperties::SetLabeledBy(symbols_toggle_,
                                                       symbols_title_);
  controls::Grid::SetColumn(symbols_toggle_, 1);
  display.Children().Append(labels);
  display.Children().Append(symbols_toggle_);
  root_.Children().Append(style_.Card(display));
  symbols_toggled_ =
      symbols_toggle_.Toggled(winrt::auto_revoke, [this](auto&&, auto&&) {
        const bool enabled = symbols_toggle_.IsOn();
        if (enabled != symbols_)
          context_.delegate.OnAppearanceEdited(
              {AppearanceOption::kShortcutSymbols, enabled ? 1u : 0u});
      });
  root_.Children().Append(search_);
  root_.Children().Append(reset_all_);
  root_.Children().Append(status_);
  root_.Children().Append(empty_);
  root_.Children().Append(groups_panel_);
  Show(status_, false);
  search_changed_ = search_.TextChanged(winrt::auto_revoke,
                                        [this](auto&&, auto&&) { Filter(); });
  reset_all_click_ =
      reset_all_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
        Cancel();
        const auto result = context_.delegate.ResetShortcut(0);
        status_.Text(result.status == ShortcutStatus::kOk ? winrt::hstring{}
                                                          : rejected_text_);
        Show(status_, !status_.Text().empty());
      });
}

void ShortcutSettings::Render(const BrowserSettingsState& settings,
                              bool symbols,
                              bool editable,
                              UiTextView text,
                              bool refresh_text) {
  const bool changed = std::exchange(symbols_, symbols) != symbols;
  if (symbols_toggle_.IsOn() != symbols_)
    symbols_toggle_.IsOn(symbols_);
  if (symbols_toggle_.IsEnabled() != editable)
    symbols_toggle_.IsEnabled(editable);
  if (refresh_text || !revision_) {
    symbols_title_.Text(NativeText(UiText::kShortcutSymbols, text));
    symbols_help_.Text(NativeText(UiText::kShortcutSymbolsHelp, text));
    xaml::Automation::AutomationProperties::SetHelpText(symbols_toggle_,
                                                        symbols_help_.Text());
    const auto search = NativeText(UiText::kShortcutSearch, text);
    search_.PlaceholderText(search);
    Accessible(search_, search);
    reset_all_.Content(
        winrt::box_value(NativeText(UiText::kShortcutResetAll, text)));
    empty_.Text(NativeText(UiText::kShortcutNoResults, text));
    record_text_ = NativeText(UiText::kShortcutRecord, text);
    unassigned_text_ = NativeText(UiText::kShortcutUnassigned, text);
    reset_text_ = NativeText(UiText::kShortcutReset, text);
    unassign_text_ = NativeText(UiText::kShortcutUnassign, text);
    replace_text_ = NativeText(UiText::kShortcutReplace, text);
    conflict_text_ = NativeText(UiText::kShortcutConflict, text);
    rejected_text_ = NativeText(UiText::kShortcutRejected, text);
    defaults_text_ = NativeText(UiText::kShortcutDefaults, text);
  }
  if (revision_ == settings.shortcuts_revision && !refresh_text && !changed)
    return;
  std::size_t index = 0;
  bool compatible = true;
  for (const auto& group : groups_) {
    for (const auto& row : group.rows) {
      if (index >= settings.shortcuts.size() ||
          settings.shortcuts[index].id != row->command.id ||
          settings.shortcuts[index].group != group.name) {
        compatible = false;
        break;
      }
      ++index;
    }
    if (!compatible)
      break;
  }
  if (!compatible || index != settings.shortcuts.size())
    BuildRows(settings.shortcuts);
  index = 0;
  for (auto& group : groups_) {
    for (auto& row : group.rows) {
      row->command = settings.shortcuts[index++];
      RefreshRow(*row);
    }
  }
  revision_ = settings.shortcuts_revision;
  reset_all_.IsEnabled(!settings.shortcuts.empty());
  Filter();
}

void ShortcutSettings::BuildRows(std::span<const ShortcutCommand> commands) {
  Cancel();
  groups_panel_.Children().Clear();
  groups_.clear();
  const auto& tokens = kTokens.settings;
  for (const auto& command : commands) {
    if (groups_.empty() || groups_.back().name != command.group) {
      auto& group = groups_.emplace_back();
      group.name = command.group;
      group.heading.Text(winrt::to_hstring(group.name));
      group.heading.Foreground(style_.text);
      group.heading.FontWeight(kSemiBold);
      group.heading.TextWrapping(xaml::TextWrapping::Wrap);
      group.root.Spacing(tokens.heading_gap);
      group.root.Children().Append(group.heading);
      groups_panel_.Children().Append(group.root);
    }
    auto& group = groups_.back();
    auto row = std::make_unique<Row>();
    auto* value = row.get();
    row->root.Padding(UniformThickness(tokens.row_inset));
    row->root.Spacing(tokens.heading_gap);
    controls::Grid face;
    AddColumn(face, 1, xaml::GridUnitType::Star);
    AddColumn(face, 0, xaml::GridUnitType::Auto);
    face.ColumnSpacing(tokens.heading_gap);
    row->label.Foreground(style_.text);
    row->label.TextWrapping(xaml::TextWrapping::Wrap);
    row->keys.Foreground(style_.secondary);
    face.Children().Append(row->label);
    controls::Grid::SetColumn(row->keys, 1);
    face.Children().Append(row->keys);
    row->binding.Content(face);
    row->binding.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    row->binding.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    SettingsStyle::Button(row->binding);
    row->root.Children().Append(row->binding);
    row->defaults.Foreground(style_.secondary);
    row->defaults.TextWrapping(xaml::TextWrapping::Wrap);
    row->root.Children().Append(row->defaults);
    row->problem.Foreground(style_.text);
    row->problem.TextWrapping(xaml::TextWrapping::Wrap);
    xaml::Automation::AutomationProperties::SetLiveSetting(
        row->problem, xaml::Automation::Peers::AutomationLiveSetting::Polite);
    Show(row->problem, false);
    row->root.Children().Append(row->problem);
    controls::StackPanel actions;
    actions.Orientation(controls::Orientation::Horizontal);
    actions.Spacing(tokens.heading_gap);
    for (const auto& control : {row->unassign, row->reset, row->replace}) {
      SettingsStyle::Button(control);
      actions.Children().Append(control);
    }
    Show(row->replace, false);
    row->root.Children().Append(actions);
    row->binding_click = row->binding.Click(
        winrt::auto_revoke, [this, value](auto&&, auto&&) { Record(*value); });
    row->lost_focus = row->binding.LostFocus(winrt::auto_revoke,
                                             [this, value](auto&&, auto&&) {
                                               if (recording_ == value)
                                                 Cancel();
                                             });
    row->unassign_click =
        row->unassign.Click(winrt::auto_revoke, [this, value](auto&&, auto&&) {
          Result(*value, context_.delegate.UnassignShortcut(value->command.id),
                 false);
        });
    row->reset_click =
        row->reset.Click(winrt::auto_revoke, [this, value](auto&&, auto&&) {
          Result(*value, context_.delegate.ResetShortcut(value->command.id),
                 false);
        });
    row->replace_click =
        row->replace.Click(winrt::auto_revoke, [this, value](auto&&, auto&&) {
          if (!value->conflict)
            return;
          const auto result = context_.delegate.SetShortcut(
              value->command.id, value->proposed, value->conflict);
          value->binding.Focus(xaml::FocusState::Programmatic);
          Result(*value, result, true);
        });
    row->card = style_.Card(row->root);
    group.root.Children().Append(row->card);
    group.rows.push_back(std::move(row));
  }
}

void ShortcutSettings::RefreshRow(Row& row) {
  const auto& cmd = row.command;
  row.label.Text(winrt::to_hstring(cmd.label));
  row.keys.Text(recording_ == &row    ? record_text_
                : cmd.binding.empty() ? unassigned_text_
                                      : winrt::to_hstring(MenuShortcutLabel(
                                            cmd.binding, symbols_)));
  const auto spoken =
      cmd.binding.empty() ? unassigned_text_ : winrt::to_hstring(cmd.binding);
  Accessible(row.binding, row.label.Text() + L", " +
                              (recording_ == &row ? record_text_ : spoken));
  std::string defaults;
  for (const auto& binding : cmd.defaults) {
    if (!defaults.empty())
      defaults += ", ";
    defaults += MenuShortcutLabel(binding, symbols_);
  }
  row.defaults.Text(defaults_text_ + L": " + winrt::to_hstring(defaults));
  Show(row.defaults, !defaults.empty());
  row.reset.Content(winrt::box_value(reset_text_));
  row.unassign.Content(winrt::box_value(unassign_text_));
  row.replace.Content(winrt::box_value(replace_text_));
  Accessible(row.reset, reset_text_ + L": " + row.label.Text());
  Accessible(row.unassign, unassign_text_ + L": " + row.label.Text());
  Accessible(row.replace, replace_text_ + L": " + row.label.Text());
  row.unassign.IsEnabled(!cmd.binding.empty());
}

void ShortcutSettings::Filter() {
  const auto query = winrt::to_string(search_.Text());
  bool matched = false;
  for (auto& group : groups_) {
    bool group_matches = false;
    const bool name_matches = SettingsTextMatches(group.name, query);
    for (auto& row : group.rows) {
      const auto& cmd = row->command;
      const bool show = name_matches || SettingsTextMatches(cmd.label, query) ||
                        SettingsTextMatches(cmd.binding, query);
      if (!show && recording_ == row.get())
        Cancel();
      Show(row->card, show);
      group_matches |= show;
    }
    Show(group.root, group_matches);
    matched |= group_matches;
  }
  Show(empty_, !matched);
}

void ShortcutSettings::Record(Row& row) {
  Cancel();
  if (!row.binding.Focus(xaml::FocusState::Programmatic) ||
      !context_.delegate.RecordShortcut(true))
    return;
  recording_ = &row;
  chord_ = {};
  Result(row, {ShortcutStatus::kOk, 0}, false);
  RefreshRow(row);
}

void ShortcutSettings::Cancel() {
  if (auto* row = std::exchange(recording_, nullptr)) {
    chord_ = {};
    context_.delegate.RecordShortcut(false);
    RefreshRow(*row);
  }
}

void ShortcutSettings::KeyDown(const xaml::Input::KeyRoutedEventArgs& args) {
  if (!recording_)
    return;
  args.Handled(true);
  if (args.Key() == VirtualKey::Escape)
    chord_ = {static_cast<std::uint32_t>(VirtualKey::Escape), 0};
  else if (!chord_.key && !args.KeyStatus().WasKeyDown && !Modifier(args.Key()))
    chord_ = {static_cast<std::uint32_t>(args.Key()), Modifiers()};
}

void ShortcutSettings::KeyUp(const xaml::Input::KeyRoutedEventArgs& args) {
  if (!recording_)
    return;
  args.Handled(true);
  if (static_cast<std::uint32_t>(args.Key()) != chord_.key)
    return;
  auto& row = *recording_;
  const auto chord = chord_;
  if (args.Key() == VirtualKey::Escape) {
    Cancel();
    return;
  }
  row.proposed = chord;
  const auto result = context_.delegate.SetShortcut(row.command.id, chord, 0);
  Cancel();
  Result(row, result, true);
}

void ShortcutSettings::Result(Row& row,
                              ShortcutResult result,
                              bool replaceable) {
  row.conflict = 0;
  winrt::hstring detail;
  if (result.status == ShortcutStatus::kRejected) {
    detail = rejected_text_;
  } else if (result.status == ShortcutStatus::kConflict) {
    detail = conflict_text_;
    for (const auto& group : groups_) {
      for (const auto& other : group.rows) {
        if (other->command.id == result.conflict) {
          detail = conflict_text_ + L" " + other->label.Text();
          break;
        }
      }
    }
    if (replaceable)
      row.conflict = result.conflict;
  }
  row.problem.Text(detail);
  Show(row.problem, !detail.empty());
  Show(row.replace, row.conflict != 0);
}

}  // namespace kr::win
