#include "krypton/ui/model/containers.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace kr {

const ContainerCatalog* ContainerState::Catalog(ProfileId profile) const {
  const auto it = catalogs_.find(profile);
  return it == catalogs_.end() ? nullptr : &it->second;
}

const Container* ContainerState::Find(ProfileId profile,
                                      std::string_view id) const {
  const auto* catalog = Catalog(profile);
  if (!catalog || !catalog->available)
    return nullptr;
  const auto it = std::ranges::find(catalog->entries, id, &Container::id);
  return it == catalog->entries.end() ? nullptr : &*it;
}

void ContainerState::Invalidate(const ContainerKey& key) {
  if (const auto it = users_.find(key); it != users_.end())
    changed_tabs_.insert(it->second.begin(), it->second.end());
}

void ContainerState::Retain(const ContainerKey& key, const Container& value) {
  if (users_.contains(key))
    runtime_.insert_or_assign(key, value);
}

Result<void> ContainerState::SetCatalog(ProfileId profile,
                                        ContainerCatalog catalog) {
  std::unordered_set<std::string_view> ids;
  for (const auto& entry : catalog.entries) {
    if (entry.id.empty() || !ids.insert(entry.id).second)
      return Fail(ErrorCode::kInvalidArgument, "Invalid container catalog id");
  }
  if (const auto* previous = Catalog(profile)) {
    for (const auto& entry : previous->entries) {
      if (!ids.contains(entry.id)) {
        const ContainerKey key{profile, entry.id};
        Retain(key, entry);
        Invalidate(key);
        std::erase_if(defaults_,
                      [&](const auto& value) { return value.second == key; });
      }
    }
  }
  for (const auto& entry : catalog.entries) {
    const auto* old = Find(profile, entry.id);
    if (!old || *old != entry)
      Invalidate({profile, entry.id});
    runtime_.erase({profile, entry.id});
  }
  if (!primary_profile)
    primary_profile = profile;
  catalogs_.insert_or_assign(profile, std::move(catalog));
  return {};
}

Result<void> ContainerState::EditCatalog(ProfileId profile,
                                         ContainerEdit edit,
                                         Container value,
                                         std::size_t index) {
  const auto catalog = catalogs_.find(profile);
  if (catalog == catalogs_.end() || !catalog->second.available ||
      value.id.empty())
    return Fail(ErrorCode::kInvalidArgument,
                "Container catalog is unavailable");
  auto& entries = catalog->second.entries;
  const auto it = std::ranges::find(entries, value.id, &Container::id);
  const ContainerKey key{profile, value.id};
  if (edit == ContainerEdit::kCreate) {
    if (it != entries.end() || index > entries.size())
      return Fail(ErrorCode::kInvalidArgument, "Invalid container insertion");
    entries.insert(entries.begin() + static_cast<std::ptrdiff_t>(index),
                   std::move(value));
    runtime_.erase(key);
    Invalidate(key);
    return {};
  }
  if (it == entries.end())
    return Fail(ErrorCode::kNotFound, "Unknown container");
  switch (edit) {
    case ContainerEdit::kUpdate:
      if (*it != value) {
        *it = std::move(value);
        Invalidate(key);
      }
      break;
    case ContainerEdit::kRemove:
      Retain(key, *it);
      entries.erase(it);
      Invalidate(key);
      std::erase_if(defaults_,
                    [&](const auto& value) { return value.second == key; });
      break;
    case ContainerEdit::kMove: {
      if (index >= entries.size())
        return Fail(ErrorCode::kInvalidArgument,
                    "Invalid container destination");
      const auto destination =
          entries.begin() + static_cast<std::ptrdiff_t>(index);
      if (it < destination)
        std::rotate(it, it + 1, destination + 1);
      else if (destination < it)
        std::rotate(destination, it, it + 1);
      break;
    }
    case ContainerEdit::kCreate:
      break;
  }
  return {};
}

void ContainerState::UpsertRuntime(ProfileId profile, Container value) {
  if (Find(profile, value.id))
    return;
  ContainerKey key{profile, value.id};
  runtime_.insert_or_assign(key, std::move(value));
  Invalidate(key);
}

void ContainerState::BindTab(TabId tab, ProfileId profile, std::string id) {
  ContainerKey key{profile, std::move(id)};
  if (const auto old = bindings_.find(tab);
      old != bindings_.end() && old->second == key)
    return;
  ForgetTab(tab);
  if (!key.id.empty()) {
    users_[key].insert(tab);
    bindings_.emplace(tab, std::move(key));
  }
  changed_tabs_.insert(tab);
}

void ContainerState::ForgetTab(TabId tab) {
  const auto it = bindings_.find(tab);
  if (it == bindings_.end())
    return;
  const auto users = users_.find(it->second);
  users->second.erase(tab);
  if (users->second.empty()) {
    runtime_.erase(it->second);
    users_.erase(users);
  }
  bindings_.erase(it);
  changed_tabs_.erase(tab);
}

void ContainerState::SetDefault(SpaceId space,
                                ProfileId profile,
                                std::string id) {
  ForgetDefault(space);
  if (!id.empty()) {
    ContainerKey key{profile, std::move(id)};
    Invalidate(key);
    defaults_.insert_or_assign(space, std::move(key));
  }
}

void ContainerState::ForgetDefault(SpaceId space) {
  if (const auto found = defaults_.find(space); found != defaults_.end()) {
    Invalidate(found->second);
    defaults_.erase(found);
  }
}

std::string_view ContainerState::Default(SpaceId space,
                                         ProfileId profile) const {
  const auto it = defaults_.find(space);
  return it != defaults_.end() && it->second.profile == profile &&
                 Find(profile, it->second.id)
             ? std::string_view(it->second.id)
             : std::string_view{};
}

Color ContainerState::Marker(TabId tab,
                             SpaceId space,
                             bool hide_default) const {
  const auto it = bindings_.find(tab);
  if (it == bindings_.end())
    return {};
  const auto& key = it->second;
  if (hide_default && !key.id.empty() && Default(space, key.profile) == key.id)
    return {};
  if (const auto* entry = Find(key.profile, key.id))
    return entry->color;
  const auto retained = runtime_.find(key);
  return retained == runtime_.end() ? Color{} : retained->second.color;
}

void ContainerState::InvalidateMarkers() {
  for (const auto& [tab, key] : bindings_) {
    (void)key;
    changed_tabs_.insert(tab);
  }
}

void ContainerState::InvalidateTab(TabId tab) {
  if (bindings_.contains(tab))
    changed_tabs_.insert(tab);
}

std::string_view ContainerGlyph(ContainerIcon icon) noexcept {
  constexpr std::array<std::string_view, 11> glyphs{
      "\uE77B", "\uE821", "\uE7BF", "\uE716", "\uE787", "\uE8D7",
      "\uE734", "\uE709", "\uE7BE", "\uE72E", "\uE8BD"};
  const auto index = static_cast<std::size_t>(icon);
  return index < glyphs.size() ? glyphs[index] : glyphs[0];
}

}  // namespace kr
