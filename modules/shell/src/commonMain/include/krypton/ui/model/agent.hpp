#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "krypton/ui/core/flags.hpp"
#include "krypton/ui/core/ids.hpp"
#include "krypton/ui/core/result.hpp"
#include "krypton/ui/model/privacy_features.hpp"

// The Krypton Agent panel. The host owns every record (providers come from
// T3 through the host); the panel's open state, picker selection and history
// filter belong to the UI.
namespace kr {
using AgentProviderId = Id<struct AgentProviderTag>;
using AgentRequestId = Id<struct AgentRequestTag>;
using AgentActivityId = Id<struct AgentActivityTag>;
using AgentSessionId = Id<struct AgentSessionTag>;
using AgentSkillId = Id<struct AgentSkillTag>;
using AgentSiteId = Id<struct AgentSiteTag>;

enum class AgentAvailability : std::uint32_t {
  kOff,
  kInstalling,
  kReady,
  kUnavailable
};
enum class AgentStatus : std::uint32_t {
  kIdle,
  kStarting,
  kRunning,
  kWaiting,
  kStopped,
  kFailed
};
enum class AgentNavigationPermission : std::uint32_t {
  kUnavailable,
  kAsk,
  kAllow,
  kBlock
};
enum class AgentStateFlag : std::uint32_t {
  kHistoryEnabled = 1u << 0,
  kCanStart = 1u << 1,
  kTranscript = 1u << 2,
  kSavedTranscript = 1u << 3,
  kComponentUpdate = 1u << 4,
  kComponentVerifying = 1u << 5
};
template <>
inline constexpr bool kIsFlagEnum<AgentStateFlag> = true;

struct AgentHostState {
  AgentAvailability availability = AgentAvailability::kOff;
  AgentStatus status = AgentStatus::kIdle;
  Flags<AgentStateFlag> flags;
  int component_progress = -1;
  PrivacyFeatureId privacy_feature;
  AgentProviderId provider;
  AgentSessionId session;
  std::uint32_t archive_after_days = 0, delete_after_days = 0;
  std::string model, title, notice, error, component_version,
      user_content_warning;
  AgentNavigationPermission navigation_permission =
      AgentNavigationPermission::kUnavailable;
  bool context_tab_supported = false;
  TabId context_tab;
  friend bool operator==(const AgentHostState&,
                         const AgentHostState&) = default;
};

enum class AgentProviderTier : std::uint32_t { kBrowserOnly, kRestricted };
enum class AgentProviderFlag : std::uint32_t {
  kInstalled = 1u << 0,
  kSignedIn = 1u << 1,
  kCanSignIn = 1u << 2,
  kSandboxed = 1u << 3,
  kWebAccess = 1u << 4,
  kConsented = 1u << 5,
  kDefault = 1u << 6
};
template <>
inline constexpr bool kIsFlagEnum<AgentProviderFlag> = true;

// One level of a model's reasoning control (T3's reasoning option).
struct AgentChoice {
  std::string id, name;
  bool is_default = false;
  friend bool operator==(const AgentChoice&, const AgentChoice&) = default;
};
struct AgentModel {
  std::string id, name;
  bool is_default = false;
  std::vector<AgentChoice> reasoning;
  friend bool operator==(const AgentModel&, const AgentModel&) = default;
};
struct AgentProvider {
  AgentProviderId id;
  AgentProviderTier tier = AgentProviderTier::kBrowserOnly;
  Flags<AgentProviderFlag> flags;
  std::uint32_t order = 0;
  std::string name, detail, status;
  std::vector<AgentModel> models;
  // T3's name for the provider's mark ("claude", "openai", ...); empty for
  // none.
  std::string icon;

  // Restricted instances and provider-side web access need one-time consent.
  [[nodiscard]] bool NeedsConsent() const noexcept {
    return (tier == AgentProviderTier::kRestricted ||
            flags.Has(AgentProviderFlag::kWebAccess)) &&
           !flags.Has(AgentProviderFlag::kConsented);
  }
  [[nodiscard]] bool Usable() const noexcept {
    return flags.Has(AgentProviderFlag::kInstalled) &&
           flags.Has(AgentProviderFlag::kSignedIn);
  }
  friend bool operator==(const AgentProvider&, const AgentProvider&) = default;
};

enum class AgentRequestKind : std::uint32_t {
  kAction,
  kNavigation,
  kHandoff,
  kFirstContext,
  kSignIn
};
enum class AgentRequestFlag : std::uint32_t {
  kUserContent = 1u << 0,
  kCanAlwaysAllow = 1u << 1,
  kHighlighted = 1u << 2,
  kCanAllowInChat = 1u << 3
};
template <>
inline constexpr bool kIsFlagEnum<AgentRequestFlag> = true;
enum class AgentDecision : std::uint32_t {
  kDeny,
  kAllowOnce,
  kAlwaysAllowSite,
  kAllowSiteInChat
};
struct AgentRequest {
  AgentRequestId id;
  AgentRequestKind kind = AgentRequestKind::kAction;
  Flags<AgentRequestFlag> flags;
  std::string title, detail, target, preview;
  friend bool operator==(const AgentRequest&, const AgentRequest&) = default;
};

enum class AgentActivityState : std::uint32_t {
  kRunning,
  kDone,
  kFailed,
  kDenied
};
struct AgentActivity {
  AgentActivityId id;
  AgentActivityState state = AgentActivityState::kRunning;
  std::string tool, description;
  friend bool operator==(const AgentActivity&, const AgentActivity&) = default;
};

enum class AgentSessionFlag : std::uint32_t {
  kArchived = 1u << 0,
  kRecoverable = 1u << 1,
  kActive = 1u << 2
};
template <>
inline constexpr bool kIsFlagEnum<AgentSessionFlag> = true;
struct AgentSession {
  AgentSessionId id;
  Flags<AgentSessionFlag> flags;
  AgentProviderId provider;
  std::int64_t updated = 0;
  std::string title, detail;
  friend bool operator==(const AgentSession&, const AgentSession&) = default;
};

enum class AgentSkillOrigin : std::uint32_t { kBuiltIn, kUser, kImported };
enum class AgentSkillFlag : std::uint32_t {
  kEdited = 1u << 0,
  kNeedsReview = 1u << 1,
  kPlugin = 1u << 2
};
template <>
inline constexpr bool kIsFlagEnum<AgentSkillFlag> = true;
struct AgentSkill {
  AgentSkillId id;
  AgentSkillOrigin origin = AgentSkillOrigin::kUser;
  Flags<AgentSkillFlag> flags;
  std::string name, description, instructions, ignored;
  std::vector<AgentProviderId> enabled;
  friend bool operator==(const AgentSkill&, const AgentSkill&) = default;
};

enum class AgentSiteFlag : std::uint32_t {
  kValid = 1u << 0,
  kUserContent = 1u << 1
};
template <>
inline constexpr bool kIsFlagEnum<AgentSiteFlag> = true;
struct AgentSite {
  AgentSiteId id;
  Flags<AgentSiteFlag> flags;
  std::string origin;
  friend bool operator==(const AgentSite&, const AgentSite&) = default;
};

enum class AgentPermission : std::uint32_t {
  kActions = 1u << 0,
  kResearch = 1u << 1,
  kTabList = 1u << 2,
  kOrganize = 1u << 3,
  kHistory = 1u << 4
};
template <>
inline constexpr bool kIsFlagEnum<AgentPermission> = true;

// T3's limit for one turn's input (PROVIDER_SEND_TURN_MAX_INPUT_CHARS), in
// UTF-16 code units as T3 counts it. The host and sidecar enforce the same.
inline constexpr std::size_t kAgentMaxPromptChars = 120000;

// The values the retention choices offer, in days; zero is never.
inline constexpr std::uint32_t kAgentArchiveDays[] = {0, 1, 7, 30, 90};
inline constexpr std::uint32_t kAgentDeleteDays[] = {0, 7, 30, 90, 365};

// Semantic panel and settings input. Strings and spans are borrowed for the
// call only.
enum class AgentActionKind : std::uint32_t {
  kClosePanel,
  kSelectProvider,   // id
  kSelectModel,      // text
  kSelectReasoning,  // text: an AgentChoice id of the selected model
  kSetPermissions,   // value: AgentPermission bits
  kShowHistory,      // value: 0 hide, 1 show
  kShowArchived,     // value: 0 recent, 1 archived
  kSubmit,           // text
  kStop,
  kNewSession,
  kSignIn,           // id
  kConsent,          // value: 1 accept, 0 cancel
  kRequestDecision,  // id, value: AgentDecision
  kOpenSession,      // id
  kResumeSession,    // id
  kArchiveSession,   // id, value: 1 archive, 0 unarchive
  kDeleteSession,    // id
  kOpenSettings,
  kSetHistory,       // value: 1 on; 0 off; 2 off and delete saved sessions
  kSetArchiveAfter,  // value: days
  kSetDeleteAfter,   // value: days
  kDeleteHistory,
  kUpdateComponent,
  kRefreshProviders,
  kSaveSkill,          // id (0 new), name, description, text, providers
  kSetSkillProviders,  // id, providers
  kResetSkill,         // id
  kRemoveSkill,        // id
  kApproveSkill,       // id
  kImportSkill,        // value: 0 folder, 1 .zip
  kAddSite,            // text, value: 1 after the user-content warning
  kRemoveSite,         // id
  kTogglePanel,        // the chrome's chat button: dock beside the page
  // Dictation into the prompt. value: 1 start, 0 stop. For a start, text is
  // the prompt and id the selection: start << 32 | end, in UTF-16 units.
  kDictate,
  kSetNavigationPermission,
  kSetContextTab
};
struct AgentAction {
  AgentActionKind kind = AgentActionKind::kClosePanel;
  std::uint64_t id = 0;
  std::uint32_t value = 0;
  std::string_view text, name, description;
  std::span<const AgentProviderId> providers;
};

// UI-local panel state.
struct AgentPanelState {
  bool open = false, history = false, archived = false;
  // The active tab is dedicated to Agent chat. Activating a web tab docks
  // an open conversation beside it.
  bool page = false;
  // Bumped when the composer should take keyboard focus after a render.
  std::uint32_t focus_serial = 0;
  AgentProviderId provider;
  std::string model;
  // A model picked during an open session, for its next turns (T3 keeps the
  // provider and lets the model change). Cleared when the session changes.
  std::string turn_model;
  // The selected model's reasoning level; empty uses the model's default.
  std::string reasoning;
  Flags<AgentPermission> permissions = AgentPermission::kActions;
  // A start waiting for the selected instance's one-time consent.
  bool consent_pending = false;
  std::string pending_prompt;
  bool command_failed = false;
  // Dictation into the prompt: the shell owns the draft while listening and
  // bumps draft_serial for each recognised update; caret is in UTF-16 units.
  bool listening = false;
  std::string draft;
  bool draft_from_render = false;
  std::uint32_t draft_serial = 0, draft_caret = 0;
  std::uint32_t voice_serial = 0;
  float voice_level = 0;
};

struct AgentState {
  bool supported = false;  // the host implements the panel's slots
  AgentHostState host;
  std::vector<AgentProvider> providers;
  std::vector<AgentRequest> requests;
  std::vector<AgentActivity> activity;
  std::vector<AgentSession> sessions;
  std::vector<AgentSkill> skills;
  std::vector<AgentSite> sites;
  AgentPanelState panel;

  [[nodiscard]] Result<void> UpsertProvider(AgentProvider value);
  [[nodiscard]] Result<void> RemoveProvider(AgentProviderId id);
  [[nodiscard]] Result<void> UpsertRequest(AgentRequest value);
  [[nodiscard]] Result<void> RemoveRequest(AgentRequestId id);
  [[nodiscard]] Result<void> UpsertActivity(AgentActivity value);
  [[nodiscard]] Result<void> UpsertSession(AgentSession value);
  [[nodiscard]] Result<void> RemoveSession(AgentSessionId id);
  [[nodiscard]] Result<void> UpsertSkill(AgentSkill value);
  [[nodiscard]] Result<void> RemoveSkill(AgentSkillId id);
  [[nodiscard]] Result<void> UpsertSite(AgentSite value);
  [[nodiscard]] Result<void> RemoveSite(AgentSiteId id);

  [[nodiscard]] const AgentProvider* FindProvider(
      AgentProviderId id) const noexcept;
  [[nodiscard]] const AgentSkill* FindSkill(AgentSkillId id) const noexcept;
  // The picker's instance: the user's choice, the live session's, the host
  // default, then the first usable one.
  [[nodiscard]] const AgentProvider* SelectedProvider() const noexcept;
  [[nodiscard]] std::string_view SelectedModel() const noexcept;
  [[nodiscard]] bool Busy() const noexcept {
    return host.status == AgentStatus::kStarting ||
           host.status == AgentStatus::kRunning ||
           host.status == AgentStatus::kWaiting;
  }
  [[nodiscard]] bool Live() const noexcept {
    return Busy() || (host.status == AgentStatus::kIdle && host.session &&
                      host.flags.Has(AgentStateFlag::kTranscript) &&
                      !host.flags.Has(AgentStateFlag::kSavedTranscript));
  }
};

// The most activity rows the panel keeps; older rows are dropped.
inline constexpr std::size_t kMaxAgentActivity = 200;
}  // namespace kr
