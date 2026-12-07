#include <algorithm>
#include <string_view>
#include <utility>

#include "krypton/ui/shell/shell.hpp"

namespace kr {
bool Shell::OnWorkspaceSwipe(WorkspaceSwipeInput input) {
  auto& swipe = store_.EditWorkspaceSwipe();
  const auto& ui = store_.ui();
  const auto spaces = store_.spaces();
  if (!store_.layout_prefs().flags.Has(LayoutFlag::kWorkspaceSwipe) ||
      !browser_.CanSwitchWorkspaces() || spaces.size() < 2 ||
      OnboardingActive() || ui.settings.open || ui.command_bar.open ||
      ui.theme_editor.open || ui.workspace_editor.open ||
      ui.boost_editor.open || ui.split_chooser.open || !menu_anchors_.empty() ||
      store_.library().open) {
    swipe.Reset();
    return false;
  }
  const auto update = swipe.Update(input);
  if (update.direction) {
    const auto active =
        std::ranges::find(spaces, store_.active_space(), &Space::id);
    if (active != spaces.end()) {
      const auto index = static_cast<std::size_t>(active - spaces.begin());
      const auto next = *update.direction == WorkspaceSwipeDirection::kNext
                            ? (index + 1) % spaces.size()
                            : (index + spaces.size() - 1) % spaces.size();
      OnTabPreviewDismissed(ui.tab_preview.request_id);
      browser_.SwitchSpace(spaces[next].id);
    }
  }
  return update.consume;
}

Result<void> Shell::ShowTabIconEditor(TabId tab, std::string_view glyph) {
  DismissBoostEditor();
  if (OnboardingActive() || !browser_.CanSetTabIcon() || !store_.FindTab(tab))
    return Fail(ErrorCode::kInvalidArgument, "Icon editing is unavailable");
  CloseAddress();
  OnThemeEditorDismissed();
  OnTabPreviewDismissed(store_.ui().tab_preview.request_id);
  if (store_.ui().settings.open)
    OnSettingsDismissed();
  if (!menu_anchors_.empty())
    DismissMenu(menu_anchors_.begin()->first);
  store_.OpenWorkspaceEditor(Space{.name = "Icon", .glyph = std::string(glyph)},
                             true, tab);
  ScheduleRender();
  return {};
}
Result<void> Shell::ShowTabRenameEditor(TabId tab, std::string_view title) {
  if (const auto pending = gesture_tab_renames_.find(tab);
      pending != gesture_tab_renames_.end()) {
    const auto generation = pending->second;
    gesture_tab_renames_.erase(pending);
    if (generation != tab_rename_interaction_) {
      view_->TraceTabRename(ShellView::TabRenameTrace::kReplyStale);
      return {};
    }
    view_->TraceTabRename(ShellView::TabRenameTrace::kReplyAccepted);
  } else if (const auto from_menu = menu_tab_renames_.find(tab);
             from_menu != menu_tab_renames_.end()) {
    const auto generation = from_menu->second;
    menu_tab_renames_.erase(from_menu);
    if (generation != tab_rename_interaction_) {
      view_->TraceTabRename(ShellView::TabRenameTrace::kReplyStale);
      return {};
    }
    view_->TraceTabRename(ShellView::TabRenameTrace::kReplyAccepted);
  }
  if (!browser_.CanRenameTabs())
    return Fail(ErrorCode::kUnsupported, "Host cannot rename tabs");
  if (OnboardingActive() || !store_.FindTab(tab) || title.contains('\0'))
    return Fail(ErrorCode::kInvalidArgument, "Tab rename is unavailable");
  DismissBoostEditor();
  CloseAddress();
  OnThemeEditorDismissed();
  OnWorkspaceEditorDismissed();
  OnTabPreviewDismissed(store_.ui().tab_preview.request_id);
  while (!menu_anchors_.empty())
    DismissMenu(menu_anchors_.begin()->first);
  const auto* split = store_.SplitForTab(tab);
  if (!view_->RequestTabRenameEditor(
          tab, split ? SplitRepresentative(*split) : tab, title))
    return Fail(ErrorCode::kUnsupported, "No visible native tab strip");
  return {};
}

bool Shell::OnTabRenameSubmitted(TabId tab, std::string_view title) {
  return store_.FindTab(tab) && !title.contains('\0') &&
         browser_.RenameTab(tab, title);
}

void Shell::OnTabRenameRequested(TabId tab) {
  if (const auto* split = store_.SplitForTab(tab))
    tab = split->active;
  if (!store_.FindTab(tab) || !browser_.CanRequestTabRename()) {
    view_->TraceTabRename(ShellView::TabRenameTrace::kRequestUnavailable);
    return;
  }
  if (!gesture_tab_renames_.try_emplace(tab, tab_rename_interaction_).second) {
    view_->TraceTabRename(ShellView::TabRenameTrace::kPendingReply);
    return;
  }
  view_->TraceTabRename(ShellView::TabRenameTrace::kRequested);
  browser_.RequestTabRename(tab);
}

void Shell::OnTabRenameInteractionChanged() {
  ++tab_rename_interaction_;
  view_->CancelPendingTabRename();
}

bool Shell::CanResetPinnedTabs() const noexcept {
  return browser_.CanResetPinnedTabs();
}

void Shell::OnPinnedTabReset(TabId tab) {
  if (const auto* split = store_.SplitForTab(tab))
    tab = split->active;
  if (const auto* selected = store_.FindTab(tab);
      selected && selected->flags.Has(TabFlag::kAwayFromPin))
    browser_.ResetPinnedTab(tab);
}

Result<void> Shell::ShowWorkspaceEditor(SpaceId space) {
  DismissBoostEditor();
  if (OnboardingActive())
    return Fail(ErrorCode::kInvalidArgument, "Onboarding is showing");
  if (!browser_.CanEditWorkspaces())
    return Fail(ErrorCode::kUnsupported,
                "Host does not provide workspace editing");
  const auto* found = store_.FindSpace(space);
  if (space && !found)
    return Fail(ErrorCode::kNotFound, "Unknown workspace");
  const bool can_remove =
      found && !store_.spaces().empty() && store_.spaces().front().id != space;
  Space value = found ? *found : Space{.color = store_.theme().accent};
  CloseAddress();
  OnThemeEditorDismissed();
  OnTabPreviewDismissed(store_.ui().tab_preview.request_id);
  if (store_.ui().settings.open)
    OnSettingsDismissed();
  while (!menu_anchors_.empty())
    DismissMenu(menu_anchors_.begin()->first);
  store_.OpenWorkspaceEditor(std::move(value), can_remove);
  ScheduleRender();
  return {};
}

Result<void> Shell::OnWorkspaceSubmitted(WorkspaceEditKind kind,
                                         std::string_view name,
                                         std::string_view glyph) {
  const auto& state = store_.ui().workspace_editor;
  if (state.open && state.icon_tab) {
    if (!browser_.CanSetTabIcon() || !store_.FindTab(state.icon_tab) ||
        glyph.size() > 128 || glyph.contains('\0') ||
        (kind != WorkspaceEditKind::kUpsert &&
         kind != WorkspaceEditKind::kRemove))
      return Fail(ErrorCode::kInvalidArgument, "Icon edit is unavailable");
    if (kind == WorkspaceEditKind::kUpsert) {
      const auto value = PrepareWorkspaceEdit(
          WorkspaceEditKind::kUpsert, nullptr, false, "Icon", glyph, {});
      if (!value)
        return std::unexpected(value.error());
    }
    const auto tab = state.icon_tab;
    store_.CloseWorkspaceEditor();
    ScheduleRender();
    browser_.SetTabIcon(
        tab, kind == WorkspaceEditKind::kRemove ? std::string_view{} : glyph);
    return {};
  }

  if (!state.open || !browser_.CanEditWorkspaces() ||
      (kind != WorkspaceEditKind::kUpsert &&
       kind != WorkspaceEditKind::kRemove) ||
      (kind == WorkspaceEditKind::kRemove &&
       (!state.can_remove || store_.spaces().empty() ||
        store_.spaces().front().id == state.value.id)))
    return Fail(ErrorCode::kInvalidArgument, "Workspace edit is unavailable");
  const auto value = PrepareWorkspaceEdit(
      kind, state.value.id ? &state.value : nullptr, state.can_remove, name,
      glyph, store_.theme().accent);
  if (!value)
    return std::unexpected(value.error());
  store_.CloseWorkspaceEditor();
  ScheduleRender();
  browser_.EditWorkspace(kind, *value);
  return {};
}

Result<void> Shell::OnWorkspaceProfileSubmitted(WorkspaceEditKind kind,
                                                std::string_view name,
                                                std::string_view glyph,
                                                ProfileId profile,
                                                std::string_view new_profile) {
  const auto& state = store_.ui().workspace_editor;
  if (kind != WorkspaceEditKind::kUpsert || !state.open || state.icon_tab ||
      !browser_.CanSetSpaceProfiles())
    return OnWorkspaceSubmitted(kind, name, glyph);
  const auto choices = store_.profile_choices();
  const auto choice = std::ranges::find(choices, profile, &ProfileChoice::id);
  const auto* current =
      state.value.id ? store_.FindSpaceProfile(state.value.id) : nullptr;
  const bool create_profile = !new_profile.empty();
  if (!create_profile && (!profile || choice == choices.end()))
    return Fail(ErrorCode::kInvalidArgument, "Choose a profile");
  const bool changed = create_profile || (current ? current->profile != profile
                                                  : !choice->current);
  if (!changed)
    return OnWorkspaceSubmitted(kind, name, glyph);
  if (new_profile.size() > 128 || new_profile.contains('\0'))
    return Fail(ErrorCode::kInvalidArgument, "Profile name is invalid");
  // Existing tabs keep their cookies and history; the host refuses too.
  if (current && current->in_use)
    return Fail(ErrorCode::kInvalidArgument, "Close the Space tabs first");
  const auto value = PrepareWorkspaceEdit(
      kind, state.value.id ? &state.value : nullptr, state.can_remove, name,
      glyph, store_.theme().accent);
  if (!value)
    return std::unexpected(value.error());
  const SpaceId id = state.value.id;
  store_.CloseWorkspaceEditor();
  ScheduleRender();
  const ProfileId target = create_profile ? ProfileId{} : profile;
  if (!id) {
    browser_.CreateSpace(*value, target, new_profile);
    return {};
  }
  browser_.EditWorkspace(kind, *value);
  browser_.SetSpaceProfile(id, target, new_profile);
  return {};
}

void Shell::OnWorkspaceEditorDismissed() {
  store_.CloseWorkspaceEditor();
  ScheduleRender();
}

}  // namespace kr
