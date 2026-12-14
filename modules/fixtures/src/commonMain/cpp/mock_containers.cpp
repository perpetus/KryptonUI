#include <algorithm>
#include <utility>

#include "krypton/fixtures/mock_browser.hpp"

namespace kr::fixtures {
namespace {

KrStr Borrow(std::string_view value) {
  return {value.data(), value.size()};
}
std::string Read(KrStr value) {
  return value.data && value.size ? std::string(value.data, value.size)
                                  : std::string{};
}

}  // namespace

void MockBrowser::InitContainers() {
  containers_[kCurrentProfile] = {
      {"personal", "Personal", KR_CONTAINER_ICON_PERSONAL, 0xFF37ADFF},
      {"work", "Work", KR_CONTAINER_ICON_WORK, 0xFFFF9F00}};
  table_.request_containers = [](void* self, KrProfileId profile) noexcept {
    try {
      static_cast<MockBrowser*>(self)->PushContainers(profile);
      return KR_OK;
    } catch (...) {
      return KR_ERR_PLATFORM;
    }
  };
  table_.request_space_default_container = [](void* self,
                                              KrSpaceId space) noexcept {
    try {
      static_cast<MockBrowser*>(self)->PushDefaultContainer(space);
      return KR_OK;
    } catch (...) {
      return KR_ERR_PLATFORM;
    }
  };
  table_.set_space_default_container = [](void* self, KrSpaceId space,
                                          KrProfileId profile,
                                          KrStr input) noexcept {
    try {
      auto& mock = *static_cast<MockBrowser*>(self);
      const auto target =
          std::ranges::find(mock.spaces_, space, &MockSpace::id);
      const auto id = Read(input);
      if (target == mock.spaces_.end() || target->profile != profile ||
          (!id.empty() && !std::ranges::any_of(mock.containers_[profile],
                                               [&](const auto& entry) {
                                                 return entry.id == id;
                                               })))
        return KR_ERR_INVALID_ARGUMENT;
      if (id.empty())
        mock.default_containers_.erase(space);
      else
        mock.default_containers_.insert_or_assign(space, id);
      mock.PushDefaultContainer(space);
      return KR_OK;
    } catch (...) {
      return KR_ERR_PLATFORM;
    }
  };
  table_.new_tab_in_container = [](void* self, KrSpaceId space,
                                   KrProfileId profile, KrStr input) noexcept {
    try {
      auto& mock = *static_cast<MockBrowser*>(self);
      const auto target =
          std::ranges::find(mock.spaces_, space, &MockSpace::id);
      auto id = Read(input);
      if (target == mock.spaces_.end() || target->profile != profile ||
          !std::ranges::any_of(
              mock.containers_[profile],
              [&](const auto& entry) { return entry.id == id; }))
        return KR_ERR_INVALID_ARGUMENT;
      mock.SwitchSpace(space);
      mock.OpenTab({}, KR_OPEN_NEW_TAB);
      const auto tab = mock.active_tab_;
      mock.tab_containers_.insert_or_assign(tab,
                                            std::pair{profile, std::move(id)});
      mock.PushContainerTab(tab);
      return KR_OK;
    } catch (...) {
      return KR_ERR_PLATFORM;
    }
  };
  table_.edit_container = [](void* self, const KrContainerEdit* edit) noexcept {
    if (!KR_HAS_FIELD(edit, KrContainerEdit, index))
      return KR_ERR_INVALID_ARGUMENT;
    try {
      auto& mock = *static_cast<MockBrowser*>(self);
      if (!std::ranges::any_of(mock.profiles_, [&](const auto& p) {
            return p.first == edit->profile;
          }))
        return KR_ERR_INVALID_ARGUMENT;
      auto& catalog = mock.containers_[edit->profile];
      auto id = Read(edit->id);
      auto it = std::ranges::find(catalog, id, &MockContainer::id);
      const auto name = Read(edit->name);
      const auto valid_details =
          name.find_first_not_of(" \t\r\n") != std::string::npos &&
          edit->icon <= KR_CONTAINER_ICON_MESSAGING && edit->color >> 24 == 255;
      switch (edit->kind) {
        case KR_CONTAINER_CREATE: {
          if (!id.empty() || !valid_details)
            return KR_ERR_INVALID_ARGUMENT;
          id = "container-" + std::to_string(mock.next_container_++);
          const auto& added = catalog.emplace_back(
              MockContainer{id, name, edit->icon, edit->color});
          const KrContainer record{sizeof(KrContainer), Borrow(added.id),
                                   Borrow(added.name), added.icon, added.color};
          if (KR_HAS_SLOT(&mock.ui_, KrShellUI, container_inserted) &&
              mock.ui_.container_inserted)
            (void)mock.ui_.container_inserted(mock.ui_.self, edit->profile,
                                              catalog.size() - 1, &record);
          break;
        }
        case KR_CONTAINER_UPDATE: {
          if (it == catalog.end() || !valid_details)
            return KR_ERR_INVALID_ARGUMENT;
          *it = MockContainer{id, name, edit->icon, edit->color};
          const KrContainer record{sizeof(KrContainer), Borrow(it->id),
                                   Borrow(it->name), it->icon, it->color};
          if (KR_HAS_SLOT(&mock.ui_, KrShellUI, container_updated) &&
              mock.ui_.container_updated)
            (void)mock.ui_.container_updated(mock.ui_.self, edit->profile,
                                             &record);
          break;
        }
        case KR_CONTAINER_REMOVE:
          if (it == catalog.end())
            return KR_ERR_INVALID_ARGUMENT;
          catalog.erase(it);
          if (KR_HAS_SLOT(&mock.ui_, KrShellUI, container_removed) &&
              mock.ui_.container_removed)
            (void)mock.ui_.container_removed(mock.ui_.self, edit->profile,
                                             Borrow(id));
          for (const auto& space : mock.spaces_) {
            if (space.profile == edit->profile) {
              const auto current = mock.default_containers_.find(space.id);
              if (current != mock.default_containers_.end() &&
                  current->second == id) {
                mock.default_containers_.erase(current);
                mock.PushDefaultContainer(space.id);
              }
            }
          }
          break;
        case KR_CONTAINER_MOVE: {
          if (it == catalog.end() || edit->index >= catalog.size())
            return KR_ERR_INVALID_ARGUMENT;
          const auto index =
              catalog.begin() + static_cast<std::ptrdiff_t>(edit->index);
          if (it < index)
            std::rotate(it, it + 1, index + 1);
          else if (index < it)
            std::rotate(index, it, it + 1);
          if (KR_HAS_SLOT(&mock.ui_, KrShellUI, container_moved) &&
              mock.ui_.container_moved)
            (void)mock.ui_.container_moved(mock.ui_.self, edit->profile,
                                           Borrow(id), edit->index);
          break;
        }
        default:
          return KR_ERR_INVALID_ARGUMENT;
      }
      return KR_OK;
    } catch (...) {
      return KR_ERR_PLATFORM;
    }
  };
}

void MockBrowser::PushContainers(KrProfileId profile) {
  if (!attached_ || !KR_HAS_SLOT(&ui_, KrShellUI, set_containers) ||
      !ui_.set_containers)
    return;
  const bool available =
      options_.containers && std::ranges::any_of(profiles_, [&](const auto& p) {
        return p.first == profile;
      });
  std::vector<KrContainer> entries;
  if (available) {
    for (const auto& item : containers_[profile])
      entries.push_back({sizeof(KrContainer), Borrow(item.id),
                         Borrow(item.name), item.icon, item.color});
  }
  const KrContainerCatalog catalog{
      sizeof(KrContainerCatalog),
      profile,
      available ? KR_CONTAINER_CATALOG_AVAILABLE : 0u,
      entries.data(),
      entries.size(),
      sizeof(KrContainer)};
  (void)ui_.set_containers(ui_.self, &catalog);
}

void MockBrowser::PushContainerTab(KrTabId tab) const {
  const auto found = tab_containers_.find(tab);
  if (found != tab_containers_.end() &&
      KR_HAS_SLOT(&ui_, KrShellUI, set_tab_container) && ui_.set_tab_container)
    (void)ui_.set_tab_container(ui_.self, tab, found->second.first,
                                Borrow(found->second.second));
}

void MockBrowser::PushDefaultContainer(KrSpaceId space) const {
  if (!attached_ ||
      !KR_HAS_SLOT(&ui_, KrShellUI, set_space_default_container) ||
      !ui_.set_space_default_container)
    return;
  const auto target = std::ranges::find(spaces_, space, &MockSpace::id);
  if (target == spaces_.end())
    return;
  const auto it = default_containers_.find(space);
  (void)ui_.set_space_default_container(
      ui_.self, space, target->profile,
      it == default_containers_.end() ? KrStr{} : Borrow(it->second));
}

}  // namespace kr::fixtures
