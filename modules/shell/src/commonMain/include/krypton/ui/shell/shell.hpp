#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include "krypton/ui/core/result.hpp"
#include "krypton/ui/layout/shell_layout.hpp"
#include "krypton/ui/model/model.hpp"
#include "krypton/ui/platform/shell_view.hpp"
#include "krypton/ui/presentation/presenter.hpp"
#include "krypton/ui/shell/browser_port.hpp"
#include "krypton/ui/shell/render_stats.hpp"
#include "krypton/ui/state/store.hpp"

namespace kr {
struct ContainerCatalog;
class ContainerState;
struct ContainerInteraction;

// One browser window's UI. Receives state from the host (through the ABI
// bridge), keeps it in the Store, renders at most once per UI-loop turn, and
// turns user input from the platform view into host intents.
class Shell final : public ShellViewDelegate {
  struct PassKey {
    explicit PassKey() = default;
  };

 public:
  [[nodiscard]] static Result<std::unique_ptr<Shell>> Create(
      void* parent_window,
      const KrBrowser& browser,
      const Theme& initial_theme = {},
      bool hosted = false);
  // Use Create(); the key keeps construction private while still allowing
  // std::make_unique.
  Shell(PassKey, const KrBrowser& browser);
  ~Shell();

  Shell(const Shell&) = delete;
  Shell& operator=(const Shell&) = delete;

  // Calls coalesce native rendering; window updates also report the host's
  // content rectangle synchronously, before returning.
  void SetWindowState(const WindowState& state);
  [[nodiscard]] Result<void> UpsertSplitGroup(const SplitGroup& group);
  [[nodiscard]] Result<void> RemoveSplitGroup(SplitGroupId id,
                                              std::uint64_t revision);
  [[nodiscard]] Result<void> SetGlance(const GlanceState& state);
  [[nodiscard]] std::optional<SplitRowVm> OnSplitRowRequested(
      TabId tab) const override;
  [[nodiscard]] std::optional<TabItemVm> OnSplitCandidateRequested(
      TabId tab) const override;
  void OnSplitPaneActivated(TabId tab) override;
  void OnSplitPaneClosed(TabId tab) override;
  [[nodiscard]] SplitDrop SplitDropAt(TabId dragged,
                                      TabId target) const override;
  void OnTabDroppedToSplit(TabId dragged, TabId target) override;
  [[nodiscard]] bool DetachSplitPaneForDrop(TabId tab) override;
  [[nodiscard]] Result<void> ShowSplitChooser();
  [[nodiscard]] Result<void> ShowSplitChooser(SplitLayout layout);
  [[nodiscard]] Result<void> ShowSplitOptions(TabId tab, Rect anchor);
  [[nodiscard]] bool OnSplitSelectionChanged(
      std::span<const TabId> tabs) override;
  void OnSplitLayoutSelected(SplitLayout layout) override;
  void OnSplitChooserDismissed() override;
  [[nodiscard]] bool OnSplitChooserAccepted() override;
  [[nodiscard]] Result<void> ShowTaskManager();
  [[nodiscard]] Result<void> UpsertTask(BrowserTask value);
  [[nodiscard]] Result<void> RemoveTask(TaskId id);
  [[nodiscard]] Result<void> ShowSitePermissions(std::string origin);
  [[nodiscard]] Result<void> UpsertSitePermission(SitePermission value);
  [[nodiscard]] Result<void> RemoveSitePermission(PermissionId id);
  [[nodiscard]] Result<void> ShowPermissionPrompt(PermissionPrompt value);
  void DismissPermissionPrompt(std::uint64_t request);
  [[nodiscard]] bool UrlDragChanged(Point point, bool active);
  void OnTaskManagerDismissed() override;
  void OnTaskSearchChanged(std::string_view text) override;
  void OnTaskFilterChanged(TaskFilter filter) override;
  void OnTaskSortChanged(TaskColumn column) override;
  void OnTasksSelected(std::span<const TaskId> ids) override;
  void OnEndTasks() override;
  void OnTaskActivated(TaskId id) override;
  void OnSitePermissionsDismissed() override;
  void OnSitePermissionsRequested() override;
  void OnPermissionSearchChanged(std::string_view text) override;
  void OnSitePermissionChanged(PermissionId id,
                               PermissionSetting setting) override;
  void OnSitePermissionsReset() override;
  void OnPermissionPromptDecision(std::uint64_t request,
                                  PermissionDecision decision) override;
  void SetTheme(const Theme& theme);
  [[nodiscard]] Result<void> SetWorkspaceTheme(SpaceId space,
                                               const WorkspaceTheme& theme);
  [[nodiscard]] Result<void> ShowThemeEditor(SpaceId space);
  void OnThemeEdited(const ThemeEdit& edit) override;
  void OnThemeEditorDismissed() override;
  void SetLayoutPrefs(const LayoutPrefs& prefs);
  [[nodiscard]] Result<void> SetAppearancePrefs(
      const AppearancePrefs& prefs,
      bool icon_pack_supplied = false,
      std::optional<std::string_view> interface_font = {});
  [[nodiscard]] Result<void> ShowSettings(
      std::optional<SettingsSection> section);
  [[nodiscard]] Result<void> UpsertPrivacyFeature(PrivacyFeature value);
  [[nodiscard]] Result<void> RemovePrivacyFeature(PrivacyFeatureId id);
  void OnPrivacyFeatureChanged(PrivacyFeatureId id, bool enabled) override;
  void OnPrivacyFeatureConfirmed(PrivacyFeatureId id, bool accepted) override;
  void OnPrivacyFeatureManage(PrivacyFeatureId id) override;
  void OnPrivacyRelaunch() override;
  [[nodiscard]] Result<void> UpsertDownload(Download value);
  [[nodiscard]] Result<void> RemoveDownload(DownloadId id);
  [[nodiscard]] Result<void> UpsertMediaSession(MediaSession value);
  [[nodiscard]] Result<void> RemoveMediaSession(MediaId id);
  [[nodiscard]] Result<void> SetLibrarySection(LibrarySection section,
                                               Flags<LibrarySectionFlag> flags);
  [[nodiscard]] Result<void> UpsertLibraryItem(LibraryItem value,
                                               LibraryItemId before);
  [[nodiscard]] Result<void> RemoveLibraryItem(LibraryItemId id);
  [[nodiscard]] Result<void> ShowLibrary(LibrarySection section);
  [[nodiscard]] Result<void> SetLibraryHistoryState(std::uint64_t generation,
                                                    std::uint32_t flags,
                                                    std::string_view site);
  [[nodiscard]] Result<void> ConfirmLibraryCommand(LibrarySection section,
                                                   LibraryItemId item,
                                                   LibraryCommand command);
  [[nodiscard]] Result<void> ShowOnboarding(bool first_run,
                                            OnboardingStep step);
  [[nodiscard]] Result<void> UpsertImportSource(ImportSource value);
  [[nodiscard]] Result<void> RemoveImportSource(ImportSourceId id);
  [[nodiscard]] Result<void> SetImportProgress(const ImportProgress& value);
  [[nodiscard]] Result<void> SetDefaultBrowserState(
      Flags<DefaultBrowserFlag> flags);
  [[nodiscard]] Result<void> UpsertSearchEngine(SearchEngine value);
  [[nodiscard]] Result<void> RemoveSearchEngine(SearchEngineId id);
  void OnOnboardingAction(OnboardingAction action) override;
  void OnOnboardingLayoutHovered(std::optional<LayoutChoice> choice) override;
  void OnOnboardingLayoutChosen(LayoutChoice choice) override;
  void OnOnboardingSideChosen(bool right) override;
  void OnOnboardingMorphSettled(std::uint32_t serial) override;
  void OnOnboardingColorPoint(Point client) override;
  void OnOnboardingThemeEdited(const ThemeEdit& edit, Point origin) override;
  void OnOnboardingImportChosen(ImportSourceId source) override;
  void OnOnboardingImportItemToggled(ImportData item, bool enabled) override;
  void OnOnboardingSearchChosen(SearchEngineId engine) override;
  void OnOnboardingDefaultChoice(bool make_default) override;
  void OnOnboardingHandoffFinished() override;
  void OnDownloadStackOpened() override;
  void OnDownloadCommand(DownloadId id, DownloadCommand command) override;
  void OnMediaCommand(MediaId id, MediaCommand command) override;
  void OnMediaSeek(MediaId id, double seconds) override;
  void OnLibraryToggled() override;
  void OnLibrarySectionSelected(LibrarySection section) override;
  void OnLibraryDismissed() override;
  void OnLibrarySearchChanged(std::string_view query) override;
  void OnLibraryFilterChanged(LibraryFilter filter,
                              std::uint32_t choice,
                              std::string_view key) override;
  void OnLibraryNextPage(std::uint64_t generation) override;
  void OnLibraryItemEnabled(LibraryItemId item, bool enabled) override;
  void OnLibraryCommandConfirmed(std::uint64_t serial, bool accepted) override;
  void OnLibrarySpaceEdit(SpaceId space,
                          std::string_view name,
                          std::string_view glyph) override;
  void OnLibrarySpaceCreate() override;
  void OnLibrarySpaceTheme(SpaceId space) override;
  void OnLibrarySpaceMove(SpaceId space, std::size_t index) override;
  void OnLibrarySpaceTabMove(TabId tab,
                             SpaceId space,
                             std::size_t index) override;
  void OnLibraryViewportChanged() override;
  [[nodiscard]] bool OnRoutingSubmitted(const RoutingDraft& value) override;
  void OnRoutingCancelled() override;
  [[nodiscard]] Result<void> ShowRoutingEditor(RoutingDraft value);
  void OnLibraryCommand(LibrarySection section,
                        LibraryItemId item,
                        LibraryCommand command) override;
  [[nodiscard]] Result<void> SetBrowserSettings(
      BrowserSettingsSnapshot snapshot);
  [[nodiscard]] Result<void> CompleteSettingsOperation(std::uint64_t request,
                                                       bool success);
  void OnBrowserSettingEdited(BrowserSetting setting,
                              std::uint32_t value) override;
  void OnSettingsAction(SettingsAction action) override;
  [[nodiscard]] Result<void> SetLocalModels(LocalModelsState value);
  // The Agent panel (agent_controller.cpp).
  [[nodiscard]] Result<void> SetAgentState(AgentHostState value);
  [[nodiscard]] Result<void> UpsertAgentProvider(AgentProvider value);
  [[nodiscard]] Result<void> RemoveAgentProvider(AgentProviderId id);
  [[nodiscard]] Result<void> UpsertAgentRequest(AgentRequest value);
  [[nodiscard]] Result<void> RemoveAgentRequest(AgentRequestId id);
  [[nodiscard]] Result<void> UpsertAgentActivity(AgentActivity value);
  [[nodiscard]] Result<void> ClearAgentActivity();
  [[nodiscard]] Result<void> UpsertAgentSession(AgentSession value);
  [[nodiscard]] Result<void> RemoveAgentSession(AgentSessionId id);
  [[nodiscard]] Result<void> UpsertAgentSkill(AgentSkill value);
  [[nodiscard]] Result<void> RemoveAgentSkill(AgentSkillId id);
  [[nodiscard]] Result<void> UpsertAgentSite(AgentSite value);
  [[nodiscard]] Result<void> RemoveAgentSite(AgentSiteId id);
  [[nodiscard]] Result<void> ShowAgentPanel(bool visible, bool focus_composer);
  [[nodiscard]] Result<void> SuggestAgentPrompt(std::string_view text);
  void OnAgentAction(const AgentAction& action) override;
  [[nodiscard]] Flags<AgentSiteFlag> OnAgentSiteQuery(
      std::string_view site) const override;
  void OnAgentPanelMeasured(float header, float footer) override;
  void OnLocalModelCommand(LocalModelKind kind,
                           std::uint32_t id,
                           LocalModelCommand command) override;
  void OnSettingsSearchEngine(SearchEngineId engine) override;
  [[nodiscard]] Result<void> OnSettingsWorkspaceSubmitted(
      WorkspaceEditKind kind,
      SpaceId id,
      std::string_view name,
      std::string_view glyph) override;
  void OnSettingsDismissed() override;
  void OnSettingsDeactivated() override;
  void OnSettingsSectionSelected(SettingsSection section) override;
  void OnSettingsNavigationChanged(bool collapsed) override;
  void OnAppearanceEdited(AppearanceEdit edit) override;
  void OnInterfaceFontSelected(std::string_view family) override;
  [[nodiscard]] bool CanRequestGlassBackdrop() const override;
  void OnGlassBackdropRequested(const GlassBackdropRequest& request) override;
  [[nodiscard]] Result<void> RegisterGlassBackdrop(
      const GlassBackdropResource& resource) {
    return view_->RegisterGlassBackdrop(resource);
  }
  [[nodiscard]] Result<void> SubmitGlassBackdrop(
      const GlassBackdropFrame& frame) {
    return view_->SubmitGlassBackdrop(frame);
  }
  [[nodiscard]] Result<void> DropGlassBackdrop(std::uint64_t id) {
    return view_->DropGlassBackdrop(id);
  }
  void OnSettingsLayoutSelected(LayoutChoice choice) override;
  bool RecordShortcut(bool active) override;
  ShortcutResult SetShortcut(std::uint32_t id,
                             ShortcutChord chord,
                             std::uint32_t replace) override;
  ShortcutResult UnassignShortcut(std::uint32_t id) override;
  ShortcutResult ResetShortcut(std::uint32_t id) override;
  void SetShortcuts(std::vector<ShortcutCommand> commands);
  void OnSettingsLayoutEdited(LayoutEdit edit) override;
  [[nodiscard]] Result<void> SetUiText(std::string_view key,
                                       std::string_view text);
  void SetTextDirection(bool right_to_left);
  void PutImage(ImageId id,
                int width,
                int height,
                int stride,
                const std::uint8_t* pixels);
  void DropImage(ImageId id);
  void SetSpaces(std::vector<Space> spaces, SpaceId active);
  void SetSpaceProfiles(std::vector<ProfileChoice> choices,
                        std::vector<SpaceProfile> spaces);
  void SetPresented(bool presented);
  void InsertTab(std::size_t index, Tab tab);
  [[nodiscard]] Result<void> UpsertFolder(Folder folder);
  void RequestFolderRename(SpaceId space, FolderId folder);
  [[nodiscard]] Result<void> RemoveFolder(FolderId id);
  [[nodiscard]] Result<void> OnFolderCommand(
      const FolderCommand& command) override;
  [[nodiscard]] std::optional<FolderVm> OnFolderRequested(
      FolderId id) const override;
  void UpdateTab(Tab tab);
  void MoveTab(TabId id, std::size_t to_index);
  void RemoveTab(TabId id);
  void SetActiveTab(TabId id);
  [[nodiscard]] Result<void> SetTabPageColor(TabId id, Color color);
  [[nodiscard]] Result<void> ToggleSidebar();
  void SetNav(NavState nav);
  [[nodiscard]] Result<void> SetLoadProgress(const LoadProgressUpdate& update);
  void SetActions(std::vector<Action> actions);
  void SetSuggestions(std::uint32_t request_id,
                      std::vector<Suggestion> suggestions);
  void ShowMenu(std::uint32_t request_id, MenuTree menu);
  void FocusAddress(bool select_all);
  void SetAddressText(std::string text, bool select_all);
  void ToggleDictation();
  void BeginDictation();
  void StopDictation();
  // Dictation into the Agent prompt from its microphone button. `text` and
  // the UTF-16 selection are the prompt as the panel shows it.
  void ToggleAgentDictation(bool start,
                            std::string_view text,
                            std::uint32_t selection_start,
                            std::uint32_t selection_end);
  [[nodiscard]] Result<void> SetDictation(std::uint32_t request,
                                          std::uint32_t state,
                                          std::uint32_t flags,
                                          std::string_view text,
                                          std::string_view error);
  [[nodiscard]] Result<void> SetAddressEdit(std::uint32_t request,
                                            std::uint64_t revision,
                                            std::string text,
                                            AddressSelection selection);
  void DismissAddress();
  [[nodiscard]] Result<void> FocusNative(Anchor target);
  [[nodiscard]] Result<void> ShowNotification(std::string_view text);
  [[nodiscard]] Result<void> SetSuggestionSnapshot(
      std::uint32_t request_id,
      std::uint64_t generation,
      std::vector<Suggestion> suggestions);
  void DismissMenu(std::uint32_t request_id);
  [[nodiscard]] Result<void> ShowWorkspaceEditor(SpaceId space);
  void SpaceDraftReady(std::uint64_t request, SpaceId space, bool succeeded);
  void DismissBoostEditor();
  [[nodiscard]] Result<void> ShowBoostEditor(BoostDraft value);
  [[nodiscard]] bool OnBoostEdited(BoostEdit kind,
                                   const BoostDraft& value) override;
  [[nodiscard]] Result<void> ShowTabIconEditor(TabId tab,
                                               std::string_view glyph);
  [[nodiscard]] Result<void> OnWorkspaceSubmitted(
      WorkspaceEditKind kind,
      std::string_view name,
      std::string_view glyph) override;
  void OnWorkspaceEditorDismissed() override;
  void OnSpaceCreationAccentChanged(std::uint32_t serial,
                                    Color accent) override;
  void OnSidebarSpaceCreationCanceled(std::uint32_t serial) override;
  void OnSpaceCreationThemeRequested(std::uint32_t serial) override;
  [[nodiscard]] Result<void> OnSidebarSpaceCreationSubmitted(
      std::uint32_t serial,
      std::string_view name,
      std::string_view glyph,
      bool has_profile_choice,
      ProfileId profile,
      std::string_view new_profile,
      std::string_view container) override;
  [[nodiscard]] Result<void> SetContainers(ProfileId profile,
                                           ContainerCatalog catalog);
  [[nodiscard]] Result<void> UpdateContainer(ProfileId profile,
                                             ContainerEdit edit,
                                             Container value,
                                             std::size_t index);
  void UpsertRuntimeContainer(ProfileId profile, Container value);
  [[nodiscard]] Result<void> SetTabContainer(TabId tab,
                                             ProfileId profile,
                                             std::string id);
  void SetDefaultContainer(SpaceId space, ProfileId profile, std::string id);
  void OnContainerCatalogRequested(ProfileId profile) override;
  bool OnContainerEdited(ContainerEdit edit,
                         ProfileId profile,
                         const Container& value,
                         std::size_t index) override;
  bool OnDefaultContainerChanged(SpaceId space,
                                 ProfileId profile,
                                 std::string_view id) override;
  void OnDefaultContainerRequested(SpaceId space) override;
  void OnDefaultContainerMarkersChanged(bool show) override;
  [[nodiscard]] Color OnTabContainerMarker(TabId tab) const override;
  [[nodiscard]] Result<void> OnWorkspaceProfileSubmitted(
      WorkspaceEditKind kind,
      std::string_view name,
      std::string_view glyph,
      ProfileId profile,
      std::string_view new_profile) override;
  [[nodiscard]] bool PreTranslateMessage(const void* native_message);

  [[nodiscard]] const Store& store() const { return store_; }
  [[nodiscard]] std::uint64_t render_count() const { return stats_.count(); }

  // ShellViewDelegate:
  bool OnTabSwitcherMoved(int delta) override;
  void OnTabSwitcherAccepted(std::size_t index) override;
  void OnTabSwitcherDismissed() override;
  void OnTabActivated(TabId tab) override;
  bool TryMiddleClickSleep(TabId tab) override;
  void OnTabClosed(TabId tab) override;
  [[nodiscard]] Result<void> ShowTabRenameEditor(TabId tab,
                                                 std::string_view title);
  bool OnTabRenameSubmitted(TabId tab, std::string_view title) override;
  void OnTabRenameRequested(TabId tab) override;
  void OnTabRenameInteractionChanged() override;
  [[nodiscard]] bool CanResetPinnedTabs() const noexcept override;
  void OnPinnedTabReset(TabId tab) override;
  [[nodiscard]] bool CanPromoteQuickWindow() const noexcept override;
  void OnQuickWindowPromoted() override;
  void OnQuickWindowNoticeDismissed(DownloadId download) override;
  [[nodiscard]] bool CanAnswerGlancePrompt() const noexcept override;
  void OnGlancePromptAnswered(GlanceIdentity identity, bool keep) override;
  void SetQuickWindowInfo(QuickWindowInfo info);
  void OnClearTabs() override;
  void OnTabMuteToggled(TabId tab) override;
  void OnTabDropped(TabId tab,
                    TabId previous,
                    TabId next,
                    TabDropSection section,
                    SpaceId displayed_space = {}) override;
  [[nodiscard]] std::uint32_t OnTabPreviewRequested(TabId tab) override;
  void OnTabPreviewDismissed(std::uint32_t request_id) override;
  void SetTabPreview(std::uint32_t request_id,
                     TabId tab,
                     const TabPreviewData& data);
  void OnNewTab() override;
  void OnUrlDropped(std::string_view url) override;
  void OnSpaceSelected(SpaceId space) override;
  [[nodiscard]] bool OnWorkspaceSwipe(WorkspaceSwipeInput input) override;
  void OnNavCommand(NavCommand command) override;
  void OnWindowCommand(WindowCommand command) override;
  void OnActionInvoked(ActionId action, Rect anchor) override;
  [[nodiscard]] bool CanMoveExtensionAction() const noexcept override;
  void OnExtensionActionMoved(ActionId action,
                              bool pinned,
                              std::size_t index) override;
  void OnMenuRequested(MenuKind kind,
                       std::uint64_t target,
                       Rect anchor) override;
  void OnMenuCommand(std::uint32_t request_id,
                     std::int32_t command_id) override;
  void OnPageMenuNavigation(std::uint32_t request_id,
                            NavCommand command) override;
  void OnMenuClosed(std::uint32_t request_id) override;
  void OnCommandBarRequested() override;
  void OnAddressPointerRequested() override;
  void OnAddressFocusChanged(bool focused) override;
  void OnCommandTextChanged(std::string_view text) override;
  void OnAddressEditChanged(std::string_view text,
                            AddressSelection selection) override;
  void OnCommandSelectionMoved(int delta) override;
  bool OnAddressKey(AddressKey key, Flags<AddressModifier> modifiers) override;
  [[nodiscard]] Result<void> SetSuggestionSelection(std::uint32_t request,
                                                    std::uint64_t generation,
                                                    std::size_t index);
  void OnCommandAccepted(Disposition disposition) override;
  [[nodiscard]] bool CanRemoveSuggestion() const noexcept override;
  bool OnSuggestionRemoved(std::uint32_t request,
                           std::uint64_t generation,
                           std::size_t index) override;
  void OnSuggestionChosen(std::size_t index, Disposition disposition) override;
  void OnCommandBarDismissed() override;
  void OnSidebarRevealChanged(bool revealed) override;
  void OnToolbarRevealChanged(bool revealed) override;
  void OnWindowTransparencyChanged(bool enabled) override;
  void OnSystemAccentChanged(Color color) override;
  void OnNativeTitleBarChanged(const NativeTitleBarMetrics& metrics) override;
  void OnSidebarToggled(SidebarToggle toggle) override;
  void OnSidebarResized(float width) override;
  void OnNextSpaceRequested() override;
  void OnAnchorsChanged(std::span<const Anchor> anchors) override;
  void OnFocusPageRequested() override;
  [[nodiscard]] bool OnUnhandledKey(const void* native_message) override;
  [[nodiscard]] const Image* OnImageRequested(ImageId image) const override;
  [[nodiscard]] std::optional<TabItemVm> OnTabRequested(
      TabId tab) const override;

 private:
  static void LogToHost(void* self, LogLevel level, std::string_view text);
  // Records a host-side mistake (unknown tab id...) without failing.
  void Check(const Result<void>& result, std::string_view what);
  void ScheduleRender();
  void RenderNow();
  [[nodiscard]] ShellLayout CurrentLayout() const;
  void ReportContentBounds(const ShellLayout& layout);
  // Tells the host which rounded area to leave transparent for the Agent
  // panel's backdrop; only when it changes.
  void ReportAgentSurface(const ShellLayout& layout);
  void Submit(std::optional<std::size_t> suggestion, Disposition disposition);
  void NotifyAddressState();
  void QueueNewTabAddressFocus();
  void CancelAddressQuery();
  void CloseAddress();
  // Tells the host which library section is on screen, if any.
  void NotifyLibraryVisibility();
  void InvalidateLibraryHistory();
  void PublishLibraryHistory();
  // Onboarding owns the window while it shows; other surfaces wait.
  [[nodiscard]] bool OnboardingActive() const noexcept {
    return store_.onboarding().open;
  }
  void GoToOnboardingStep(OnboardingStep step, int direction);
  void CommitOnboardingStep();
  void LeaveOnboardingColor(bool commit);
  void EnterOnboardingColor();
  void LandOnboarding(Element target, ImageId icon);
  void FinishOnboarding(OnboardingOutcome outcome);
  void CloseOnboarding();
  void RevealMediaLater(MediaId id);
  [[nodiscard]] bool IsAgentPage(TabId tab) const noexcept;
  void UpdateAgentPage();
  void OpenAgentPanel(bool focus_composer);
  void LeaveAgentPage();
  void ReportAgentSurface();
  void CloseAgentPanel();
  void SubmitAgentPrompt(std::string_view text);
  void StartAgent(std::string_view prompt);
  void RestoreAgentPrompt(std::string_view prompt, bool from_render = false);
  // Sends a command and records a refusal for the panel.
  bool SendAgentCommand(const KrAgentCommand& command);
  void ReportAgentChatBounds(const ShellLayout& layout);

  struct AnchorKey {
    AnchorKind kind;
    std::uint64_t id;
    friend bool operator==(const AnchorKey&, const AnchorKey&) = default;
  };
  struct AnchorKeyHash {
    std::size_t operator()(const AnchorKey& key) const noexcept;
  };
  struct CachedAnchor {
    Anchor value;
    bool seen = false;
  };

  bool recording_shortcut_ = false;
  BrowserPort browser_;
  std::uint32_t rendered_request_ = 0;
  std::uint64_t rendered_generation_ = 0;
  std::size_t rendered_suggestion_count_ = 0;
  int rendered_selection_ = 0;
  std::optional<std::pair<float, float>> last_metrics_;
  Store store_;
  std::unique_ptr<ContainerState> containers_;
  std::unique_ptr<ContainerInteraction> container_interaction_;
  [[nodiscard]] ProfileId ContainerProfile(SpaceId space) const;
  [[nodiscard]] bool ContainersSettingsAvailable() const;
  void BeginContainerCreateFollowUp(const Space& draft, ProfileId profile);
  void ReconcileContainerCreateFollowUp();
  void CancelContainerCreateFollowUp();
  [[nodiscard]] Result<void> BeginSidebarSpaceDraft(Space seed,
                                                    std::uint64_t interaction);
  [[nodiscard]] Result<void> CommitSidebarSpaceDraft(
      std::uint32_t serial,
      std::string_view name,
      std::string_view glyph,
      std::string_view container);
  void CancelPendingSpaceDraft() noexcept;
  struct PendingSpaceDraft {
    std::uint64_t request;
    std::optional<std::uint64_t> interaction;
  };
  std::optional<PendingSpaceDraft> pending_space_draft_;
  std::uint64_t next_space_draft_request_ = 0;
  SpaceId committed_space_draft_;
  void SetSpaceCreationContainerDraft(ProfileId profile, std::string_view id);
  [[nodiscard]] bool ShowContainerTabMenu(std::uint32_t request, Rect anchor);
  void ContainerMenuCommand(std::uint32_t request, std::int32_t command);
  void CloseContainerTabMenu(std::uint32_t request, bool activate);
  Presenter presenter_;
  RenderStats stats_;
  std::unique_ptr<ShellView> view_;

  std::optional<ShellLayout> last_layout_;
  std::optional<ContentBounds> last_content_bounds_;
  std::optional<std::pair<Rect, float>> last_agent_surface_;
  std::optional<std::pair<Color, Color>> last_background_;
  std::optional<Color> last_pane_outline_;
  std::array<Color, 5> last_glance_colors_{};
  bool last_transparent_chrome_ = false;
  WindowMaterialKind last_window_material_ = WindowMaterialKind::kSolid;
  Color last_window_material_tint_{};
  std::optional<WorkspaceTheme> last_window_theme_;
  SpaceId last_window_theme_space_;
  bool last_window_theme_dark_ = false;
  // Keep nodes between layout passes; clearing an unordered_map would free
  // and reallocate one node per anchor on every render.
  std::unordered_map<AnchorKey, CachedAnchor, AnchorKeyHash> anchors_;
  struct MenuAnchor {
    Rect bounds;
    MenuKind kind;
    std::uint64_t target;
    bool full_context_menu;
    TabId page_navigation_tab;
  };
  std::unordered_map<std::uint32_t, MenuAnchor> menu_anchors_;
  std::unordered_map<TabId, std::uint64_t> gesture_tab_renames_;
  std::unordered_map<TabId, std::uint64_t> menu_tab_renames_;
  std::uint64_t tab_rename_interaction_ = 0;
  std::uint32_t next_menu_request_ = 1;
  std::uint32_t dictation_request_ = 0, next_dictation_request_ = 0;
  std::uint32_t dictation_edit_request_ = 0;
  std::uint64_t dictation_edit_revision_ = 0;
  // UTF-16 length of the last recognised text, so each update's growth can
  // set the voice light's strength.
  std::uint32_t dictation_heard_ = 0;
  bool dictation_pending_focus_ = false;
  // The running dictation writes into the Agent prompt, not the search box.
  bool dictation_agent_ = false;
  std::string dictation_prefix_, dictation_suffix_;
  bool command_opens_new_tab_ = false;
  bool render_scheduled_ = false;
  void RequestTabSwitcherPage();
  std::vector<TabId> recent_tabs_;
  std::uint32_t next_tab_preview_request_ = 0;
  std::uint64_t sidebar_hover_serial_ = 0;
  std::uint64_t toolbar_hover_serial_ = 0;
  // Posted tasks hold a weak_ptr to this, so they do nothing once the Shell
  // is gone.
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  std::uint64_t native_focus_serial_ = 0;
  std::uint64_t address_tab_generation_ = 0;
  std::optional<LibrarySection> library_visible_;
  // Measured native Agent panel surfaces and the transcript bounds last sent.
  float agent_header_ = 0, agent_footer_ = 0;
  Rect agent_chat_;
};

}  // namespace kr
