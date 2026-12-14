#include "containers_abi.hpp"

#include <utility>

#include "krypton/ui/model/containers.hpp"
#include "krypton/ui/shell/shell.hpp"
#include "krypton_ui/abi/containers.h"
#include "krypton_ui/abi/host.h"
#include "krypton_ui/abi/ui.h"
#include "payload_array.hpp"

namespace kr {
namespace {

KrStr ToKr(std::string_view value) {
  return {value.data(), value.size()};
}

bool Valid(KrStr value) {
  return value.size == 0 ||
         (value.data &&
          !std::string_view(value.data, value.size).contains('\0'));
}

std::string Copy(KrStr value) {
  return value.size ? std::string(value.data, value.size) : std::string{};
}

Result<Container> Decode(const KrContainer* value) {
  if (!KR_HAS_FIELD(value, KrContainer, color) || !value->id.size ||
      !Valid(value->id) || !Valid(value->name) ||
      Color{value->color}.a() != 255)
    return Fail(ErrorCode::kInvalidArgument, "Invalid container record");
  return Container{Copy(value->id), Copy(value->name),
                   static_cast<ContainerIcon>(value->icon),
                   Color{value->color}};
}

template <typename Callback>
KrResult GuardContainer(void* self, Callback callback) noexcept {
  if (!self)
    return KR_ERR_INVALID_ARGUMENT;
  try {
    const auto result = callback(*static_cast<Shell*>(self));
    if (result)
      return KR_OK;
    return result.error().code == ErrorCode::kUnsupported
               ? KR_ERR_UNSUPPORTED
               : KR_ERR_INVALID_ARGUMENT;
  } catch (...) {
    return KR_ERR_PLATFORM;
  }
}

Result<void> Update(Shell& shell,
                    KrProfileId profile,
                    ContainerEdit edit,
                    const KrContainer* input,
                    std::size_t index) {
  auto value = Decode(input);
  if (!value)
    return std::unexpected(value.error());
  return shell.UpdateContainer(ProfileId{profile}, edit, std::move(*value),
                               index);
}

Result<void> EditById(Shell& shell,
                      KrProfileId profile,
                      ContainerEdit edit,
                      KrStr id,
                      std::size_t index) {
  if (!Valid(id) || !id.size)
    return Fail(ErrorCode::kInvalidArgument, "Invalid container id");
  return shell.UpdateContainer(ProfileId{profile}, edit,
                               Container{.id = Copy(id)}, index);
}

}  // namespace

void abi::InstallContainerSlots(KrShellUI& ui) noexcept {
  ui.set_containers = [](void* self,
                         const KrContainerCatalog* catalog) noexcept {
    return GuardContainer(self, [&](Shell& shell) -> Result<void> {
      if (!KR_HAS_FIELD(catalog, KrContainerCatalog, item_size))
        return Fail(ErrorCode::kInvalidArgument,
                    "Incomplete container catalog");
      const auto payload = PayloadArray<KrContainer>::Read(
          catalog->items, catalog->count, catalog->item_size,
          offsetof(KrContainer, color) + sizeof(KrContainer::color));
      if (!payload)
        return std::unexpected(payload.error());
      ContainerCatalog result{
          .available = (catalog->flags & KR_CONTAINER_CATALOG_AVAILABLE) != 0};
      result.entries.reserve(payload->size());
      for (std::size_t index = 0; index < payload->size(); ++index) {
        const auto input = (*payload)[index];
        auto entry = Decode(&input);
        if (!entry)
          return std::unexpected(entry.error());
        result.entries.push_back(std::move(*entry));
      }
      return shell.SetContainers(ProfileId{catalog->profile},
                                 std::move(result));
    });
  };
  ui.container_inserted = [](void* self, KrProfileId profile, std::size_t index,
                             const KrContainer* input) noexcept {
    return GuardContainer(self, [&](Shell& shell) {
      return Update(shell, profile, ContainerEdit::kCreate, input, index);
    });
  };
  ui.container_updated = [](void* self, KrProfileId profile,
                            const KrContainer* input) noexcept {
    return GuardContainer(self, [&](Shell& shell) {
      return Update(shell, profile, ContainerEdit::kUpdate, input, 0);
    });
  };
  ui.container_moved = [](void* self, KrProfileId profile, KrStr id,
                          std::size_t index) noexcept {
    return GuardContainer(self, [&](Shell& shell) {
      return EditById(shell, profile, ContainerEdit::kMove, id, index);
    });
  };
  ui.container_removed = [](void* self, KrProfileId profile,
                            KrStr id) noexcept {
    return GuardContainer(self, [&](Shell& shell) {
      return EditById(shell, profile, ContainerEdit::kRemove, id, 0);
    });
  };
  ui.upsert_runtime_container = [](void* self, KrProfileId profile,
                                   const KrContainer* input) noexcept {
    return GuardContainer(self, [&](Shell& shell) -> Result<void> {
      if (!profile)
        return Fail(ErrorCode::kInvalidArgument,
                    "Missing runtime container profile");
      auto entry = Decode(input);
      if (!entry)
        return std::unexpected(entry.error());
      shell.UpsertRuntimeContainer(ProfileId{profile}, std::move(*entry));
      return {};
    });
  };
  ui.set_tab_container = [](void* self, KrTabId tab, KrProfileId profile,
                            KrStr id) noexcept {
    return GuardContainer(self, [&](Shell& shell) -> Result<void> {
      if (!Valid(id))
        return Fail(ErrorCode::kInvalidArgument, "Invalid tab container id");
      return shell.SetTabContainer(TabId{tab}, ProfileId{profile}, Copy(id));
    });
  };
  ui.set_space_default_container = [](void* self, KrSpaceId space,
                                      KrProfileId profile, KrStr id) noexcept {
    return GuardContainer(self, [&](Shell& shell) -> Result<void> {
      if (!space || !profile || !Valid(id))
        return Fail(ErrorCode::kInvalidArgument,
                    "Invalid Space default container");
      shell.SetDefaultContainer(SpaceId{space}, ProfileId{profile}, Copy(id));
      return {};
    });
  };
}

bool BrowserPort::CanOpenContainerTab() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, new_tab_in_container) &&
         table_.new_tab_in_container;
}

bool BrowserPort::CanEditContainers() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, edit_container) &&
         table_.edit_container;
}

bool BrowserPort::CanSetDefaultContainer() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, set_space_default_container) &&
         table_.set_space_default_container;
}

void BrowserPort::RequestContainers(ProfileId profile) const {
  if (KR_HAS_SLOT(&table_, KrBrowser, request_containers) &&
      table_.request_containers)
    (void)table_.request_containers(table_.self, profile.value);
}

void BrowserPort::RequestDefaultContainer(SpaceId space) const {
  if (KR_HAS_SLOT(&table_, KrBrowser, request_space_default_container) &&
      table_.request_space_default_container)
    (void)table_.request_space_default_container(table_.self, space.value);
}

bool BrowserPort::EditContainer(ContainerEdit edit,
                                ProfileId profile,
                                const Container& value,
                                std::size_t index) const {
  const KrContainerEdit payload{.struct_size = sizeof(KrContainerEdit),
                                .profile = profile.value,
                                .kind = std::to_underlying(edit),
                                .id = ToKr(value.id),
                                .name = ToKr(value.name),
                                .icon = std::to_underlying(value.icon),
                                .color = value.color.argb,
                                .index = index};
  return CanEditContainers() &&
         table_.edit_container(table_.self, &payload) == KR_OK;
}

bool BrowserPort::SetDefaultContainer(SpaceId space,
                                      ProfileId profile,
                                      std::string_view id) const {
  return CanSetDefaultContainer() &&
         table_.set_space_default_container(table_.self, space.value,
                                            profile.value, ToKr(id)) == KR_OK;
}

void BrowserPort::NewTabInContainer(SpaceId space,
                                    ProfileId profile,
                                    std::string_view id) const {
  if (CanOpenContainerTab())
    (void)table_.new_tab_in_container(table_.self, space.value, profile.value,
                                      ToKr(id));
}

}  // namespace kr
