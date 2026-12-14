#include <algorithm>
#include <limits>
#include <utility>

#include "container_interaction.hpp"
#include "krypton/ui/core/env.hpp"
#include "krypton/ui/core/log.hpp"
#include "krypton/ui/shell/shell.hpp"

namespace kr {
namespace {
// Developer switch: KR_UI_CONTAINER_TRACE=1 logs catalog, binding and marker
// lookups through the host log, so one reproduction shows where a missing
// tab marker loses its colour.
bool ContainerTrace() {
  static const bool enabled = EnvFlag("KR_UI_CONTAINER_TRACE");
  return enabled;
}
}  // namespace

Color Shell::OnTabContainerMarker(TabId tab) const {
  if (!containers_) {
    if (ContainerTrace())
      Log(LogLevel::kWarning, "container trace: marker tab {} no state",
          tab.value);
    return {};
  }
  const auto* value = store_.FindTab(tab);
  const auto color =
      value ? containers_->Marker(
                  tab, value->space,
                  store_.appearance_prefs().flags.Has(
                      AppearanceFlag::kHideDefaultContainerMarkers))
            : Color{};
  if (ContainerTrace())
    Log(LogLevel::kWarning,
        "container trace: marker tab {} known {} space {} color {:08x}",
        tab.value, value != nullptr, value ? value->space.value : 0,
        color.argb);
  return color;
}

ProfileId Shell::ContainerProfile(SpaceId space) const {
  if (const auto* profile = store_.FindSpaceProfile(space))
    return profile->status == SpaceProfileStatus::kReady ? profile->profile
                                                         : ProfileId{};
  for (const auto& profile : store_.profile_choices()) {
    if (profile.current)
      return profile.id;
  }
  return containers_ ? containers_->primary_profile : ProfileId{};
}

bool Shell::ContainersSettingsAvailable() const {
  const auto* catalog = containers_
                            ? containers_->Catalog(containers_->primary_profile)
                            : nullptr;
  return browser_.CanEditContainers() && catalog && catalog->available;
}

Result<void> Shell::SetContainers(ProfileId profile, ContainerCatalog catalog) {
  if (!profile || (!catalog.available && !catalog.entries.empty()))
    return Fail(ErrorCode::kInvalidArgument, "Invalid container catalog");
  if (!containers_)
    containers_ = std::make_unique<ContainerState>();
  const auto available = catalog.available;
  const auto count = catalog.entries.size();
  auto result = containers_->SetCatalog(profile, std::move(catalog));
  if (ContainerTrace())
    Log(LogLevel::kWarning,
        "container trace: catalog profile {} available {} entries {} ok {}",
        profile.value, available, count, result.has_value());
  if (result) {
    store_.InvalidateContainers();
    if (store_.ui().settings.section == SettingsSection::kContainers &&
        !ContainersSettingsAvailable()) {
      if (store_.ui().settings.open)
        OnSettingsSectionSelected(SettingsSection::kWorkspaces);
      else
        store_.SelectSettingsSection(SettingsSection::kWorkspaces);
    }
    ReconcileContainerCreateFollowUp();
    ScheduleRender();
  }
  return result;
}

Result<void> Shell::UpdateContainer(ProfileId profile,
                                    ContainerEdit edit,
                                    Container value,
                                    std::size_t index) {
  if (!containers_)
    return Fail(ErrorCode::kUnsupported, "No container catalog");
  auto result =
      containers_->EditCatalog(profile, edit, std::move(value), index);
  if (result) {
    store_.InvalidateContainers();
    ReconcileContainerCreateFollowUp();
    ScheduleRender();
  }
  return result;
}

void Shell::UpsertRuntimeContainer(ProfileId profile, Container value) {
  if (ContainerTrace())
    Log(LogLevel::kWarning,
        "container trace: runtime profile {} id '{}' color {:08x}",
        profile.value, value.id, value.color.argb);
  if (!containers_)
    containers_ = std::make_unique<ContainerState>();
  containers_->UpsertRuntime(profile, std::move(value));
  store_.InvalidateContainers();
  ScheduleRender();
}

Result<void> Shell::SetTabContainer(TabId tab,
                                    ProfileId profile,
                                    std::string id) {
  if (ContainerTrace())
    Log(LogLevel::kWarning,
        "container trace: bind tab {} known {} profile {} id '{}'", tab.value,
        store_.FindTab(tab) != nullptr, profile.value, id);
  if (!store_.FindTab(tab) || (!id.empty() && !profile))
    return Fail(ErrorCode::kInvalidArgument,
                "Unknown tab or container profile");
  if (!containers_)
    containers_ = std::make_unique<ContainerState>();
  containers_->BindTab(tab, profile, std::move(id));
  store_.InvalidateContainers();
  ScheduleRender();
  return {};
}

void Shell::SetDefaultContainer(SpaceId space,
                                ProfileId profile,
                                std::string id) {
  if (!store_.FindSpace(space) || !profile ||
      ContainerProfile(space) != profile)
    return;
  if (!containers_)
    containers_ = std::make_unique<ContainerState>();
  containers_->SetDefault(space, profile, std::move(id));
  for (const auto& tab : store_.tabs()) {
    if (tab.space == space)
      containers_->InvalidateTab(tab.id);
  }
  store_.InvalidateContainers();
  ScheduleRender();
}

void Shell::OnContainerCatalogRequested(ProfileId profile) {
  if (profile && (!containers_ || !containers_->Catalog(profile)))
    browser_.RequestContainers(profile);
  store_.InvalidateContainers();
  ScheduleRender();
}

bool Shell::OnContainerEdited(ContainerEdit edit,
                              ProfileId profile,
                              const Container& value,
                              std::size_t index) {
  if (!containers_ || !profile || profile != containers_->primary_profile)
    return false;
  return browser_.EditContainer(edit, profile, value, index);
}

bool Shell::OnDefaultContainerChanged(SpaceId space,
                                      ProfileId profile,
                                      std::string_view id) {
  return containers_ && store_.FindSpace(space) && profile &&
         ContainerProfile(space) == profile &&
         (id.empty() || containers_->Find(profile, id)) &&
         browser_.SetDefaultContainer(space, profile, id);
}

void Shell::OnDefaultContainerRequested(SpaceId space) {
  if (store_.FindSpace(space)) {
    OnContainerCatalogRequested(ContainerProfile(space));
    browser_.RequestDefaultContainer(space);
  }
}

void Shell::OnDefaultContainerMarkersChanged(bool show) {
  auto prefs = store_.appearance_prefs();
  if (prefs.flags.Has(AppearanceFlag::kHideDefaultContainerMarkers) != show)
    return;
  prefs.flags.Set(AppearanceFlag::kHideDefaultContainerMarkers, !show);
  browser_.SetAppearancePrefs(prefs, store_.interface_font());
}

void Shell::SetSpaceCreationContainerDraft(ProfileId profile,
                                           std::string_view id) {
  if (!store_.ui().workspace_editor.sidebar_creation || !containers_)
    return;
  if (!container_interaction_)
    container_interaction_ = std::make_unique<ContainerInteraction>();
  container_interaction_->draft = profile && containers_->Find(profile, id)
                                      ? ContainerKey{profile, std::string(id)}
                                      : ContainerKey{};
}

void Shell::BeginContainerCreateFollowUp(const Space& draft,
                                         ProfileId profile) {
  if (!container_interaction_)
    return;
  auto choice = std::exchange(container_interaction_->draft, {});
  container_interaction_->pending.reset();
  ++container_interaction_->create_generation;
  if (!profile || profile != choice.profile || !containers_ ||
      !browser_.CanSetDefaultContainer() ||
      !containers_->Find(profile, choice.id))
    return;
  ContainerInteraction::PendingCreate pending;
  pending.origin = store_.active_space();
  pending.choice = std::move(choice);
  pending.name = draft.name;
  pending.glyph = draft.glyph;
  pending.color = draft.color;
  for (const auto& space : store_.spaces())
    pending.existing.insert(space.id);
  container_interaction_->pending = std::move(pending);
}

void Shell::CancelContainerCreateFollowUp() {
  if (container_interaction_) {
    container_interaction_->draft = {};
    container_interaction_->pending.reset();
    ++container_interaction_->create_generation;
  }
}

void Shell::ReconcileContainerCreateFollowUp() {
  if (!container_interaction_ || !container_interaction_->pending)
    return;
  auto& pending = *container_interaction_->pending;
  if (!containers_->Find(pending.choice.profile, pending.choice.id)) {
    CancelContainerCreateFollowUp();
    return;
  }
  SpaceId candidate;
  for (const auto& space : store_.spaces()) {
    if (pending.existing.contains(space.id))
      continue;
    if (candidate || space.name != pending.name ||
        space.glyph != pending.glyph || space.color != pending.color) {
      CancelContainerCreateFollowUp();
      return;
    }
    candidate = space.id;
  }
  if ((pending.candidate && pending.candidate != candidate) ||
      (store_.active_space() != pending.origin &&
       store_.active_space() != candidate)) {
    CancelContainerCreateFollowUp();
    return;
  }
  pending.candidate = candidate;
  if (!candidate || store_.active_space() != candidate)
    return;
  const auto* mapping = store_.FindSpaceProfile(candidate);
  if (!mapping)
    return;
  if (mapping->status != SpaceProfileStatus::kReady ||
      mapping->profile != pending.choice.profile) {
    CancelContainerCreateFollowUp();
    return;
  }
  if (std::exchange(pending.posted, true))
    return;
  const auto generation = container_interaction_->create_generation;
  view_->PostTask(
      [this, weak = std::weak_ptr<int>(lifetime_), generation, candidate] {
        if (weak.expired() || !container_interaction_->pending ||
            generation != container_interaction_->create_generation ||
            candidate != store_.active_space())
          return;
        auto choice = std::move(container_interaction_->pending->choice);
        container_interaction_->pending.reset();
        (void)OnDefaultContainerChanged(candidate, choice.profile, choice.id);
      });
}

bool Shell::ShowContainerTabMenu(std::uint32_t request, Rect anchor) {
  const auto space = store_.active_space();
  const auto profile = ContainerProfile(space);
  const auto* catalog = containers_ ? containers_->Catalog(profile) : nullptr;
  if (!space || !browser_.CanOpenContainerTab() || !catalog ||
      !catalog->available || catalog->entries.empty())
    return false;
  if (!container_interaction_)
    container_interaction_ = std::make_unique<ContainerInteraction>();
  ContainerInteraction::Menu menu{
      .request = request, .space = space, .profile = profile};
  MenuTree tree;
  auto& rows = tree.menus.emplace_back();
  for (const auto& entry : catalog->entries) {
    if (menu.ids.size() ==
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
      break;
    auto& item = rows.emplace_back();
    item.command_id = static_cast<std::int32_t>(menu.ids.size());
    item.label = store_.text()[UiText::kContainerNewTabIn];
    if (const auto location = item.label.find("{name}");
        location != std::string::npos)
      item.label.replace(location, 6, entry.name);
    item.glyph = ContainerGlyph(entry.icon);
    item.glyph_color = entry.color;
    menu.ids.push_back(entry.id);
  }
  container_interaction_->menu = std::move(menu);
  view_->ShowMenu(request, tree, anchor, store_.images(),
                  MenuKind::kNewTabContainers);
  return true;
}

void Shell::ContainerMenuCommand(std::uint32_t request, std::int32_t command) {
  if (!container_interaction_ || !container_interaction_->menu || command < 0)
    return;
  auto& menu = *container_interaction_->menu;
  if (menu.request == request &&
      static_cast<std::size_t>(command) < menu.ids.size())
    menu.selected = static_cast<std::size_t>(command);
}

void Shell::CloseContainerTabMenu(std::uint32_t request, bool activate) {
  if (!container_interaction_ || !container_interaction_->menu ||
      container_interaction_->menu->request != request)
    return;
  auto menu = std::move(*container_interaction_->menu);
  container_interaction_->menu.reset();
  if (!activate || !menu.selected || !view_)
    return;
  const auto interaction = view_->AutomaticAddressFocusGeneration(false);
  view_->PostMenuCloseTask([this, weak = std::weak_ptr<int>(lifetime_),
                            interaction, space = menu.space,
                            profile = menu.profile,
                            id = std::move(menu.ids[*menu.selected])] {
    if (weak.expired() || !interaction ||
        view_->AutomaticAddressFocusGeneration(true) != interaction ||
        OnboardingActive() || !menu_anchors_.empty() || !containers_ ||
        store_.active_space() != space || ContainerProfile(space) != profile ||
        !containers_->Find(profile, id))
      return;
    browser_.NewTabInContainer(space, profile, id);
  });
}

}  // namespace kr
