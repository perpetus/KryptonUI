#include "agent_abi.hpp"

#include <cstddef>
#include <exception>
#include <string>
#include <string_view>
#include <utility>

#include "krypton/ui/core/log.hpp"
#include "krypton/ui/shell/shell.hpp"
#include "payload_array.hpp"

namespace kr::abi {
namespace {
// Upper bounds keep a malformed record from exhausting memory; every value
// below is far above what the panel displays.
constexpr std::size_t kNameLimit = 512;
constexpr std::size_t kTextLimit = 16 * 1024;
constexpr std::size_t kLongTextLimit = 256 * 1024;
constexpr std::size_t kListLimit = 512;

template <typename Function>
KrResult Call(std::string_view name, Function&& function) noexcept {
  try {
    const auto result = function();
    if (result)
      return KR_OK;
    Log(LogLevel::kWarning, "{}: {}", name, result.error().message);
    return result.error().code == ErrorCode::kUnsupported
               ? KR_ERR_UNSUPPORTED
               : KR_ERR_INVALID_ARGUMENT;
  } catch (const std::exception& error) {
    Log(LogLevel::kError, "{}: {}", name, error.what());
  } catch (...) {
    Log(LogLevel::kError, "{} failed", name);
  }
  return KR_ERR_PLATFORM;
}
Shell& From(void* self) {
  return *static_cast<Shell*>(self);
}
bool Valid(KrStr value, std::size_t limit) noexcept {
  return (value.data || value.size == 0) && value.size <= limit;
}
std::string Copy(KrStr value) {
  return value.data ? std::string(value.data, value.size) : std::string{};
}
Result<void> Invalid(std::string_view what) {
  return Fail(ErrorCode::kInvalidArgument, std::string(what));
}
}  // namespace

void FillAgentUi(KrShellUI& ui) noexcept {
  ui.set_agent_state = [](void* self, const KrAgentState* value) noexcept {
    return Call("set_agent_state", [&]() -> Result<void> {
      if (!value || !KR_HAS_FIELD(value, KrAgentState, user_content_warning) ||
          value->availability > KR_AGENT_UNAVAILABLE ||
          value->status > KR_AGENT_FAILED || value->component_progress < -1 ||
          value->component_progress > 100 || !Valid(value->model, kNameLimit) ||
          !Valid(value->title, kNameLimit) ||
          !Valid(value->notice, kTextLimit) ||
          !Valid(value->error, kTextLimit) ||
          !Valid(value->component_version, kNameLimit) ||
          !Valid(value->user_content_warning, kTextLimit))
        return Invalid("Incomplete agent state");
      return From(self).SetAgentState(
          {static_cast<AgentAvailability>(value->availability),
           static_cast<AgentStatus>(value->status),
           Flags<AgentStateFlag>::FromBits(value->flags),
           value->component_progress, PrivacyFeatureId{value->privacy_feature},
           AgentProviderId{value->provider}, AgentSessionId{value->session},
           value->archive_after_days, value->delete_after_days,
           Copy(value->model), Copy(value->title), Copy(value->notice),
           Copy(value->error), Copy(value->component_version),
           Copy(value->user_content_warning),
           KR_HAS_FIELD(value, KrAgentState, navigation_permission) &&
                   value->navigation_permission <= KR_AGENT_NAVIGATION_BLOCK
               ? static_cast<AgentNavigationPermission>(
                     value->navigation_permission)
               : AgentNavigationPermission::kUnavailable,
           KR_HAS_FIELD(value, KrAgentState, context_tab),
           TabId{KR_HAS_FIELD(value, KrAgentState, context_tab)
                     ? value->context_tab
                     : 0}});
    });
  };
  ui.upsert_agent_provider = [](void* self,
                                const KrAgentProvider* value) noexcept {
    return Call("upsert_agent_provider", [&]() -> Result<void> {
      if (!value || !KR_HAS_FIELD(value, KrAgentProvider, model_size) ||
          value->tier > KR_AGENT_TIER_RESTRICTED ||
          !Valid(value->name, kNameLimit) ||
          !Valid(value->detail, kTextLimit) ||
          !Valid(value->status, kTextLimit) || value->model_count > kListLimit)
        return Invalid("Incomplete agent provider");
      // The mark is an appended field; older hosts send none.
      const bool has_icon = KR_HAS_FIELD(value, KrAgentProvider, icon);
      if (has_icon && !Valid(value->icon, kNameLimit))
        return Invalid("Invalid agent provider icon");
      const auto models = PayloadArray<KrAgentModel>::Read(
          value->models, value->model_count, value->model_size,
          offsetof(KrAgentModel, is_default) + sizeof(bool));
      if (!models)
        return std::unexpected(models.error());
      AgentProvider provider{AgentProviderId{value->id},
                             static_cast<AgentProviderTier>(value->tier),
                             Flags<AgentProviderFlag>::FromBits(value->flags),
                             value->order,
                             Copy(value->name),
                             Copy(value->detail),
                             Copy(value->status),
                             {},
                             has_icon ? Copy(value->icon) : std::string()};
      provider.models.reserve(models->size());
      for (std::size_t index = 0; index < models->size(); ++index) {
        const auto model = (*models)[index];
        if (!Valid(model.id, kNameLimit) || model.id.size == 0 ||
            !Valid(model.name, kNameLimit))
          return Invalid("Invalid agent model");
        AgentModel entry{
            Copy(model.id), Copy(model.name), model.is_default, {}};
        const auto levels = PayloadArray<KrAgentChoice>::Read(
            model.reasoning, model.reasoning_count, model.reasoning_size,
            offsetof(KrAgentChoice, is_default) + sizeof(bool));
        if (!levels)
          return std::unexpected(levels.error());
        entry.reasoning.reserve(levels->size());
        for (std::size_t level = 0; level < levels->size(); ++level) {
          const auto choice = (*levels)[level];
          if (!Valid(choice.id, kNameLimit) || choice.id.size == 0 ||
              !Valid(choice.name, kNameLimit))
            return Invalid("Invalid agent reasoning level");
          entry.reasoning.push_back(
              {Copy(choice.id), Copy(choice.name), choice.is_default});
        }
        provider.models.push_back(std::move(entry));
      }
      return From(self).UpsertAgentProvider(std::move(provider));
    });
  };
  ui.remove_agent_provider = [](void* self, KrAgentProviderId id) noexcept {
    return Call("remove_agent_provider", [&] {
      return From(self).RemoveAgentProvider(AgentProviderId{id});
    });
  };
  ui.upsert_agent_request = [](void* self,
                               const KrAgentRequest* value) noexcept {
    return Call("upsert_agent_request", [&]() -> Result<void> {
      if (!value || !KR_HAS_FIELD(value, KrAgentRequest, preview) ||
          !Valid(value->title, kTextLimit) ||
          !Valid(value->detail, kTextLimit) ||
          !Valid(value->target, kTextLimit) ||
          !Valid(value->preview, kLongTextLimit))
        return Invalid("Incomplete agent request");
      return From(self).UpsertAgentRequest(
          {AgentRequestId{value->id},
           static_cast<AgentRequestKind>(value->kind),
           Flags<AgentRequestFlag>::FromBits(value->flags), Copy(value->title),
           Copy(value->detail), Copy(value->target), Copy(value->preview)});
    });
  };
  ui.remove_agent_request = [](void* self, KrAgentRecordId id) noexcept {
    return Call("remove_agent_request", [&] {
      return From(self).RemoveAgentRequest(AgentRequestId{id});
    });
  };
  ui.upsert_agent_activity = [](void* self,
                                const KrAgentActivity* value) noexcept {
    return Call("upsert_agent_activity", [&]() -> Result<void> {
      if (!value || !KR_HAS_FIELD(value, KrAgentActivity, description) ||
          value->state > KR_AGENT_ACTIVITY_DENIED ||
          !Valid(value->tool, kNameLimit) ||
          !Valid(value->description, kTextLimit))
        return Invalid("Incomplete agent activity");
      return From(self).UpsertAgentActivity(
          {AgentActivityId{value->id},
           static_cast<AgentActivityState>(value->state), Copy(value->tool),
           Copy(value->description)});
    });
  };
  ui.clear_agent_activity = [](void* self) noexcept {
    return Call("clear_agent_activity",
                [&] { return From(self).ClearAgentActivity(); });
  };
  ui.upsert_agent_session = [](void* self,
                               const KrAgentSession* value) noexcept {
    return Call("upsert_agent_session", [&]() -> Result<void> {
      if (!value || !KR_HAS_FIELD(value, KrAgentSession, detail) ||
          !Valid(value->title, kNameLimit) || !Valid(value->detail, kNameLimit))
        return Invalid("Incomplete agent session");
      return From(self).UpsertAgentSession(
          {AgentSessionId{value->id},
           Flags<AgentSessionFlag>::FromBits(value->flags),
           AgentProviderId{value->provider}, value->updated, Copy(value->title),
           Copy(value->detail)});
    });
  };
  ui.remove_agent_session = [](void* self, KrAgentRecordId id) noexcept {
    return Call("remove_agent_session", [&] {
      return From(self).RemoveAgentSession(AgentSessionId{id});
    });
  };
  ui.upsert_agent_skill = [](void* self, const KrAgentSkill* value) noexcept {
    return Call("upsert_agent_skill", [&]() -> Result<void> {
      if (!value || !KR_HAS_FIELD(value, KrAgentSkill, enabled_count) ||
          value->origin > KR_AGENT_SKILL_IMPORTED ||
          !Valid(value->name, kNameLimit) ||
          !Valid(value->description, kTextLimit) ||
          !Valid(value->instructions, kLongTextLimit) ||
          !Valid(value->ignored, kTextLimit) ||
          value->enabled_count > kListLimit ||
          (value->enabled_count && !value->enabled))
        return Invalid("Incomplete agent skill");
      AgentSkill skill{AgentSkillId{value->id},
                       static_cast<AgentSkillOrigin>(value->origin),
                       Flags<AgentSkillFlag>::FromBits(value->flags),
                       Copy(value->name),
                       Copy(value->description),
                       Copy(value->instructions),
                       Copy(value->ignored),
                       {}};
      skill.enabled.reserve(value->enabled_count);
      for (std::size_t index = 0; index < value->enabled_count; ++index)
        skill.enabled.push_back(AgentProviderId{value->enabled[index]});
      return From(self).UpsertAgentSkill(std::move(skill));
    });
  };
  ui.remove_agent_skill = [](void* self, KrAgentRecordId id) noexcept {
    return Call("remove_agent_skill",
                [&] { return From(self).RemoveAgentSkill(AgentSkillId{id}); });
  };
  ui.upsert_agent_site = [](void* self, const KrAgentSite* value) noexcept {
    return Call("upsert_agent_site", [&]() -> Result<void> {
      if (!value || !KR_HAS_FIELD(value, KrAgentSite, origin) ||
          !Valid(value->origin, kNameLimit * 4))
        return Invalid("Incomplete agent site");
      return From(self).UpsertAgentSite(
          {AgentSiteId{value->id}, Flags<AgentSiteFlag>::FromBits(value->flags),
           Copy(value->origin)});
    });
  };
  ui.remove_agent_site = [](void* self, KrAgentRecordId id) noexcept {
    return Call("remove_agent_site",
                [&] { return From(self).RemoveAgentSite(AgentSiteId{id}); });
  };
  ui.show_agent_panel = [](void* self, bool visible,
                           bool focus_composer) noexcept {
    return Call("show_agent_panel", [&] {
      return From(self).ShowAgentPanel(visible, focus_composer);
    });
  };
  ui.suggest_agent_prompt = [](void* self, KrStr value) noexcept {
    return Call("suggest_agent_prompt", [&]() -> Result<void> {
      if (!Valid(value, kAgentMaxPromptChars * 4) || value.size == 0) {
        return Invalid("Invalid render suggestion");
      }
      return From(self).SuggestAgentPrompt(
          std::string_view(value.data, value.size));
    });
  };
}

static_assert(std::to_underlying(AgentAvailability::kUnavailable) ==
              KR_AGENT_UNAVAILABLE);
static_assert(std::to_underlying(AgentStatus::kFailed) == KR_AGENT_FAILED);
static_assert(std::to_underlying(AgentStateFlag::kComponentVerifying) ==
              KR_AGENT_COMPONENT_VERIFYING);
static_assert(std::to_underlying(AgentProviderFlag::kDefault) ==
              KR_AGENT_PROVIDER_DEFAULT);
static_assert(std::to_underlying(AgentProviderTier::kRestricted) ==
              KR_AGENT_TIER_RESTRICTED);
static_assert(std::to_underlying(AgentRequestKind::kFirstContext) ==
              KR_AGENT_REQUEST_FIRST_CONTEXT);
static_assert(std::to_underlying(AgentRequestFlag::kHighlighted) ==
              KR_AGENT_REQUEST_HIGHLIGHTED);
static_assert(std::to_underlying(AgentDecision::kAlwaysAllowSite) ==
              KR_AGENT_ALWAYS_ALLOW_SITE);
static_assert(std::to_underlying(AgentRequestKind::kSignIn) ==
              KR_AGENT_REQUEST_SIGN_IN);
static_assert(std::to_underlying(AgentRequestFlag::kCanAllowInChat) ==
              KR_AGENT_REQUEST_CAN_ALLOW_IN_CHAT);
static_assert(std::to_underlying(AgentDecision::kAllowSiteInChat) ==
              KR_AGENT_ALLOW_SITE_IN_CHAT);
static_assert(std::to_underlying(AgentActivityState::kDenied) ==
              KR_AGENT_ACTIVITY_DENIED);
static_assert(std::to_underlying(AgentSessionFlag::kActive) ==
              KR_AGENT_SESSION_ACTIVE);
static_assert(std::to_underlying(AgentSkillOrigin::kImported) ==
              KR_AGENT_SKILL_IMPORTED);
static_assert(std::to_underlying(AgentSkillFlag::kPlugin) ==
              KR_AGENT_SKILL_PLUGIN);
static_assert(std::to_underlying(AgentSiteFlag::kValid) ==
                  KR_AGENT_SITE_VALID &&
              std::to_underlying(AgentSiteFlag::kUserContent) ==
                  KR_AGENT_SITE_USER_CONTENT);
}  // namespace kr::abi
