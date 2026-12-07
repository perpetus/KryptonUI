#include <utility>

#include "krypton/ui/shell/shell.hpp"

namespace kr {
static_assert(std::to_underlying(AddressModifier::kShift) ==
              KR_ADDRESS_KEY_SHIFT);
static_assert(std::to_underlying(AddressModifier::kControl) ==
              KR_ADDRESS_KEY_CTRL);
static_assert(std::to_underlying(AddressKey::kControl) ==
              KR_ADDRESS_KEY_CONTROL);
bool BrowserPort::HandleAddressKey(AddressKey key,
                                   Flags<AddressModifier> modifiers) const {
  return KR_HAS_SLOT(&table_, KrBrowser, handle_address_key) &&
         table_.handle_address_key &&
         table_.handle_address_key(table_.self, std::to_underlying(key),
                                   modifiers.bits());
}
static_assert(std::to_underlying(AddressFlag::kOpen) == KR_ADDRESS_OPEN);
static_assert(std::to_underlying(AddressFlag::kFocused) == KR_ADDRESS_FOCUSED);
static_assert(std::to_underlying(AddressFlag::kNewTab) == KR_ADDRESS_NEW_TAB);
static_assert(std::to_underlying(WorkspaceEditKind::kUpsert) ==
              KR_WORKSPACE_UPSERT);
static_assert(std::to_underlying(WorkspaceEditKind::kRemove) ==
              KR_WORKSPACE_REMOVE);
namespace {
KrStr Borrow(std::string_view value) noexcept {
  return {value.data(), value.size()};
}
}  // namespace

bool BrowserPort::CanDictate() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, start_dictation) &&
         table_.start_dictation &&
         KR_HAS_SLOT(&table_, KrBrowser, stop_dictation) &&
         table_.stop_dictation;
}
void BrowserPort::StartDictation(std::uint32_t request) const {
  if (CanDictate())
    table_.start_dictation(table_.self, request);
}
void BrowserPort::StopDictation(std::uint32_t request) const {
  if (CanDictate())
    table_.stop_dictation(table_.self, request);
}

void BrowserPort::CancelSuggestions(std::uint32_t request) const {
  if (request && KR_HAS_SLOT(&table_, KrBrowser, cancel_suggestions) &&
      table_.cancel_suggestions)
    table_.cancel_suggestions(table_.self, request);
}

void BrowserPort::AddressStateChanged(Flags<AddressFlag> flags,
                                      std::uint32_t request,
                                      std::string_view text,
                                      AddressSelection selection,
                                      std::uint64_t revision) const {
  if (KR_HAS_SLOT(&table_, KrBrowser, address_state_changed) &&
      table_.address_state_changed) {
    const KrAddressState state{
        sizeof(KrAddressState), flags.bits(),  request,  Borrow(text),
        selection.start,        selection.end, revision, selection.composing};
    table_.address_state_changed(table_.self, &state);
  }
}

bool BrowserPort::SupportsSuggestionSnapshots() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, accept_suggestion_snapshot) &&
         table_.accept_suggestion_snapshot;
}

bool BrowserPort::CanDeleteSuggestionSnapshot() const noexcept {
  return SupportsSuggestionSnapshots() &&
         KR_HAS_SLOT(&table_, KrBrowser, delete_suggestion_snapshot) &&
         table_.delete_suggestion_snapshot;
}

void BrowserPort::DeleteSuggestionSnapshot(std::uint32_t request,
                                           std::uint64_t generation,
                                           std::size_t index) const {
  if (CanDeleteSuggestionSnapshot())
    table_.delete_suggestion_snapshot(table_.self, request, generation, index);
}

void BrowserPort::SelectSuggestionSnapshot(std::uint32_t request,
                                           std::uint64_t generation,
                                           std::size_t index) const {
  if (KR_HAS_SLOT(&table_, KrBrowser, select_suggestion_snapshot) &&
      table_.select_suggestion_snapshot)
    table_.select_suggestion_snapshot(table_.self, request, generation, index);
}

void BrowserPort::AcceptSuggestionSnapshot(std::uint32_t request,
                                           std::uint64_t generation,
                                           std::size_t index,
                                           Disposition disposition) const {
  if (SupportsSuggestionSnapshots())
    table_.accept_suggestion_snapshot(table_.self, request, generation, index,
                                      std::to_underlying(disposition));
}

bool BrowserPort::CanSetTabIcon() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, set_tab_icon) && table_.set_tab_icon;
}
bool BrowserPort::CanRenameTabs() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, rename_tab) && table_.rename_tab;
}
bool BrowserPort::RenameTab(TabId tab, std::string_view title) const {
  return CanRenameTabs() &&
         table_.rename_tab(table_.self, tab.value,
                           {title.data(), title.size()}) == KR_OK;
}
bool BrowserPort::CanRequestTabRename() const noexcept {
  return CanRenameTabs() &&
         KR_HAS_SLOT(&table_, KrBrowser, request_tab_rename) &&
         table_.request_tab_rename;
}
void BrowserPort::RequestTabRename(TabId tab) const {
  if (CanRequestTabRename())
    table_.request_tab_rename(table_.self, tab.value);
}
bool BrowserPort::CanResetPinnedTabs() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, reset_pinned_tab) &&
         table_.reset_pinned_tab;
}
void BrowserPort::ResetPinnedTab(TabId tab) const {
  if (CanResetPinnedTabs())
    table_.reset_pinned_tab(table_.self, tab.value);
}
bool BrowserPort::CanPromoteQuickWindow() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, promote_quick_window) &&
         table_.promote_quick_window;
}
void BrowserPort::PromoteQuickWindow() const {
  if (CanPromoteQuickWindow())
    table_.promote_quick_window(table_.self);
}
bool BrowserPort::CanAnswerGlancePrompt() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, answer_glance_prompt) &&
         table_.answer_glance_prompt;
}

void BrowserPort::AnswerGlancePrompt(bool keep) const {
  if (CanAnswerGlancePrompt())
    table_.answer_glance_prompt(table_.self, keep);
}

bool BrowserPort::CanDismissQuickWindowNotice() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, dismiss_quick_window_notice) &&
         table_.dismiss_quick_window_notice;
}
void BrowserPort::DismissQuickWindowNotice(DownloadId download) const {
  if (CanDismissQuickWindowNotice())
    table_.dismiss_quick_window_notice(table_.self, download.value);
}
void BrowserPort::SetTabIcon(TabId tab, std::string_view glyph) const {
  if (CanSetTabIcon())
    table_.set_tab_icon(table_.self, tab.value, {glyph.data(), glyph.size()});
}
bool BrowserPort::CanEditWorkspaces() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, edit_workspace) &&
         table_.edit_workspace;
}

void BrowserPort::EditWorkspace(WorkspaceEditKind kind,
                                const Space& space) const {
  if (!CanEditWorkspaces())
    return;
  const KrSpace value{sizeof(KrSpace), space.id.value, Borrow(space.name),
                      Borrow(space.glyph), space.color.argb};
  table_.edit_workspace(table_.self, std::to_underlying(kind), &value);
}

bool BrowserPort::CanSetSpaceProfiles() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, create_space) &&
         table_.set_space_profile && table_.create_space;
}

void BrowserPort::SetSpaceProfile(SpaceId space,
                                  ProfileId profile,
                                  std::string_view new_profile) const {
  if (CanSetSpaceProfiles())
    (void)table_.set_space_profile(table_.self, space.value, profile.value,
                                   Borrow(new_profile));
}

void BrowserPort::CreateSpace(const Space& space,
                              ProfileId profile,
                              std::string_view new_profile) const {
  if (!CanSetSpaceProfiles())
    return;
  const KrSpace value{sizeof(KrSpace), 0, Borrow(space.name),
                      Borrow(space.glyph), space.color.argb};
  (void)table_.create_space(table_.self, &value, profile.value,
                            Borrow(new_profile));
}

void BrowserPort::SetShellMetrics(float width, float height) const {
  if (KR_HAS_SLOT(&table_, KrBrowser, set_shell_metrics) &&
      table_.set_shell_metrics) {
    const KrShellMetrics value{sizeof(KrShellMetrics), width, height};
    table_.set_shell_metrics(table_.self, &value);
  }
}

}  // namespace kr
