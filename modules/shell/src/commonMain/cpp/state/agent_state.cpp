#include <algorithm>
#include <utility>

#include "krypton/ui/model/agent.hpp"

namespace kr {
namespace {
template <typename Record, typename Key>
void Upsert(std::vector<Record>& records, Record value, Key Record::* key) {
  const auto found = std::ranges::find(records, value.*key, key);
  if (found == records.end())
    records.push_back(std::move(value));
  else
    *found = std::move(value);
}

template <typename Record, typename Key>
Result<void> Remove(std::vector<Record>& records,
                    Key id,
                    Key Record::* key,
                    std::string_view what) {
  const auto found = std::ranges::find(records, id, key);
  if (found == records.end())
    return Fail(ErrorCode::kInvalidArgument, std::string(what));
  records.erase(found);
  return {};
}
}  // namespace

Result<void> AgentState::UpsertProvider(AgentProvider value) {
  if (!value.id)
    return Fail(ErrorCode::kInvalidArgument, "Agent provider without an id");
  Upsert(providers, std::move(value), &AgentProvider::id);
  std::ranges::stable_sort(providers, {}, &AgentProvider::order);
  return {};
}

Result<void> AgentState::RemoveProvider(AgentProviderId id) {
  return Remove(providers, id, &AgentProvider::id, "Unknown agent provider");
}

Result<void> AgentState::UpsertRequest(AgentRequest value) {
  if (!value.id)
    return Fail(ErrorCode::kInvalidArgument, "Agent request without an id");
  Upsert(requests, std::move(value), &AgentRequest::id);
  return {};
}

Result<void> AgentState::RemoveRequest(AgentRequestId id) {
  return Remove(requests, id, &AgentRequest::id, "Unknown agent request");
}

Result<void> AgentState::UpsertActivity(AgentActivity value) {
  if (!value.id)
    return Fail(ErrorCode::kInvalidArgument, "Agent activity without an id");
  Upsert(activity, std::move(value), &AgentActivity::id);
  if (activity.size() > kMaxAgentActivity)
    activity.erase(activity.begin(),
                   activity.begin() + static_cast<std::ptrdiff_t>(
                                          activity.size() - kMaxAgentActivity));
  return {};
}

Result<void> AgentState::UpsertSession(AgentSession value) {
  if (!value.id)
    return Fail(ErrorCode::kInvalidArgument, "Agent session without an id");
  Upsert(sessions, std::move(value), &AgentSession::id);
  // Newest first; the host's timestamps order both lists.
  std::ranges::stable_sort(sessions, std::ranges::greater{},
                           &AgentSession::updated);
  return {};
}

Result<void> AgentState::RemoveSession(AgentSessionId id) {
  return Remove(sessions, id, &AgentSession::id, "Unknown agent session");
}

Result<void> AgentState::UpsertSkill(AgentSkill value) {
  if (!value.id)
    return Fail(ErrorCode::kInvalidArgument, "Agent skill without an id");
  Upsert(skills, std::move(value), &AgentSkill::id);
  return {};
}

Result<void> AgentState::RemoveSkill(AgentSkillId id) {
  return Remove(skills, id, &AgentSkill::id, "Unknown agent skill");
}

Result<void> AgentState::UpsertSite(AgentSite value) {
  if (!value.id || value.origin.empty())
    return Fail(ErrorCode::kInvalidArgument, "Incomplete agent site");
  Upsert(sites, std::move(value), &AgentSite::id);
  return {};
}

Result<void> AgentState::RemoveSite(AgentSiteId id) {
  return Remove(sites, id, &AgentSite::id, "Unknown agent site");
}

const AgentProvider* AgentState::FindProvider(
    AgentProviderId id) const noexcept {
  const auto found = std::ranges::find(providers, id, &AgentProvider::id);
  return found == providers.end() ? nullptr : &*found;
}

const AgentSkill* AgentState::FindSkill(AgentSkillId id) const noexcept {
  const auto found = std::ranges::find(skills, id, &AgentSkill::id);
  return found == skills.end() ? nullptr : &*found;
}

const AgentProvider* AgentState::SelectedProvider() const noexcept {
  // A live session keeps its instance; the picker cannot switch it.
  if (Live())
    if (const auto* live = FindProvider(host.provider))
      return live;
  if (const auto* chosen = FindProvider(panel.provider))
    return chosen;
  if (const auto* shown = FindProvider(host.provider))
    return shown;
  const auto preferred = std::ranges::find_if(providers, [](const auto& item) {
    return item.flags.Has(AgentProviderFlag::kDefault) && item.Usable();
  });
  if (preferred != providers.end())
    return &*preferred;
  const auto usable = std::ranges::find_if(
      providers, [](const auto& item) { return item.Usable(); });
  if (usable != providers.end())
    return &*usable;
  return providers.empty() ? nullptr : &providers.front();
}

std::string_view AgentState::SelectedModel() const noexcept {
  const auto* provider = SelectedProvider();
  if (!provider || provider->models.empty())
    return {};
  const auto has = [&](std::string_view id) {
    return std::ranges::any_of(
        provider->models, [&](const auto& model) { return model.id == id; });
  };
  if (Live() && provider->id == host.provider && has(panel.turn_model))
    return panel.turn_model;
  if (Live() && provider->id == host.provider && has(host.model))
    return host.model;
  if (provider->id == panel.provider && has(panel.model))
    return panel.model;
  if (provider->id == host.provider && has(host.model))
    return host.model;
  const auto preferred = std::ranges::find_if(
      provider->models, [](const auto& model) { return model.is_default; });
  return preferred != provider->models.end() ? preferred->id
                                             : provider->models.front().id;
}
}  // namespace kr
