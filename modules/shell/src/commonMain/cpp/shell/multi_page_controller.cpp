#include "krypton/ui/shell/shell.hpp"

namespace kr {
std::optional<TabItemVm> Shell::OnSplitCandidateRequested(TabId id) const {
  if (const auto* tab = store_.FindTab(id))
    return PresentTabItem(*tab, store_.presented_tab());
  return std::nullopt;
}
Result<void> BrowserPort::MultiPageCommand(
    const KrMultiPageCommand& command) const {
  if (!CanMultiPage())
    return Fail(ErrorCode::kUnsupported, "Multi-page commands are unavailable");
  const auto result = table_.multi_page_command(table_.self, &command);
  if (result != KR_OK)
    return Fail(result == KR_ERR_UNSUPPORTED ? ErrorCode::kUnsupported
                                             : ErrorCode::kInvalidArgument,
                "Multi-page command was rejected");
  return {};
}
Result<void> Shell::ShowSplitChooser() {
  DismissBoostEditor();
  if (!browser_.CanMultiPage() || OnboardingActive())
    return Fail(ErrorCode::kUnsupported, "Split chooser is unavailable");
  auto result = store_.OpenSplitChooser();
  if (result) {
    CloseAddress();
    ScheduleRender();
  }
  return result;
}
Result<void> Shell::ShowSplitChooser(SplitLayout layout) {
  if (!IsValidSplitLayout(layout) ||
      (IsSnapSplitLayout(layout) && !browser_.CanSnapLayouts()))
    return Fail(ErrorCode::kUnsupported, "Split layout unavailable");
  auto result = ShowSplitChooser();
  if (result)
    store_.SetSplitChooserLayout(layout);
  return result;
}
bool Shell::OnSplitSelectionChanged(std::span<const TabId> tabs) {
  const auto result = store_.SetSplitSelection(tabs);
  if (result)
    ScheduleRender();
  return result.has_value();
}

Result<void> Shell::ShowSplitOptions(TabId tab, Rect anchor) {
  if (!browser_.CanMultiPage() || OnboardingActive())
    return Fail(ErrorCode::kUnsupported, "Split options unavailable");
  auto result = store_.OpenSplitOptions(tab, anchor);
  if (result) {
    CloseAddress();
    ScheduleRender();
  }
  return result;
}
void Shell::OnSplitLayoutSelected(SplitLayout layout) {
  if (!IsValidSplitLayout(layout))
    return;
  if (IsSnapSplitLayout(layout) && !browser_.CanSnapLayouts())
    return;
  const auto selected = store_.ui().split_chooser;
  if (selected.open && selected.layout_only) {
    const auto* group = store_.SplitForTab(selected.target);
    if (group && group->id == selected.group &&
        group->revision == selected.group_revision) {
      const KrSplitEdit edit{sizeof(KrSplitEdit),
                             KR_SPLIT_SET_LAYOUT,
                             group->revision,
                             selected.target.value,
                             group->space.value,
                             0,
                             static_cast<KrSplitLayout>(layout),
                             0.5f};
      const KrMultiPageCommand command{
          .struct_size = sizeof(KrMultiPageCommand),
          .kind = KR_MULTI_PAGE_EDIT_SPLIT,
          .tab = selected.target.value,
          .group = group->id.value,
          .revision = group->revision,
          .edit = &edit};
      if (const auto result = browser_.MultiPageCommand(command); !result)
        return;
    }
    OnSplitChooserDismissed();
    return;
  }
  store_.SetSplitChooserLayout(layout);
  ScheduleRender();
}
void Shell::OnSplitChooserDismissed() {
  store_.CloseSplitChooser();
  ScheduleRender();
}
bool Shell::OnSplitChooserAccepted() {
  const auto selected = store_.ui().split_chooser;
  if (!selected.open || selected.count < 2)
    return false;
  if (IsSnapSplitLayout(selected.layout) && !browser_.CanSnapLayouts())
    return false;
  std::array<KrSplitMember, kMaxSplitMembers> members{};
  for (std::size_t i = 0; i < selected.count; ++i)
    members[i] = {sizeof(KrSplitMember), selected.selected[i].value};
  const KrMultiPageCommand command{
      .struct_size = sizeof(KrMultiPageCommand),
      .kind = KR_MULTI_PAGE_NEW_SPLIT,
      .tab = store_.presented_tab().value,
      .members = members.data(),
      .member_count = selected.count,
      .member_size = sizeof(KrSplitMember),
      .layout = static_cast<KrSplitLayout>(selected.layout)};
  const auto result = browser_.MultiPageCommand(command);
  if (result)
    OnSplitChooserDismissed();
  return result.has_value();
}
SplitDrop Shell::SplitDropAt(TabId dragged, TabId target) const {
  if (!browser_.CanMultiPage() || OnboardingActive() || dragged == target)
    return SplitDrop::kReorder;
  const auto available = [this](TabId id) {
    const auto* tab = store_.FindTab(id);
    return tab && !store_.IsTransientTab(id) &&
           (!store_.active_space() || store_.active_space() == tab->space ||
            tab->flags.Has(TabFlag::kFavorite));
  };
  if (!available(dragged) || !available(target))
    return SplitDrop::kReorder;
  const auto* group = store_.SplitForTab(target);
  if (group && (group->count >= kMaxSplitMembers ||
                store_.SplitForTab(dragged) == group))
    return SplitDrop::kBlocked;
  return SplitDrop::kAvailable;
}

void Shell::OnTabDroppedToSplit(TabId dragged, TabId target) {
  if (SplitDropAt(dragged, target) != SplitDrop::kAvailable)
    return;
  const auto* group = store_.SplitForTab(target);
  const auto* source = store_.FindTab(dragged);
  std::array<TabId, kMaxSplitMembers> order{target, dragged};
  std::size_t count = 2;
  auto layout = SplitLayout::kColumns;
  if (group) {
    const auto tabs = group->tabs();
    const auto position = std::ranges::find(tabs, target) - tabs.begin() + 1;
    if (!store_.SplitForTab(dragged) &&
        !source->flags.HasAny(TabFlag::kPinned | TabFlag::kFavorite) &&
        !store_.FindTab(target)->flags.Has(TabFlag::kPinned)) {
      const KrSplitEdit edit{sizeof(KrSplitEdit),
                             KR_SPLIT_INSERT,
                             group->revision,
                             dragged.value,
                             group->space.value,
                             static_cast<std::size_t>(position),
                             static_cast<KrSplitLayout>(group->layout),
                             0.5f};
      const KrMultiPageCommand command{
          .struct_size = sizeof(KrMultiPageCommand),
          .kind = KR_MULTI_PAGE_EDIT_SPLIT,
          .tab = dragged.value,
          .group = group->id.value,
          .revision = group->revision,
          .edit = &edit};
      if (browser_.MultiPageCommand(command))
        browser_.ActivateTab(dragged);
      return;
    }
    // The existing group creation path handles saved-tab copies and detaching
    // members from their old split, just as the split menu does.
    std::ranges::copy(tabs.first(position), order.begin());
    order[position] = dragged;
    std::ranges::copy(tabs.subspan(position), order.begin() + position + 1);
    count = group->count + 1;
    layout = group->layout;
  }
  std::array<KrSplitMember, kMaxSplitMembers> members{};
  for (std::size_t i = 0; i < count; ++i)
    members[i] = {sizeof(KrSplitMember), order[i].value};
  const KrMultiPageCommand command{
      .struct_size = sizeof(KrMultiPageCommand),
      .kind = KR_MULTI_PAGE_NEW_SPLIT,
      .tab = dragged.value,
      .members = members.data(),
      .member_count = count,
      .member_size = sizeof(KrSplitMember),
      .layout = static_cast<KrSplitLayout>(layout)};
  (void)browser_.MultiPageCommand(command);
}

bool Shell::DetachSplitPaneForDrop(TabId tab) {
  const auto* group = store_.SplitForTab(tab);
  if (!group)
    return false;
  const KrSplitEdit edit{sizeof(KrSplitEdit),
                         KR_SPLIT_DETACH,
                         group->revision,
                         tab.value,
                         group->space.value,
                         0,
                         static_cast<KrSplitLayout>(group->layout),
                         0.5f};
  const KrMultiPageCommand command{.struct_size = sizeof(KrMultiPageCommand),
                                   .kind = KR_MULTI_PAGE_EDIT_SPLIT,
                                   .tab = tab.value,
                                   .group = group->id.value,
                                   .revision = group->revision,
                                   .edit = &edit};
  return browser_.MultiPageCommand(command).has_value();
}

void Shell::OnSplitPaneActivated(TabId tab) {
  browser_.ActivateTab(tab);
}
void Shell::OnSplitPaneClosed(TabId tab) {
  if (store_.SplitForTab(tab))
    browser_.CloseTab(tab);
}
std::optional<SplitRowVm> Shell::OnSplitRowRequested(TabId tab) const {
  return PresentSplitRow(store_, tab);
}
Result<void> Shell::UpsertSplitGroup(const SplitGroup& group) {
  if (!browser_.CanMultiPage() ||
      (IsSnapSplitLayout(group.layout) && !browser_.CanSnapLayouts()))
    return Fail(ErrorCode::kUnsupported,
                "Host lacks complete multi-page support");
  auto result = store_.UpsertSplitGroup(group);
  if (result)
    ScheduleRender();
  return result;
}
Result<void> Shell::RemoveSplitGroup(SplitGroupId id, std::uint64_t revision) {
  if (!browser_.CanMultiPage())
    return Fail(ErrorCode::kUnsupported,
                "Host lacks complete multi-page support");
  auto result = store_.RemoveSplitGroup(id, revision);
  if (result)
    ScheduleRender();
  return result;
}
bool Shell::CanAnswerGlancePrompt() const noexcept {
  return browser_.CanAnswerGlancePrompt();
}

void Shell::OnGlancePromptAnswered(GlanceIdentity identity, bool keep) {
  if (const auto* multi = store_.multi_page();
      multi && multi->glance.phase == GlancePhase::kOpen &&
      multi->glance.prompt_due && multi->glance.identity == identity)
    browser_.AnswerGlancePrompt(keep);
}

Result<void> Shell::SetGlance(const GlanceState& state) {
  if (!browser_.CanMultiPage())
    return Fail(ErrorCode::kUnsupported,
                "Host lacks complete multi-page support");
  auto result = store_.SetGlance(state);
  if (result)
    ScheduleRender();
  return result;
}
}  // namespace kr
