#include <utility>

#include "krypton/ui/model/containers.hpp"
#include "krypton/ui/shell/shell.hpp"

namespace kr {

bool BrowserPort::CanDraftSpace() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, finish_space_draft) &&
         table_.begin_space_draft && table_.finish_space_draft;
}

bool BrowserPort::BeginSpaceDraft(std::uint64_t request,
                                  const Space& seed) const {
  if (!CanDraftSpace())
    return false;
  const KrSpace value{sizeof(KrSpace),
                      0,
                      {seed.name.data(), seed.name.size()},
                      {seed.glyph.data(), seed.glyph.size()},
                      seed.color.argb};
  return table_.begin_space_draft(table_.self, request, &value) == KR_OK;
}

bool BrowserPort::FinishSpaceDraft(SpaceId space, bool commit) const {
  return CanDraftSpace() &&
         table_.finish_space_draft(table_.self, space.value, commit) == KR_OK;
}

Result<void> Shell::BeginSidebarSpaceDraft(Space seed,
                                           std::uint64_t interaction) {
  if (pending_space_draft_)
    return Fail(ErrorCode::kUnsupported, "Space creation is already pending");
  if (++next_space_draft_request_ == 0)
    ++next_space_draft_request_;
  seed.name = store_.text()[UiText::kSpaceCreationSeed];
  pending_space_draft_ =
      PendingSpaceDraft{next_space_draft_request_, interaction};
  if (browser_.BeginSpaceDraft(next_space_draft_request_, seed))
    return {};
  pending_space_draft_.reset();
  view_->ShowNotification(store_.text()[UiText::kSpaceCreationUnavailable]);
  return Fail(ErrorCode::kUnsupported, "Space creation was rejected");
}

void Shell::CancelPendingSpaceDraft() noexcept {
  // Keep the request until completion so its exact draft can be discarded.
  if (pending_space_draft_)
    pending_space_draft_->interaction.reset();
}

void Shell::SpaceDraftReady(std::uint64_t request,
                            SpaceId space,
                            bool succeeded) {
  if (!pending_space_draft_ || pending_space_draft_->request != request)
    return;
  // Let the host finish publishing the selection before opening or discarding.
  view_->PostTask([this, alive = std::weak_ptr<int>(lifetime_), request, space,
                   succeeded] {
    if (alive.expired() || !pending_space_draft_ ||
        pending_space_draft_->request != request)
      return;
    const auto pending = std::exchange(pending_space_draft_, std::nullopt);
    const bool current =
        pending->interaction &&
        pending->interaction == view_->AutomaticAddressFocusGeneration(false);
    if (!succeeded) {
      if (current)
        view_->ShowNotification(
            store_.text()[UiText::kSpaceCreationUnavailable]);
      return;
    }
    const auto* draft = store_.FindSpace(space);
    if (!current || !draft || store_.active_space() != space ||
        OnboardingActive()) {
      (void)browser_.FinishSpaceDraft(space, false);
      return;
    }
    store_.OpenWorkspaceEditor(*draft, false, {},
                               SpaceCreationState{*pending->interaction});
    OnContainerCatalogRequested(ContainerProfile(space));
    ScheduleRender();
  });
}

Result<void> Shell::CommitSidebarSpaceDraft(std::uint32_t serial,
                                            std::string_view name,
                                            std::string_view glyph,
                                            std::string_view container) {
  const auto& editor = store_.ui().workspace_editor;
  const auto id = editor.value.id;
  const auto* draft = store_.FindSpace(id);
  if (!editor.sidebar_creation || editor.serial != serial || !draft ||
      id != store_.active_space() || committed_space_draft_)
    return Fail(ErrorCode::kInvalidArgument, "Space draft is no longer active");
  const auto value = PrepareWorkspaceEdit(WorkspaceEditKind::kUpsert, draft,
                                          false, name, glyph, draft->color);
  if (!value)
    return std::unexpected(value.error());

  OnThemeEditorDismissed();
  const auto profile = ContainerProfile(id);
  const bool clear_default =
      containers_ && !containers_->Default(id, profile).empty();
  if ((!container.empty() || clear_default) &&
      !OnDefaultContainerChanged(id, profile, container))
    return Fail(ErrorCode::kInvalidArgument, "Default container was rejected");
  browser_.EditWorkspace(WorkspaceEditKind::kUpsert, *value);
  // The host may republish the catalogue as part of commit.
  committed_space_draft_ = id;
  if (!browser_.FinishSpaceDraft(id, true)) {
    committed_space_draft_ = {};
    return Fail(ErrorCode::kInvalidArgument, "Space draft could not be saved");
  }
  return {};
}

}  // namespace kr
