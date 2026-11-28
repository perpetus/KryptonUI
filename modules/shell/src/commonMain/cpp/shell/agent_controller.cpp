#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "krypton/ui/model/address.hpp"
#include "krypton/ui/shell/shell.hpp"

namespace kr {
namespace {
KrStr ToKr(std::string_view text) noexcept {
  return {text.data(), text.size()};
}

KrAgentCommand Command(std::uint32_t kind) noexcept {
  KrAgentCommand command{};
  command.struct_size = sizeof(command);
  command.kind = kind;
  return command;
}

std::uint32_t StartFlags(Flags<AgentPermission> permissions) noexcept {
  std::uint32_t flags = 0;
  if (permissions.Has(AgentPermission::kActions))
    flags |= KR_AGENT_START_ALLOW_ACTIONS;
  if (permissions.Has(AgentPermission::kResearch))
    flags |= KR_AGENT_START_ALLOW_RESEARCH;
  if (permissions.Has(AgentPermission::kTabList))
    flags |= KR_AGENT_START_ALLOW_TAB_LIST;
  if (permissions.Has(AgentPermission::kOrganize))
    flags |= KR_AGENT_START_ALLOW_ORGANIZE;
  if (permissions.Has(AgentPermission::kHistory))
    flags |= KR_AGENT_START_ALLOW_HISTORY;
  return flags;
}
}  // namespace

// ------------------------------------------------------------------ state in

Result<void> Shell::SetAgentState(AgentHostState value) {
  auto& agent = store_.EditAgent();
  if (value.availability != AgentAvailability::kReady) {
    agent.panel.consent_pending = false;
    agent.panel.pending_prompt.clear();
  }
  agent.host = std::move(value);
  ScheduleRender();
  return {};
}

Result<void> Shell::UpsertAgentProvider(AgentProvider value) {
  auto result = store_.EditAgent().UpsertProvider(std::move(value));
  ScheduleRender();
  return result;
}

Result<void> Shell::RemoveAgentProvider(AgentProviderId id) {
  auto& agent = store_.EditAgent();
  if (agent.panel.provider == id) {
    agent.panel.provider = {};
    agent.panel.consent_pending = false;
    agent.panel.pending_prompt.clear();
  }
  auto result = agent.RemoveProvider(id);
  ScheduleRender();
  return result;
}

Result<void> Shell::UpsertAgentRequest(AgentRequest value) {
  auto result = store_.EditAgent().UpsertRequest(std::move(value));
  ScheduleRender();
  return result;
}

Result<void> Shell::RemoveAgentRequest(AgentRequestId id) {
  auto result = store_.EditAgent().RemoveRequest(id);
  ScheduleRender();
  return result;
}

Result<void> Shell::UpsertAgentActivity(AgentActivity value) {
  auto result = store_.EditAgent().UpsertActivity(std::move(value));
  ScheduleRender();
  return result;
}

Result<void> Shell::ClearAgentActivity() {
  store_.EditAgent().activity.clear();
  ScheduleRender();
  return {};
}

Result<void> Shell::UpsertAgentSession(AgentSession value) {
  auto result = store_.EditAgent().UpsertSession(std::move(value));
  ScheduleRender();
  return result;
}

Result<void> Shell::RemoveAgentSession(AgentSessionId id) {
  auto result = store_.EditAgent().RemoveSession(id);
  ScheduleRender();
  return result;
}

Result<void> Shell::UpsertAgentSkill(AgentSkill value) {
  auto result = store_.EditAgent().UpsertSkill(std::move(value));
  ScheduleRender();
  return result;
}

Result<void> Shell::RemoveAgentSkill(AgentSkillId id) {
  auto result = store_.EditAgent().RemoveSkill(id);
  ScheduleRender();
  return result;
}

Result<void> Shell::UpsertAgentSite(AgentSite value) {
  auto result = store_.EditAgent().UpsertSite(std::move(value));
  ScheduleRender();
  return result;
}

Result<void> Shell::RemoveAgentSite(AgentSiteId id) {
  auto result = store_.EditAgent().RemoveSite(id);
  ScheduleRender();
  return result;
}

Result<void> Shell::ShowAgentPanel(bool visible, bool focus_composer) {
  if (!store_.agent().supported)
    return Fail(ErrorCode::kUnsupported, "The host has no agent panel");
  if (OnboardingActive())
    return Fail(ErrorCode::kInvalidArgument, "Onboarding is showing");
  if (visible)
    OpenAgentPanel(focus_composer);
  else
    CloseAgentPanel();
  return {};
}

// ------------------------------------------------------------- panel state

bool Shell::IsAgentPage(TabId tab) const noexcept {
  const auto* record = store_.FindTab(tab);
  return record && record->url == "about:blank#krypton-agent" &&
         store_.appearance_prefs().flags.Has(
             AppearanceFlag::kAgentChatAvailable);
}

void Shell::UpdateAgentPage() {
  if (IsAgentPage(store_.active_tab())) {
    OpenAgentPanel(false);
  } else {
    LeaveAgentPage();
  }
}

void Shell::OpenAgentPanel(bool focus_composer) {
  if (!store_.agent().supported || OnboardingActive())
    return;
  const bool page = IsAgentPage(store_.active_tab());
  auto& agent = store_.EditAgent();
  const bool was_open = agent.panel.open;
  const bool was_page = was_open && agent.panel.page;
  agent.panel.open = true;
  agent.panel.page = page;
  if (page && !was_page)
    agent.panel.history = false;
  if (focus_composer)
    ++agent.panel.focus_serial;
  if (!was_open)
    browser_.AgentPanelVisibilityChanged(true);
  if (!was_open || page || was_page)
    ReportAgentSurface();
  ScheduleRender();
}

void Shell::LeaveAgentPage() {
  const auto& agent = store_.agent();
  if (!agent.panel.open || !agent.panel.page)
    return;
  // A session in progress, or a shown transcript, docks beside the page that
  // became active. The empty New Tab chat closes.
  if (!agent.Live() && !agent.host.flags.Has(AgentStateFlag::kTranscript)) {
    CloseAgentPanel();
    return;
  }
  store_.EditAgent().panel.page = false;
  ReportAgentSurface();
  ScheduleRender();
}

void Shell::ReportAgentSurface() {
  auto command = Command(KR_AGENT_COMMAND_SET_SURFACE);
  command.value = store_.agent().panel.page ? 1 : 0;
  // Informational: a host without the command keeps its active-tab rules, so
  // its refusal is not a failed user command.
  (void)browser_.AgentCommand(command);
}

void Shell::CloseAgentPanel() {
  if (!store_.agent().panel.open)
    return;
  if (dictation_agent_)
    StopDictation();
  auto& panel = store_.EditAgent().panel;
  panel.open = false;
  panel.page = false;
  panel.history = false;
  panel.consent_pending = false;
  panel.pending_prompt.clear();
  panel.command_failed = false;
  // Detach before the host learns the panel closed, so it never places the
  // transcript over the page that grows back.
  if (!agent_chat_.empty()) {
    agent_chat_ = {};
    browser_.SetAgentChatBounds({});
  }
  browser_.AgentPanelVisibilityChanged(false);
  ScheduleRender();
}

void Shell::ReportAgentChatBounds(const ShellLayout& layout) {
  const auto& agent = store_.agent();
  Rect bounds;
  if (agent.supported && agent.panel.open && !agent.panel.history &&
      agent.host.availability == AgentAvailability::kReady &&
      agent.host.flags.Has(AgentStateFlag::kTranscript))
    bounds =
        SplitAgentPanel(layout.agent_panel, agent_header_, agent_footer_, true)
            .transcript;
  if (bounds == agent_chat_)
    return;
  // Cache before calling the host; its placement can reenter.
  agent_chat_ = bounds;
  browser_.SetAgentChatBounds(bounds);
}

void Shell::OnAgentPanelMeasured(float header, float footer) {
  if (header == agent_header_ && footer == agent_footer_)
    return;
  agent_header_ = header;
  agent_footer_ = footer;
  ScheduleRender();
}

Flags<AgentSiteFlag> Shell::OnAgentSiteQuery(std::string_view site) const {
  return store_.agent().supported ? browser_.AgentSiteFlags(site)
                                  : Flags<AgentSiteFlag>{};
}

// --------------------------------------------------------------- intents out

bool Shell::SendAgentCommand(const KrAgentCommand& command) {
  const auto sent = browser_.AgentCommand(command);
  if (store_.agent().panel.command_failed != !sent) {
    store_.EditAgent().panel.command_failed = !sent;
    ScheduleRender();
  }
  if (!sent)
    Check(sent, "agent_command");
  return sent.has_value();
}

void Shell::RestoreAgentPrompt(std::string_view prompt, bool from_render) {
  auto& panel = store_.EditAgent().panel;
  panel.draft = prompt;
  panel.draft_from_render = from_render;
  panel.draft_caret = AddressTextLength(prompt).value_or(0);
  ++panel.draft_serial;
  ScheduleRender();
}

Result<void> Shell::SuggestAgentPrompt(std::string_view text) {
  const auto& agent = store_.agent();
  const auto length = AddressTextLength(text);
  if (!length || *length == 0 || *length > kAgentMaxPromptChars) {
    return Fail(ErrorCode::kInvalidArgument, "Invalid render suggestion");
  }
  if (agent.panel.open && !agent.panel.history && !agent.panel.listening &&
      !agent.panel.consent_pending && agent.Live() && !agent.Busy()) {
    RestoreAgentPrompt(text, true);
  }
  return {};
}

void Shell::StartAgent(std::string_view prompt) {
  const auto& agent = store_.agent();
  const auto* provider = agent.SelectedProvider();
  if (!provider || !provider->Usable())
    return;
  // The host can publish synchronously; keep the command's strings our own.
  const std::string model(agent.SelectedModel());
  const std::string text(prompt);
  const std::string reasoning(agent.panel.reasoning);
  store_.EditAgent().panel.turn_model.clear();
  auto command = Command(KR_AGENT_COMMAND_START);
  command.provider = provider->id.value;
  command.model = ToKr(model);
  command.reasoning = ToKr(reasoning);
  command.text = ToKr(text);
  command.flags = StartFlags(agent.panel.permissions);
  if (!SendAgentCommand(command))
    RestoreAgentPrompt(text);
}

void Shell::SubmitAgentPrompt(std::string_view text) {
  const auto& agent = store_.agent();
  // T3 takes at most kAgentMaxPromptChars per turn; the panel enforces the
  // same length, so a longer prompt here is not the user's.
  const auto length = AddressTextLength(text);
  if (text.empty() || !length || *length > kAgentMaxPromptChars ||
      agent.host.availability != AgentAvailability::kReady || agent.Busy())
    return;
  if (agent.Live()) {
    auto command = Command(KR_AGENT_COMMAND_SEND);
    const std::string message(text);
    const std::string model(agent.SelectedModel());
    const std::string reasoning(agent.panel.reasoning);
    if (const auto* provider = agent.SelectedProvider())
      command.provider = provider->id.value;
    command.text = ToKr(message);
    command.model = ToKr(model);
    command.reasoning = ToKr(reasoning);
    if (!SendAgentCommand(command))
      RestoreAgentPrompt(message);
    return;
  }
  const auto* provider = agent.SelectedProvider();
  if (!provider || !provider->Usable())
    return;
  if (provider->NeedsConsent()) {
    auto& panel = store_.EditAgent().panel;
    panel.consent_pending = true;
    panel.pending_prompt = text;
    ScheduleRender();
    return;
  }
  StartAgent(text);
}

void Shell::OnAgentAction(const AgentAction& action) {
  if (!store_.agent().supported)
    return;
  const auto& agent = store_.agent();
  std::uint32_t kind = 0;
  auto command = Command(0);
  std::vector<KrAgentProviderId> providers;
  const auto attach_providers = [&] {
    providers.reserve(action.providers.size());
    for (const auto provider : action.providers)
      providers.push_back(provider.value);
    command.providers = providers.data();
    command.provider_count = providers.size();
  };
  switch (action.kind) {
    case AgentActionKind::kTogglePanel:
      if (agent.panel.open)
        CloseAgentPanel();
      else
        OpenAgentPanel(true);
      return;
    case AgentActionKind::kClosePanel:
      if (agent.panel.page && IsAgentPage(store_.active_tab())) {
        OnTabClosed(store_.active_tab());
      }
      CloseAgentPanel();
      return;
    case AgentActionKind::kSelectProvider: {
      if (agent.Live() || !agent.FindProvider(AgentProviderId{action.id}))
        return;
      auto& panel = store_.EditAgent().panel;
      panel.provider = AgentProviderId{action.id};
      panel.model.clear();
      panel.reasoning.clear();
      panel.consent_pending = false;
      panel.pending_prompt.clear();
      ScheduleRender();
      return;
    }
    case AgentActionKind::kSelectModel: {
      // Like T3, a session keeps its provider but can change model between
      // turns; the next message carries the choice.
      const auto* provider = agent.SelectedProvider();
      if (agent.Busy() ||
          (agent.Live() &&
           (!provider ||
            std::ranges::find(provider->models, action.text, &AgentModel::id) ==
                provider->models.end())))
        return;
      auto& panel = store_.EditAgent().panel;
      if (panel.model != action.text && agent.SelectedModel() != action.text)
        panel.reasoning.clear();
      (agent.Live() ? panel.turn_model : panel.model) = action.text;
      ScheduleRender();
      return;
    }
    case AgentActionKind::kSelectReasoning: {
      // A level of the selected model; it applies from the next turn on.
      const auto* provider = agent.SelectedProvider();
      const auto selected = agent.SelectedModel();
      const auto model = provider ? std::ranges::find(provider->models,
                                                      selected, &AgentModel::id)
                                  : std::vector<AgentModel>::const_iterator{};
      if (agent.Busy() || !provider || model == provider->models.end() ||
          std::ranges::find(model->reasoning, action.text, &AgentChoice::id) ==
              model->reasoning.end())
        return;
      store_.EditAgent().panel.reasoning = action.text;
      ScheduleRender();
      return;
    }
    case AgentActionKind::kSetPermissions:
      store_.EditAgent().panel.permissions =
          Flags<AgentPermission>::FromBits(action.value) &
          (AgentPermission::kActions | AgentPermission::kResearch |
           AgentPermission::kTabList | AgentPermission::kOrganize |
           AgentPermission::kHistory);
      ScheduleRender();
      return;
    case AgentActionKind::kShowHistory:
      store_.EditAgent().panel.history = action.value != 0;
      ScheduleRender();
      return;
    case AgentActionKind::kShowArchived:
      store_.EditAgent().panel.archived = action.value != 0;
      ScheduleRender();
      return;
    case AgentActionKind::kSubmit:
      if (dictation_agent_)
        StopDictation();
      SubmitAgentPrompt(action.text);
      return;
    case AgentActionKind::kDictate:
      ToggleAgentDictation(action.value == 1, action.text,
                           static_cast<std::uint32_t>(action.id >> 32),
                           static_cast<std::uint32_t>(action.id));
      return;
    case AgentActionKind::kConsent: {
      if (!agent.panel.consent_pending)
        return;
      auto& panel = store_.EditAgent().panel;
      panel.consent_pending = false;
      const auto prompt = std::exchange(panel.pending_prompt, {});
      ScheduleRender();
      const auto* provider = agent.SelectedProvider();
      if (action.value == 0 || !provider)
        return;
      command = Command(KR_AGENT_COMMAND_SET_CONSENT);
      command.provider = provider->id.value;
      command.value = 1;
      if (SendAgentCommand(command))
        StartAgent(prompt);
      return;
    }
    case AgentActionKind::kRequestDecision:
      if (action.value > std::to_underlying(AgentDecision::kAllowSiteInChat))
        return;
      Check(browser_.AgentRequestResponse(
                AgentRequestId{action.id},
                static_cast<AgentDecision>(action.value)),
            "agent_request_response");
      return;
    case AgentActionKind::kOpenSettings:
      Check(ShowSettings(SettingsSection::kPrivacy), "agent settings");
      return;
    case AgentActionKind::kResumeSession: {
      const auto* provider = agent.SelectedProvider();
      const std::string model(agent.SelectedModel());
      const std::string reasoning(agent.panel.reasoning);
      store_.EditAgent().panel.turn_model.clear();
      command = Command(KR_AGENT_COMMAND_RESUME_SESSION);
      command.id = action.id;
      command.provider = provider ? provider->id.value : 0;
      command.model = ToKr(model);
      command.reasoning = ToKr(reasoning);
      command.flags = StartFlags(agent.panel.permissions);
      store_.EditAgent().panel.history = false;
      ScheduleRender();
      (void)SendAgentCommand(command);
      return;
    }
    case AgentActionKind::kSetHistory:
      command = Command(KR_AGENT_COMMAND_SET_HISTORY);
      command.value = action.value == 1 ? 1 : 0;
      if (SendAgentCommand(command) && action.value == 2)
        (void)SendAgentCommand(Command(KR_AGENT_COMMAND_DELETE_HISTORY));
      return;
    case AgentActionKind::kStop:
      kind = KR_AGENT_COMMAND_STOP;
      break;
    case AgentActionKind::kNewSession: {
      auto& panel = store_.EditAgent().panel;
      panel.history = false;
      panel.consent_pending = false;
      panel.pending_prompt.clear();
      panel.turn_model.clear();
      ++panel.focus_serial;
      ScheduleRender();
      kind = KR_AGENT_COMMAND_NEW_SESSION;
      break;
    }
    case AgentActionKind::kSignIn:
      kind = KR_AGENT_COMMAND_SIGN_IN;
      command.provider = action.id;
      break;
    case AgentActionKind::kOpenSession:
      store_.EditAgent().panel.history = false;
      store_.EditAgent().panel.turn_model.clear();
      ScheduleRender();
      kind = KR_AGENT_COMMAND_OPEN_SESSION;
      command.id = action.id;
      break;
    case AgentActionKind::kArchiveSession:
      kind = KR_AGENT_COMMAND_ARCHIVE_SESSION;
      command.id = action.id;
      command.value = action.value != 0;
      break;
    case AgentActionKind::kDeleteSession:
      kind = KR_AGENT_COMMAND_DELETE_SESSION;
      command.id = action.id;
      break;
    case AgentActionKind::kSetArchiveAfter:
      kind = KR_AGENT_COMMAND_SET_ARCHIVE_AFTER;
      command.value = action.value;
      break;
    case AgentActionKind::kSetDeleteAfter:
      kind = KR_AGENT_COMMAND_SET_DELETE_AFTER;
      command.value = action.value;
      break;
    case AgentActionKind::kSetNavigationPermission:
      kind = KR_AGENT_COMMAND_SET_NAVIGATION_PERMISSION;
      command.value = action.value;
      break;
    case AgentActionKind::kSetContextTab:
      kind = KR_AGENT_COMMAND_SET_CONTEXT_TAB;
      command.id = action.id;
      break;
    case AgentActionKind::kDeleteHistory:
      kind = KR_AGENT_COMMAND_DELETE_HISTORY;
      break;
    case AgentActionKind::kUpdateComponent:
      kind = KR_AGENT_COMMAND_UPDATE_COMPONENT;
      break;
    case AgentActionKind::kRefreshProviders:
      kind = KR_AGENT_COMMAND_REFRESH_PROVIDERS;
      break;
    case AgentActionKind::kSaveSkill:
      kind = KR_AGENT_COMMAND_SAVE_SKILL;
      command.id = action.id;
      command.name = ToKr(action.name);
      command.description = ToKr(action.description);
      command.text = ToKr(action.text);
      attach_providers();
      break;
    case AgentActionKind::kSetSkillProviders:
      kind = KR_AGENT_COMMAND_SET_SKILL_PROVIDERS;
      command.id = action.id;
      attach_providers();
      break;
    case AgentActionKind::kResetSkill:
      kind = KR_AGENT_COMMAND_RESET_SKILL;
      command.id = action.id;
      break;
    case AgentActionKind::kRemoveSkill:
      kind = KR_AGENT_COMMAND_REMOVE_SKILL;
      command.id = action.id;
      break;
    case AgentActionKind::kApproveSkill:
      kind = KR_AGENT_COMMAND_APPROVE_SKILL;
      command.id = action.id;
      break;
    case AgentActionKind::kImportSkill:
      kind = KR_AGENT_COMMAND_IMPORT_SKILL;
      command.value = action.value != 0;
      break;
    case AgentActionKind::kAddSite:
      if (action.text.empty())
        return;
      kind = KR_AGENT_COMMAND_ADD_SITE;
      command.text = ToKr(action.text);
      command.flags = action.value != 0 ? KR_AGENT_SITE_USER_CONTENT : 0;
      break;
    case AgentActionKind::kRemoveSite:
      kind = KR_AGENT_COMMAND_REMOVE_SITE;
      command.id = action.id;
      break;
  }
  command.kind = kind;
  (void)SendAgentCommand(command);
}
}  // namespace kr
