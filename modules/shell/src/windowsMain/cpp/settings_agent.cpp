#include "settings_agent.hpp"

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.System.h>

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <utility>

#include "krypton/ui/platform/platform.hpp"

namespace kr::win {
namespace {
using controls::ContentDialogResult;
using controls::Grid;
using controls::StackPanel;
using controls::TextBlock;

constexpr std::array kNavigationPermissions{AgentNavigationPermission::kAsk,
                                            AgentNavigationPermission::kAllow,
                                            AgentNavigationPermission::kBlock};

void Show(const xaml::UIElement& element, bool visible) {
  const auto value =
      visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
  if (element.Visibility() != value)
    element.Visibility(value);
}

void SetText(const TextBlock& block, const winrt::hstring& text) {
  if (block.Text() != text)
    block.Text(text);
}

UiText DaysText(std::uint32_t days) noexcept {
  switch (days) {
    case 0:
      return UiText::kAgentNever;
    case 1:
      return UiText::kAgentOneDay;
    case 7:
      return UiText::kAgentSevenDays;
    case 30:
      return UiText::kAgentThirtyDays;
    case 90:
      return UiText::kAgentNinetyDays;
    default:
      return UiText::kAgentOneYear;
  }
}

// The coroutine owns the dialog. Its callback runs only while the settings
// page that opened it is alive.
winrt::fire_and_forget Run(
    controls::ContentDialog dialog,
    std::weak_ptr<int> lifetime,
    std::move_only_function<void(ContentDialogResult)> done) {
  auto result = ContentDialogResult::None;
  try {
    result = co_await dialog.ShowAsync();
  } catch (const winrt::hresult_error&) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Agent settings dialog could not open");
  }
  if (!lifetime.expired())
    done(result);
}
}  // namespace

AgentSettings::AgentSettings(ViewContext& context, const SettingsStyle& style)
    : context_(context), style_(style) {
  root_.Spacing(kTokens.settings.section_gap);
  heading_ = Wrapped(kTokens.settings.heading_size);
  heading_.FontWeight(kSemiBold);
  root_.Children().Append(heading_);

  // The AI component.
  auto component = StackPanel();
  component.Spacing(kTokens.settings.label_gap);
  component_title_ = Wrapped(kTokens.settings.body_size);
  component_status_ = Wrapped(kTokens.settings.description_size, true);
  component.Children().Append(component_title_);
  component.Children().Append(component_status_);
  SettingsStyle::Button(update_);
  auto component_card = style_.Card(Row(component, update_));
  component_card.Padding(UniformThickness(kTokens.settings.row_inset));
  root_.Children().Append(component_card);
  updated_ = update_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
    Act(AgentActionKind::kUpdateComponent);
  });

  // Saved sessions and their retention.
  history_.Spacing(kTokens.settings.heading_gap);
  history_.Padding(UniformThickness(kTokens.settings.row_inset));
  auto save = StackPanel();
  save.Spacing(kTokens.settings.label_gap);
  save_title_ = Wrapped(kTokens.settings.body_size);
  save_detail_ = Wrapped(kTokens.settings.description_size, true);
  save.Children().Append(save_title_);
  save.Children().Append(save_detail_);
  style_.Toggle(save_);
  xaml::Automation::AutomationProperties::SetLabeledBy(save_, save_title_);
  history_.Children().Append(Row(save, save_));
  archive_title_ = Wrapped(kTokens.settings.body_size);
  delete_title_ = Wrapped(kTokens.settings.body_size);
  style_.Dropdown(archive_);
  style_.Dropdown(delete_after_);
  xaml::Automation::AutomationProperties::SetLabeledBy(archive_,
                                                       archive_title_);
  xaml::Automation::AutomationProperties::SetLabeledBy(delete_after_,
                                                       delete_title_);
  history_.Children().Append(Row(archive_title_, archive_));
  history_.Children().Append(Row(delete_title_, delete_after_));
  SettingsStyle::Button(delete_all_);
  delete_all_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  history_.Children().Append(delete_all_);
  root_.Children().Append(style_.Card(history_));
  saved_ = save_.Toggled(winrt::auto_revoke, [this](auto&&, auto&&) {
    if (reconciling_)
      return;
    if (save_.IsOn())
      Act(AgentActionKind::kSetHistory, 0, 1);
    else
      ConfirmHistoryOff();
  });
  const auto retention = [this](const controls::ComboBox& picker,
                                std::span<const std::uint32_t> days,
                                AgentActionKind kind) {
    return picker.SelectionChanged(
        winrt::auto_revoke, [this, picker, days, kind](auto&&, auto&&) {
          const auto index = picker.SelectedIndex();
          if (!reconciling_ && index >= 0 &&
              static_cast<std::size_t>(index) < days.size())
            Act(kind, 0, days[static_cast<std::size_t>(index)]);
        });
  };
  archived_ =
      retention(archive_, kAgentArchiveDays, AgentActionKind::kSetArchiveAfter);
  deleted_after_ = retention(delete_after_, kAgentDeleteDays,
                             AgentActionKind::kSetDeleteAfter);
  deleted_all_ = delete_all_.Click(
      winrt::auto_revoke, [this](auto&&, auto&&) { ConfirmDeleteAll(); });

  // Skills.
  skills_.Spacing(kTokens.settings.heading_gap);
  skills_title_ = Wrapped(kTokens.settings.body_size);
  skills_title_.FontWeight(kSemiBold);
  skills_detail_ = Wrapped(kTokens.settings.description_size, true);
  auto skill_buttons = StackPanel();
  skill_buttons.Orientation(controls::Orientation::Horizontal);
  skill_buttons.Spacing(kTokens.settings.row_gap);
  for (const auto& button : {new_skill_, import_folder_, import_zip_}) {
    SettingsStyle::Button(button);
    skill_buttons.Children().Append(button);
  }
  skill_list_.Spacing(kTokens.settings.row_gap);
  skills_.Children().Append(skills_title_);
  skills_.Children().Append(skills_detail_);
  skills_.Children().Append(skill_buttons);
  skills_.Children().Append(skill_list_);
  root_.Children().Append(skills_);
  created_ = new_skill_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
    OpenEditor(nullptr, false);
  });
  imported_folder_ = import_folder_.Click(
      winrt::auto_revoke,
      [this](auto&&, auto&&) { Act(AgentActionKind::kImportSkill, 0, 0); });
  imported_zip_ = import_zip_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
    Act(AgentActionKind::kImportSkill, 0, 1);
  });

  navigation_title_ = Wrapped(kTokens.settings.body_size);
  style_.Dropdown(navigation_);
  xaml::Automation::AutomationProperties::SetLabeledBy(navigation_,
                                                       navigation_title_);
  navigation_row_ = Row(navigation_title_, navigation_);
  root_.Children().Append(navigation_row_);
  navigation_changed_ =
      navigation_.SelectionChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
        const auto index = navigation_.SelectedIndex();
        if (!reconciling_ && index >= 0 &&
            static_cast<std::size_t>(index) < kNavigationPermissions.size()) {
          Act(AgentActionKind::kSetNavigationPermission, 0,
              std::to_underlying(
                  kNavigationPermissions[static_cast<std::size_t>(index)]));
        }
      });

  // Sites the agent can open without asking.
  sites_.Spacing(kTokens.settings.heading_gap);
  sites_title_ = Wrapped(kTokens.settings.body_size);
  sites_title_.FontWeight(kSemiBold);
  sites_detail_ = Wrapped(kTokens.settings.description_size, true);
  site_input_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  SettingsStyle::Button(add_site_);
  auto add = Grid();
  add.ColumnSpacing(kTokens.settings.row_gap);
  AddColumn(add, 1, xaml::GridUnitType::Star);
  AddColumn(add, 0, xaml::GridUnitType::Auto);
  add.Children().Append(site_input_);
  Grid::SetColumn(add_site_, 1);
  add.Children().Append(add_site_);
  site_error_ = Wrapped(kTokens.settings.description_size, true);
  site_error_.Visibility(xaml::Visibility::Collapsed);
  site_list_.Spacing(kTokens.settings.row_gap);
  sites_.Children().Append(sites_title_);
  sites_.Children().Append(sites_detail_);
  sites_.Children().Append(add);
  sites_.Children().Append(site_error_);
  sites_.Children().Append(site_list_);
  root_.Children().Append(sites_);
  added_site_ = add_site_.Click(winrt::auto_revoke,
                                [this](auto&&, auto&&) { AddSite(); });
  site_key_ = site_input_.KeyDown(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
        if (args.Key() == winrt::Windows::System::VirtualKey::Enter) {
          args.Handled(true);
          AddSite();
        }
      });
}

AgentSettings::~AgentSettings() {
  lifetime_.reset();
  DismissDialog();
}

void AgentSettings::DismissDialog() noexcept {
  if (auto dialog = std::exchange(dialog_, controls::ContentDialog{nullptr})) {
    try {
      dialog.Hide();
    } catch (...) {
      platform::WriteDefaultLog(LogLevel::kWarning,
                                "Agent settings dialog could not close");
    }
  }
}

controls::TextBlock AgentSettings::Wrapped(double size, bool secondary) const {
  auto label = Label(L"", size);
  label.FontFamily(
      media::FontFamily(winrt::to_hstring(kTokens.settings.font_family)));
  label.TextWrapping(xaml::TextWrapping::Wrap);
  label.TextTrimming(xaml::TextTrimming::None);
  label.Foreground(secondary ? style_.secondary : style_.text);
  return label;
}

controls::Grid AgentSettings::Row(const xaml::UIElement& labels,
                                  const xaml::UIElement& control) const {
  auto row = Grid();
  row.ColumnSpacing(kTokens.settings.control_gap);
  AddColumn(row, 1, xaml::GridUnitType::Star);
  AddColumn(row, 0, xaml::GridUnitType::Auto);
  row.Children().Append(labels);
  Grid::SetColumn(control.as<xaml::FrameworkElement>(), 1);
  control.as<xaml::FrameworkElement>().VerticalAlignment(
      xaml::VerticalAlignment::Center);
  row.Children().Append(control);
  return row;
}

void AgentSettings::Act(AgentActionKind kind,
                        std::uint64_t id,
                        std::uint32_t value,
                        std::string_view text) {
  context_.delegate.OnAgentAction(
      {.kind = kind, .id = id, .value = value, .text = text});
}

void AgentSettings::ApplyText(UiTextView text) {
  SetText(heading_, NativeText(UiText::kAgentSettings, text));
  SetText(component_title_, NativeText(UiText::kAgentComponent, text));
  update_.Content(
      winrt::box_value(NativeText(UiText::kAgentUpdateComponent, text)));
  SetText(save_title_, NativeText(UiText::kAgentSaveSessions, text));
  SetText(save_detail_, NativeText(UiText::kAgentSaveSessionsDetail, text));
  SetText(archive_title_, NativeText(UiText::kAgentArchiveAfter, text));
  SetText(delete_title_, NativeText(UiText::kAgentDeleteAfter, text));
  delete_all_.Content(
      winrt::box_value(NativeText(UiText::kAgentDeleteAll, text)));
  reconciling_ = true;
  for (const auto& [picker, days] :
       {std::pair{archive_, std::span<const std::uint32_t>(kAgentArchiveDays)},
        std::pair{delete_after_,
                  std::span<const std::uint32_t>(kAgentDeleteDays)}}) {
    const auto selected = picker.SelectedIndex();
    picker.Items().Clear();
    for (const auto value : days)
      picker.Items().Append(
          winrt::box_value(NativeText(DaysText(value), text)));
    picker.SelectedIndex(selected);
  }
  SetText(navigation_title_, NativeText(UiText::kAgentNavigation, text));
  navigation_.Items().Clear();
  for (const auto label :
       {UiText::kAgentNavigationAsk, UiText::kAgentNavigationAllow,
        UiText::kAgentNavigationBlock}) {
    navigation_.Items().Append(winrt::box_value(NativeText(label, text)));
  }
  reconciling_ = false;
  SetText(skills_title_, NativeText(UiText::kAgentSkills, text));
  SetText(skills_detail_, NativeText(UiText::kAgentSkillsDetail, text));
  new_skill_.Content(
      winrt::box_value(NativeText(UiText::kAgentNewSkill, text)));
  import_folder_.Content(
      winrt::box_value(NativeText(UiText::kAgentImportFolder, text)));
  import_zip_.Content(
      winrt::box_value(NativeText(UiText::kAgentImportZip, text)));
  SetText(sites_title_, NativeText(UiText::kAgentSites, text));
  SetText(sites_detail_, NativeText(UiText::kAgentSitesDetail, text));
  site_input_.PlaceholderText(NativeText(UiText::kAgentSitePlaceholder, text));
  xaml::Automation::AutomationProperties::SetName(
      site_input_, NativeText(UiText::kAgentSites, text));
  add_site_.Content(winrt::box_value(NativeText(UiText::kAgentAddSite, text)));
  SetText(site_error_, NativeText(UiText::kAgentSiteInvalid, text));
  text_ready_ = true;
}

void AgentSettings::Render(const AgentVm& vm,
                           UiTextView text,
                           bool refresh_text) {
  state_ = vm.state;
  text_ = text;
  if (!vm.settings_visible || !vm.state) {
    DismissDialog();
    return;
  }
  if (!text_ready_ || refresh_text) {
    ApplyText(text);
    // Rows take their labels again below.
    skill_rows_.clear();
    skill_order_.clear();
    skill_list_.Children().Clear();
    site_rows_.clear();
    site_order_.clear();
    site_list_.Children().Clear();
  }
  const auto& state = *vm.state;
  reconciling_ = true;
  struct Reset {
    bool& value;
    ~Reset() { value = false; }
  } reset{reconciling_};
  RenderComponent(state, text);
  RenderHistory(state);
  const auto mode = std::ranges::find(kNavigationPermissions,
                                      state.host.navigation_permission);
  Show(navigation_row_, mode != kNavigationPermissions.end());
  if (mode != kNavigationPermissions.end()) {
    const auto index = static_cast<int>(mode - kNavigationPermissions.begin());
    if (navigation_.SelectedIndex() != index) {
      navigation_.SelectedIndex(index);
    }
  }
  ReconcileSkills(state, text);
  ReconcileSites(state, text);
}

void AgentSettings::RenderComponent(const AgentState& state, UiTextView text) {
  const auto& host = state.host;
  winrt::hstring status;
  switch (host.availability) {
    case AgentAvailability::kInstalling:
      status =
          host.flags.Has(AgentStateFlag::kComponentVerifying)
              ? NativeText(UiText::kAgentComponentVerifying, text)
          : host.component_progress >= 0
              ? winrt::hstring(std::wstring(NativeText(
                                   UiText::kAgentComponentDownloading, text)) +
                               std::format(L" {}%", host.component_progress))
              : NativeText(UiText::kAgentComponentDownloading, text);
      break;
    case AgentAvailability::kUnavailable:
      status = host.error.empty()
                   ? NativeText(UiText::kAgentComponentFailed, text)
                   : winrt::hstring(
                         std::wstring(
                             NativeText(UiText::kAgentComponentFailed, text)) +
                         L": " + std::wstring(winrt::to_hstring(host.error)));
      break;
    case AgentAvailability::kReady:
    case AgentAvailability::kOff:
      status =
          host.component_version.empty()
              ? NativeText(UiText::kAgentComponentNone, text)
              : winrt::hstring(
                    std::wstring(
                        NativeText(UiText::kAgentComponentVersion, text)) +
                    L" " +
                    std::wstring(winrt::to_hstring(host.component_version)));
      break;
  }
  SetText(component_status_, status);
  Show(update_, host.flags.Has(AgentStateFlag::kComponentUpdate) &&
                    host.availability != AgentAvailability::kInstalling);
}

void AgentSettings::Retention(const controls::ComboBox& picker,
                              std::span<const std::uint32_t> days,
                              std::uint32_t value) {
  const auto found = std::ranges::find(days, value);
  const auto index = found == days.end()
                         ? -1
                         : static_cast<std::int32_t>(found - days.begin());
  if (picker.SelectedIndex() != index)
    picker.SelectedIndex(index);
}

void AgentSettings::RenderHistory(const AgentState& state) {
  const bool enabled = state.host.flags.Has(AgentStateFlag::kHistoryEnabled);
  if (save_.IsOn() != enabled)
    save_.IsOn(enabled);
  Retention(archive_, kAgentArchiveDays, state.host.archive_after_days);
  Retention(delete_after_, kAgentDeleteDays, state.host.delete_after_days);
  archive_.IsEnabled(enabled);
  delete_after_.IsEnabled(enabled);
  delete_all_.IsEnabled(!state.sessions.empty() || enabled);
}

void AgentSettings::ReconcileSkills(const AgentState& state, UiTextView text) {
  std::erase_if(skill_rows_, [&](const auto& entry) {
    return !state.FindSkill(entry.first);
  });
  std::vector<AgentSkillId> order;
  for (const auto& skill : state.skills) {
    order.push_back(skill.id);
    auto& entry = skill_rows_[skill.id];
    if (!entry) {
      entry = std::make_unique<SkillRow>();
      auto& row = *entry;
      auto labels = StackPanel();
      labels.Spacing(kTokens.settings.label_gap);
      row.name = Wrapped(kTokens.settings.body_size);
      row.badges = Wrapped(kTokens.settings.description_size, true);
      row.description = Wrapped(kTokens.settings.description_size, true);
      labels.Children().Append(row.name);
      labels.Children().Append(row.badges);
      labels.Children().Append(row.description);
      auto buttons = StackPanel();
      buttons.Orientation(controls::Orientation::Horizontal);
      buttons.Spacing(kTokens.settings.row_gap);
      const auto id = skill.id;
      const auto add = [&](controls::Button& button, UiText label,
                           std::move_only_function<void()> action) {
        button = controls::Button();
        SettingsStyle::Button(button);
        button.Content(winrt::box_value(NativeText(label, text)));
        buttons.Children().Append(button);
        row.clicks.push_back(button.Click(
            winrt::auto_revoke, [action = std::move(action)](
                                    auto&&, auto&&) mutable { action(); }));
      };
      add(row.review, UiText::kAgentReview, [this, id] { OpenReview(id); });
      add(row.edit, UiText::kAgentEdit, [this, id] {
        if (const auto* current = state_ ? state_->FindSkill(id) : nullptr)
          OpenEditor(current, false);
      });
      add(row.duplicate, UiText::kAgentDuplicate, [this, id] {
        if (const auto* current = state_ ? state_->FindSkill(id) : nullptr)
          OpenEditor(current, true);
      });
      add(row.reset, UiText::kAgentReset,
          [this, id] { Act(AgentActionKind::kResetSkill, id.value); });
      add(row.remove, UiText::kAgentRemove,
          [this, id] { Act(AgentActionKind::kRemoveSkill, id.value); });
      auto content = StackPanel();
      content.Spacing(kTokens.settings.row_gap);
      content.Children().Append(labels);
      content.Children().Append(buttons);
      row.card = style_.Card(content);
      row.card.Padding(UniformThickness(kTokens.settings.row_inset));
    }
    auto& row = *entry;
    SetText(row.name, winrt::to_hstring(skill.name));
    std::wstring badges;
    if (skill.origin == AgentSkillOrigin::kBuiltIn)
      badges = NativeText(UiText::kAgentBuiltIn, text);
    else if (skill.origin == AgentSkillOrigin::kImported)
      badges = NativeText(UiText::kAgentImported, text);
    const auto badge = [&](UiText label) {
      if (!badges.empty())
        badges += L" · ";
      badges += NativeText(label, text);
    };
    if (skill.flags.Has(AgentSkillFlag::kEdited))
      badge(UiText::kAgentEdited);
    if (skill.flags.Has(AgentSkillFlag::kPlugin))
      badge(UiText::kAgentPlugin);
    if (skill.flags.Has(AgentSkillFlag::kNeedsReview))
      badge(UiText::kAgentNeedsReview);
    SetText(row.badges, winrt::hstring(badges));
    Show(row.badges, !badges.empty());
    SetText(row.description, winrt::to_hstring(skill.description));
    Show(row.description, !skill.description.empty());
    const bool review = skill.flags.Has(AgentSkillFlag::kNeedsReview);
    Show(row.review, review);
    Show(row.edit, !review && !skill.flags.Has(AgentSkillFlag::kPlugin));
    Show(row.duplicate, !review);
    Show(row.reset, skill.origin == AgentSkillOrigin::kBuiltIn &&
                        skill.flags.Has(AgentSkillFlag::kEdited));
    Show(row.remove, skill.origin != AgentSkillOrigin::kBuiltIn);
  }
  if (order != skill_order_) {
    skill_list_.Children().Clear();
    for (const auto id : order)
      skill_list_.Children().Append(skill_rows_.at(id)->card);
    skill_order_ = std::move(order);
  }
}

void AgentSettings::ReconcileSites(const AgentState& state, UiTextView text) {
  std::erase_if(site_rows_, [&](const auto& entry) {
    return std::ranges::find(state.sites, entry.first, &AgentSite::id) ==
           state.sites.end();
  });
  std::vector<AgentSiteId> order;
  for (const auto& site : state.sites) {
    order.push_back(site.id);
    auto& entry = site_rows_[site.id];
    if (!entry) {
      entry = std::make_unique<SiteRow>();
      auto& row = *entry;
      auto labels = StackPanel();
      labels.Spacing(kTokens.settings.label_gap);
      row.origin = Wrapped(kTokens.settings.body_size);
      row.badge = Wrapped(kTokens.settings.description_size, true);
      labels.Children().Append(row.origin);
      labels.Children().Append(row.badge);
      row.remove = controls::Button();
      SettingsStyle::Button(row.remove);
      row.remove.Content(
          winrt::box_value(NativeText(UiText::kAgentRemove, text)));
      const auto id = site.id;
      row.click =
          row.remove.Click(winrt::auto_revoke, [this, id](auto&&, auto&&) {
            Act(AgentActionKind::kRemoveSite, id.value);
          });
      row.row = Row(labels, row.remove);
    }
    auto& row = *entry;
    SetText(row.origin, winrt::to_hstring(site.origin));
    SetText(row.badge, NativeText(UiText::kAgentSiteUserContent, text));
    Show(row.badge, site.flags.Has(AgentSiteFlag::kUserContent));
    Accessible(row.remove,
               std::wstring(NativeText(UiText::kAgentRemove, text)) + L" " +
                   std::wstring(winrt::to_hstring(site.origin)));
  }
  if (order != site_order_) {
    site_list_.Children().Clear();
    for (const auto id : order)
      site_list_.Children().Append(site_rows_.at(id)->row);
    site_order_ = std::move(order);
  }
}

// ----------------------------------------------------------------- dialogs

controls::ContentDialog AgentSettings::NewDialog(const winrt::hstring& title) {
  DismissDialog();
  controls::ContentDialog dialog;
  dialog.XamlRoot(root_.XamlRoot());
  dialog.RequestedTheme(root_.ActualTheme());
  dialog.FlowDirection(root_.FlowDirection());
  dialog.Title(winrt::box_value(title));
  dialog.CloseButtonText(NativeText(UiText::kAgentCancel, text_));
  dialog.DefaultButton(controls::ContentDialogButton::Close);
  return dialog;
}

void AgentSettings::ShowDialog(controls::ContentDialog dialog,
                               DialogDone done) {
  dialog_ = dialog;
  Run(dialog, lifetime_,
      [this, dialog,
       done = std::move(done)](ContentDialogResult result) mutable {
        if (dialog_ == dialog)
          dialog_ = nullptr;
        done(result);
      });
}

void AgentSettings::ConfirmHistoryOff() {
  auto dialog = NewDialog(NativeText(UiText::kAgentDeleteExisting, text_));
  auto body = Wrapped(kTokens.settings.body_size);
  body.Text(NativeText(UiText::kAgentDeleteExistingDetail, text_));
  dialog.Content(body);
  dialog.PrimaryButtonText(NativeText(UiText::kAgentDelete, text_));
  dialog.SecondaryButtonText(NativeText(UiText::kAgentKeep, text_));
  ShowDialog(dialog, [this](ContentDialogResult result) {
    if (result == ContentDialogResult::Primary)
      Act(AgentActionKind::kSetHistory, 0, 2);
    else if (result == ContentDialogResult::Secondary)
      Act(AgentActionKind::kSetHistory, 0, 0);
    else if (state_ &&
             state_->host.flags.Has(AgentStateFlag::kHistoryEnabled)) {
      // Cancelled: the host still saves sessions.
      reconciling_ = true;
      save_.IsOn(true);
      reconciling_ = false;
    }
  });
}

void AgentSettings::ConfirmDeleteAll() {
  auto dialog = NewDialog(NativeText(UiText::kAgentDeleteAllConfirm, text_));
  auto body = Wrapped(kTokens.settings.body_size);
  body.Text(NativeText(UiText::kAgentDeleteAllDetail, text_));
  dialog.Content(body);
  dialog.PrimaryButtonText(NativeText(UiText::kAgentDelete, text_));
  ShowDialog(dialog, [this](ContentDialogResult result) {
    if (result == ContentDialogResult::Primary)
      Act(AgentActionKind::kDeleteHistory);
  });
}

void AgentSettings::OpenEditor(const AgentSkill* skill, bool duplicate) {
  auto dialog = NewDialog(NativeText(
      skill && !duplicate ? UiText::kAgentEdit : UiText::kAgentNewSkill,
      text_));
  auto content = StackPanel();
  content.Spacing(kTokens.settings.row_gap);
  controls::TextBox name, description, instructions;
  name.Header(winrt::box_value(NativeText(UiText::kAgentSkillName, text_)));
  description.Header(
      winrt::box_value(NativeText(UiText::kAgentSkillDescription, text_)));
  instructions.Header(
      winrt::box_value(NativeText(UiText::kAgentSkillInstructions, text_)));
  instructions.AcceptsReturn(true);
  instructions.TextWrapping(xaml::TextWrapping::Wrap);
  instructions.Height(kTokens.agent.history_max_height / 2);
  controls::ScrollViewer::SetVerticalScrollBarVisibility(
      instructions, controls::ScrollBarVisibility::Auto);
  if (skill) {
    name.Text(winrt::to_hstring(skill->name));
    description.Text(winrt::to_hstring(skill->description));
    instructions.Text(winrt::to_hstring(skill->instructions));
  }
  content.Children().Append(name);
  content.Children().Append(description);
  content.Children().Append(instructions);
  auto heading = Wrapped(kTokens.settings.body_size);
  heading.Text(NativeText(UiText::kAgentSkillProviders, text_));
  content.Children().Append(heading);
  std::vector<std::pair<AgentProviderId, controls::CheckBox>> providers;
  for (const auto& provider : state_->providers) {
    controls::CheckBox check;
    check.Content(winrt::box_value(winrt::to_hstring(provider.name)));
    check.IsChecked(!skill || std::ranges::find(skill->enabled, provider.id) !=
                                  skill->enabled.end());
    content.Children().Append(check);
    providers.emplace_back(provider.id, check);
  }
  controls::ScrollViewer scroll;
  scroll.Content(content);
  dialog.Content(scroll);
  dialog.PrimaryButtonText(NativeText(UiText::kAgentSave, text_));
  dialog.DefaultButton(controls::ContentDialogButton::Primary);
  const AgentSkillId id = skill && !duplicate ? skill->id : AgentSkillId{};
  ShowDialog(dialog, [this, id, name, description, instructions,
                      providers =
                          std::move(providers)](ContentDialogResult result) {
    if (result != ContentDialogResult::Primary)
      return;
    const auto name_text = winrt::to_string(name.Text());
    const auto description_text = winrt::to_string(description.Text());
    const auto instructions_text = winrt::to_string(instructions.Text());
    if (name_text.empty() || instructions_text.empty())
      return;
    std::vector<AgentProviderId> enabled;
    for (const auto& [provider, check] : providers)
      if (winrt::unbox_value_or<bool>(check.IsChecked(), false))
        enabled.push_back(provider);
    const auto* current = id && state_ ? state_->FindSkill(id) : nullptr;
    const bool content_changed = !current || current->name != name_text ||
                                 current->description != description_text ||
                                 current->instructions != instructions_text;
    auto sorted = enabled;
    std::ranges::sort(sorted);
    auto previous = current ? current->enabled : std::vector<AgentProviderId>{};
    std::ranges::sort(previous);
    if (content_changed)
      context_.delegate.OnAgentAction({.kind = AgentActionKind::kSaveSkill,
                                       .id = id.value,
                                       .text = instructions_text,
                                       .name = name_text,
                                       .description = description_text,
                                       .providers = enabled});
    else if (sorted != previous)
      context_.delegate.OnAgentAction(
          {.kind = AgentActionKind::kSetSkillProviders,
           .id = id.value,
           .providers = enabled});
  });
}

void AgentSettings::OpenReview(AgentSkillId id) {
  const auto* skill = state_ ? state_->FindSkill(id) : nullptr;
  if (!skill)
    return;
  auto dialog = NewDialog(winrt::to_hstring(skill->name));
  auto content = StackPanel();
  content.Spacing(kTokens.settings.row_gap);
  auto description = Wrapped(kTokens.settings.description_size, true);
  description.Text(winrt::to_hstring(skill->description));
  auto heading = Wrapped(kTokens.settings.body_size);
  heading.FontWeight(kSemiBold);
  heading.Text(NativeText(UiText::kAgentSkillInstructions, text_));
  auto instructions = Wrapped(kTokens.settings.description_size);
  instructions.IsTextSelectionEnabled(true);
  instructions.Text(winrt::to_hstring(skill->instructions));
  content.Children().Append(description);
  content.Children().Append(heading);
  content.Children().Append(instructions);
  if (!skill->ignored.empty()) {
    auto ignored_heading = Wrapped(kTokens.settings.body_size);
    ignored_heading.FontWeight(kSemiBold);
    ignored_heading.Text(NativeText(UiText::kAgentSkillIgnored, text_));
    auto ignored = Wrapped(kTokens.settings.description_size, true);
    ignored.Text(winrt::to_hstring(skill->ignored));
    content.Children().Append(ignored_heading);
    content.Children().Append(ignored);
  }
  controls::ScrollViewer scroll;
  scroll.MaxHeight(kTokens.agent.history_max_height);
  scroll.Content(content);
  dialog.Content(scroll);
  dialog.PrimaryButtonText(NativeText(UiText::kAgentApprove, text_));
  dialog.SecondaryButtonText(NativeText(UiText::kAgentRemove, text_));
  ShowDialog(dialog, [this, id](ContentDialogResult result) {
    if (result == ContentDialogResult::Primary)
      Act(AgentActionKind::kApproveSkill, id.value);
    else if (result == ContentDialogResult::Secondary)
      Act(AgentActionKind::kRemoveSkill, id.value);
  });
}

void AgentSettings::AddSite() {
  const auto site = winrt::to_string(site_input_.Text());
  if (site.empty() || !state_)
    return;
  const auto flags = context_.delegate.OnAgentSiteQuery(site);
  Show(site_error_, !flags.Has(AgentSiteFlag::kValid));
  if (!flags.Has(AgentSiteFlag::kValid))
    return;
  if (!flags.Has(AgentSiteFlag::kUserContent)) {
    site_input_.Text(L"");
    Act(AgentActionKind::kAddSite, 0, 0, site);
    return;
  }
  // Pages with user content can carry hidden instructions for the agent.
  auto dialog = NewDialog(NativeText(UiText::kAgentUserContentTitle, text_));
  auto body = Wrapped(kTokens.settings.body_size);
  body.Text(state_->host.user_content_warning.empty()
                ? NativeText(UiText::kAgentUserContent, text_)
                : winrt::to_hstring(state_->host.user_content_warning));
  dialog.Content(body);
  dialog.PrimaryButtonText(NativeText(UiText::kAgentAllow, text_));
  ShowDialog(dialog, [this, site](ContentDialogResult result) {
    if (result != ContentDialogResult::Primary)
      return;
    site_input_.Text(L"");
    Act(AgentActionKind::kAddSite, 0, 1, site);
  });
}
}  // namespace kr::win
