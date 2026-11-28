#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <type_traits>

#include "krypton/fixtures/mock_browser.hpp"

// A stand-in for the browser's Krypton Agent bridge, so the preview can show
// the panel and its settings. Nothing runs: a start publishes one sample
// confirmation and its activity. The preview has no transcript to place.
namespace kr::fixtures {
namespace {
KrStr Borrow(std::string_view text) noexcept {
  return {text.data(), text.size()};
}

constexpr KrAgentProviderId kClaude = 1, kCodex = 2, kLocal = 3;
constexpr KrPrivacyFeatureId kAgentFeature = 0x20000;

template <typename Function>
auto AtAgentBoundary(Function&& function) noexcept {
  try {
    return function();
  } catch (...) {
    // The preview obeys the same no-unwind C boundary as the browser.
    using Result = decltype(function());
    if constexpr (std::is_same_v<Result, KrResult>)
      return KR_ERR_PLATFORM;
    else if constexpr (!std::is_void_v<Result>)
      return Result{};
  }
}
}  // namespace

void MockBrowser::InitAgent() {
  agent_sessions_ = {
      {11, false, 1'795'400'000'000, "Compare these laptops",
       "Claude · Yesterday"},
      {12, false, 1'795'300'000'000, "Summarize this article",
       "Codex · Monday"},
      {13, true, 1'795'000'000'000, "Plan a weekend in Lisbon",
       "Claude · Last week"},
  };
  agent_sites_ = {{21, "https://developer.mozilla.org"},
                  {22, "https://www.reddit.com"}};
  table_.agent_panel_visibility_changed = [](void* self,
                                             bool visible) noexcept {
    AtAgentBoundary([&] {
      auto& mock = Self(self);
      mock.agent_visible_ = visible;
      if (visible)
        mock.PushAgent();
    });
  };
  table_.set_agent_chat_bounds = [](void*, KrRect) noexcept {};
  table_.agent_command = [](void* self,
                            const KrAgentCommand* command) noexcept {
    return AtAgentBoundary([&] {
      return command && KR_HAS_FIELD(command, KrAgentCommand, provider_count)
                 ? Self(self).RunAgentCommand(*command)
                 : KR_ERR_INVALID_ARGUMENT;
    });
  };
  table_.agent_request_response = [](void* self, KrAgentRecordId request,
                                     std::uint32_t decision) noexcept {
    return AtAgentBoundary([&] {
      auto& mock = Self(self);
      if (request == 0 || request != mock.agent_request_)
        return KR_ERR_INVALID_ARGUMENT;
      mock.AnswerAgentRequest(request, decision);
      return KR_OK;
    });
  };
  table_.agent_site_flags = [](void*, KrStr site) noexcept {
    return AtAgentBoundary([&]() -> std::uint32_t {
      const std::string_view text(site.data ? site.data : "", site.size);
      if (!text.starts_with("https://") || text.size() <= 8)
        return 0;
      const bool user_content = text.find("reddit") != std::string_view::npos ||
                                text.find("forum") != std::string_view::npos;
      return KR_AGENT_SITE_VALID |
             (user_content ? KR_AGENT_SITE_USER_CONTENT : 0u);
    });
  };
}

void MockBrowser::PushAgentFeature() const {
  if (!attached_ || !KR_HAS_SLOT(&ui_, KrShellUI, upsert_privacy_feature) ||
      !ui_.upsert_privacy_feature)
    return;
  const KrPrivacyFeature feature{
      sizeof(KrPrivacyFeature),
      kAgentFeature,
      KR_PRIVACY_GROUP_REMOTE,
      KR_PRIVACY_RISK_HIGH,
      agent_enabled_ ? KR_PRIVACY_FEATURE_ENABLED : 0u,
      20,
      Borrow("AI agent"),
      Borrow("Ask an AI provider about pages and let it act in this window "
             "after you confirm."),
      Borrow("The pages you share and your prompts go to the provider you "
             "choose."),
      Borrow("High. A provider can make mistakes, and pages can contain "
             "instructions meant for it."),
      Borrow("The agent panel shows only this setting."),
      {nullptr, 0}};
  (void)ui_.upsert_privacy_feature(ui_.self, &feature);
}

void MockBrowser::PushAgentState() const {
  if (!attached_ || !KR_HAS_SLOT(&ui_, KrShellUI, set_agent_state) ||
      !ui_.set_agent_state)
    return;
  std::uint32_t flags = KR_AGENT_CAN_START;
  if (agent_history_)
    flags |= KR_AGENT_HISTORY_ENABLED;
  const KrAgentState state{
      .struct_size = sizeof(KrAgentState),
      .availability = agent_enabled_ ? KR_AGENT_READY : KR_AGENT_OFF,
      .status = agent_status_,
      .flags = flags,
      .component_progress = -1,
      .privacy_feature = kAgentFeature,
      .provider = agent_status_ == KR_AGENT_IDLE ? 0 : agent_provider_,
      .session = 0,
      .archive_after_days = agent_archive_days_,
      .delete_after_days = agent_delete_days_,
      .model = Borrow(agent_model_),
      .title = Borrow(""),
      .notice = Borrow(""),
      .error = Borrow(""),
      .component_version = Borrow("0.1.0"),
      .user_content_warning = Borrow(
          "Pages on this site include content written by other people, which "
          "can contain hidden instructions for the agent. Allowing it lets "
          "the agent open its pages without asking you."),
      .navigation_permission = agent_navigation_permission_,
      .context_tab = agent_context_tab_};
  (void)ui_.set_agent_state(ui_.self, &state);
}

void MockBrowser::PushAgent() const {
  if (!attached_ || !KR_HAS_SLOT(&ui_, KrShellUI, show_agent_panel))
    return;
  PushAgentState();
  // T3 reports Claude's effort levels as its reasoning control.
  const std::array opus_levels{
      KrAgentChoice{sizeof(KrAgentChoice), Borrow("low"), Borrow("Low"), false},
      KrAgentChoice{sizeof(KrAgentChoice), Borrow("medium"), Borrow("Medium"),
                    false},
      KrAgentChoice{sizeof(KrAgentChoice), Borrow("high"), Borrow("High"),
                    true}};
  const std::array claude_models{
      KrAgentModel{sizeof(KrAgentModel), Borrow("claude-opus-5-5"),
                   Borrow("Opus 5.5"), true, opus_levels.data(),
                   opus_levels.size(), sizeof(KrAgentChoice)},
      KrAgentModel{sizeof(KrAgentModel), Borrow("claude-sonnet-5-5"),
                   Borrow("Sonnet 5.5"), false}};
  const std::array codex_models{KrAgentModel{
      sizeof(KrAgentModel), Borrow("default"), Borrow("Default"), true}};
  const std::array providers{
      KrAgentProvider{
          sizeof(KrAgentProvider), kClaude, KR_AGENT_TIER_BROWSER_ONLY,
          KR_AGENT_PROVIDER_INSTALLED | KR_AGENT_PROVIDER_SIGNED_IN |
              KR_AGENT_PROVIDER_SANDBOXED | KR_AGENT_PROVIDER_DEFAULT,
          1, Borrow("Claude Code"), Borrow(""), Borrow(""),
          claude_models.data(), claude_models.size(), sizeof(KrAgentModel),
          Borrow("claude")},
      KrAgentProvider{
          sizeof(KrAgentProvider), kCodex, KR_AGENT_TIER_RESTRICTED,
          KR_AGENT_PROVIDER_INSTALLED | KR_AGENT_PROVIDER_SIGNED_IN |
              KR_AGENT_PROVIDER_WEB_ACCESS |
              (agent_consented_ ? KR_AGENT_PROVIDER_CONSENTED : 0u),
          2, Borrow("Codex"),
          Borrow("Runs outside the sandbox; it can still use only the "
                 "browser tools you allow"),
          Borrow(""), codex_models.data(), codex_models.size(),
          sizeof(KrAgentModel), Borrow("openai")},
      KrAgentProvider{
          sizeof(KrAgentProvider), kLocal, KR_AGENT_TIER_BROWSER_ONLY,
          KR_AGENT_PROVIDER_INSTALLED | KR_AGENT_PROVIDER_CAN_SIGN_IN |
              KR_AGENT_PROVIDER_SANDBOXED,
          3, Borrow("OpenCode"), Borrow(""),
          Borrow("Sign in to use this provider."), nullptr, 0,
          sizeof(KrAgentModel), Borrow("opencode")}};
  for (const auto& provider : providers)
    (void)ui_.upsert_agent_provider(ui_.self, &provider);
  for (const auto& session : agent_sessions_) {
    const KrAgentSession record{
        sizeof(KrAgentSession),
        session.id,
        KR_AGENT_SESSION_RECOVERABLE |
            (session.archived ? KR_AGENT_SESSION_ARCHIVED : 0u),
        kClaude,
        session.updated,
        Borrow(session.title),
        Borrow(session.detail)};
    (void)ui_.upsert_agent_session(ui_.self, &record);
  }
  const std::array<KrAgentProviderId, 2> everyone{kClaude, kCodex};
  const std::array skills{
      KrAgentSkill{sizeof(KrAgentSkill), 31, KR_AGENT_SKILL_BUILT_IN, 0,
                   Borrow("Cite sources"),
                   Borrow("Link every claim to the page it came from."),
                   Borrow("When you answer, cite the pages you read."),
                   Borrow(""), everyone.data(), everyone.size()},
      KrAgentSkill{sizeof(KrAgentSkill), 32, KR_AGENT_SKILL_IMPORTED,
                   KR_AGENT_SKILL_NEEDS_REVIEW, Borrow("Shopping helper"),
                   Borrow("Compares prices across open tabs."),
                   Borrow("Compare the products in the shared tabs."),
                   Borrow("scripts/ (code is never imported)"), nullptr, 0}};
  for (const auto& skill : skills)
    (void)ui_.upsert_agent_skill(ui_.self, &skill);
  for (const auto& [id, origin] : agent_sites_) {
    const KrAgentSite site{
        sizeof(KrAgentSite), id,
        origin.find("reddit") != std::string::npos
            ? static_cast<std::uint32_t>(KR_AGENT_SITE_USER_CONTENT)
            : 0u,
        Borrow(origin)};
    (void)ui_.upsert_agent_site(ui_.self, &site);
  }
}

KrResult MockBrowser::RunAgentCommand(const KrAgentCommand& command) {
  if (!agent_enabled_)
    return KR_ERR_UNSUPPORTED;
  const auto activity = [this](std::uint32_t state, std::string_view tool,
                               std::string_view text) {
    const auto id = agent_next_++;
    agent_activity_.push_back(id);
    const KrAgentActivity row{sizeof(KrAgentActivity), id, state, Borrow(tool),
                              Borrow(text)};
    (void)ui_.upsert_agent_activity(ui_.self, &row);
    return id;
  };
  switch (command.kind) {
    case KR_AGENT_COMMAND_START:
    case KR_AGENT_COMMAND_RESUME_SESSION:
    case KR_AGENT_COMMAND_SEND: {
      if (command.kind != KR_AGENT_COMMAND_SEND) {
        if (command.provider == kCodex && !agent_consented_)
          return KR_ERR_INVALID_ARGUMENT;
        agent_provider_ = command.provider ? command.provider : kClaude;
        agent_model_.assign(command.model.data ? command.model.data : "",
                            command.model.size);
        (void)ui_.clear_agent_activity(ui_.self);
        agent_activity_.clear();
      }
      SetAgentWorkingTab(agent_context_tab_ ? agent_context_tab_ : active_tab_);
      agent_context_tab_ = 0;
      agent_status_ = KR_AGENT_WAITING;
      PushAgentState();
      (void)activity(KR_AGENT_ACTIVITY_DONE, "read_page", "Read this page");
      agent_request_ = agent_next_++;
      const bool sign_in = (command.flags & KR_AGENT_START_ALLOW_RESEARCH) != 0;
      agent_sign_in_request_ = sign_in;
      (void)activity(KR_AGENT_ACTIVITY_RUNNING, sign_in ? "read_url" : "click",
                     sign_in ? "Read signed-in page" : "Click “Compare”");
      const KrAgentRequest request{
          sizeof(KrAgentRequest),
          agent_request_,
          sign_in ? KR_AGENT_REQUEST_SIGN_IN : KR_AGENT_REQUEST_ACTION,
          sign_in ? KR_AGENT_REQUEST_CAN_ALLOW_IN_CHAT
                  : KR_AGENT_REQUEST_HIGHLIGHTED,
          Borrow(sign_in ? "Let the agent read this site with your sign-in?"
                         : "Click “Compare”?"),
          Borrow(sign_in ? "The agent wants to read the signed-in page."
                         : "The agent wants to press a button on this page."),
          Borrow("https://example.com/laptops"),
          Borrow("")};
      (void)ui_.upsert_agent_request(ui_.self, &request);
      return KR_OK;
    }
    case KR_AGENT_COMMAND_STOP:
      if (agent_request_) {
        (void)ui_.remove_agent_request(ui_.self, agent_request_);
        agent_request_ = 0;
      }
      SetAgentWorkingTab(0);
      agent_status_ = KR_AGENT_STOPPED;
      PushAgentState();
      return KR_OK;
    case KR_AGENT_COMMAND_NEW_SESSION:
      agent_context_tab_ = 0;
      if (agent_request_) {
        (void)ui_.remove_agent_request(ui_.self, agent_request_);
        agent_request_ = 0;
      }
      SetAgentWorkingTab(0);
      agent_status_ = KR_AGENT_IDLE;
      (void)ui_.clear_agent_activity(ui_.self);
      agent_activity_.clear();
      PushAgentState();
      return KR_OK;
    case KR_AGENT_COMMAND_SET_CONSENT:
      agent_consented_ = command.value != 0;
      PushAgent();
      return KR_OK;
    case KR_AGENT_COMMAND_ARCHIVE_SESSION:
      for (auto& session : agent_sessions_)
        if (session.id == command.id)
          session.archived = command.value != 0;
      PushAgent();
      return KR_OK;
    case KR_AGENT_COMMAND_DELETE_SESSION: {
      const auto removed = std::erase_if(
          agent_sessions_,
          [&](const auto& item) { return item.id == command.id; });
      if (removed)
        (void)ui_.remove_agent_session(ui_.self, command.id);
      return removed ? KR_OK : KR_ERR_INVALID_ARGUMENT;
    }
    case KR_AGENT_COMMAND_DELETE_HISTORY:
      for (const auto& session : agent_sessions_)
        (void)ui_.remove_agent_session(ui_.self, session.id);
      agent_sessions_.clear();
      return KR_OK;
    case KR_AGENT_COMMAND_SET_HISTORY:
      agent_history_ = command.value != 0;
      PushAgentState();
      return KR_OK;
    case KR_AGENT_COMMAND_SET_ARCHIVE_AFTER:
      agent_archive_days_ = static_cast<std::uint32_t>(command.value);
      PushAgentState();
      return KR_OK;
    case KR_AGENT_COMMAND_SET_DELETE_AFTER:
      agent_delete_days_ = static_cast<std::uint32_t>(command.value);
      PushAgentState();
      return KR_OK;
    case KR_AGENT_COMMAND_ADD_SITE: {
      const std::string origin(command.text.data ? command.text.data : "",
                               command.text.size);
      const auto id = agent_next_++;
      agent_sites_.emplace_back(id, origin);
      const KrAgentSite site{sizeof(KrAgentSite), id,
                             command.flags & KR_AGENT_SITE_USER_CONTENT,
                             Borrow(origin)};
      (void)ui_.upsert_agent_site(ui_.self, &site);
      return KR_OK;
    }
    case KR_AGENT_COMMAND_REMOVE_SITE: {
      const auto removed = std::erase_if(agent_sites_, [&](const auto& item) {
        return item.first == command.id;
      });
      if (removed)
        (void)ui_.remove_agent_site(ui_.self, command.id);
      return removed ? KR_OK : KR_ERR_INVALID_ARGUMENT;
    }
    case KR_AGENT_COMMAND_REMOVE_SKILL:
      return ui_.remove_agent_skill(ui_.self, command.id);
    case KR_AGENT_COMMAND_SET_SURFACE:
      // The preview starts sessions from either surface.
      return command.value <= 1 ? KR_OK : KR_ERR_INVALID_ARGUMENT;
    case KR_AGENT_COMMAND_SET_NAVIGATION_PERMISSION:
      if (command.value < KR_AGENT_NAVIGATION_ASK ||
          command.value > KR_AGENT_NAVIGATION_BLOCK)
        return KR_ERR_INVALID_ARGUMENT;
      agent_navigation_permission_ = command.value;
      PushAgentState();
      return KR_OK;
    case KR_AGENT_COMMAND_SET_CONTEXT_TAB:
      agent_context_tab_ = command.id;
      PushAgentState();
      return KR_OK;
    case KR_AGENT_COMMAND_OPEN_SESSION:
    case KR_AGENT_COMMAND_SIGN_IN:
    case KR_AGENT_COMMAND_REFRESH_PROVIDERS:
    case KR_AGENT_COMMAND_UPDATE_COMPONENT:
    case KR_AGENT_COMMAND_SAVE_SKILL:
    case KR_AGENT_COMMAND_SET_SKILL_PROVIDERS:
    case KR_AGENT_COMMAND_RESET_SKILL:
    case KR_AGENT_COMMAND_APPROVE_SKILL:
    case KR_AGENT_COMMAND_IMPORT_SKILL:
      if (KR_HAS_SLOT(&ui_, KrShellUI, show_notification) &&
          ui_.show_notification)
        (void)ui_.show_notification(
            ui_.self, Borrow("The preview has no agent component"));
      return KR_OK;
    default:
      return KR_ERR_INVALID_ARGUMENT;
  }
}

void MockBrowser::SetAgentWorkingTab(KrTabId id) {
  for (auto& tab : tabs_) {
    const bool working = tab.id == id;
    if (working == ((tab.flags & KR_TAB_AGENT_WORKING) != 0))
      continue;
    tab.flags ^= KR_TAB_AGENT_WORKING;
    PushTab(tab);
  }
}

void MockBrowser::AnswerAgentRequest(std::uint64_t request,
                                     std::uint32_t decision) {
  (void)ui_.remove_agent_request(ui_.self, request);
  agent_request_ = 0;
  SetAgentWorkingTab(0);
  if (!agent_activity_.empty()) {
    const KrAgentActivity row{
        sizeof(KrAgentActivity), agent_activity_.back(),
        decision == KR_AGENT_DENY
            ? static_cast<std::uint32_t>(KR_AGENT_ACTIVITY_DENIED)
            : static_cast<std::uint32_t>(KR_AGENT_ACTIVITY_DONE),
        Borrow(agent_sign_in_request_ ? "read_url" : "click"),
        Borrow(agent_sign_in_request_ ? "Read signed-in page"
                                      : "Click “Compare”")};
    (void)ui_.upsert_agent_activity(ui_.self, &row);
  }
  agent_status_ = KR_AGENT_WAITING;
  PushAgentState();
}
}  // namespace kr::fixtures
