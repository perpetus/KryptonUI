#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "krypton/ui/core/color.hpp"
#include "krypton/ui/core/ids.hpp"
#include "krypton/ui/core/result.hpp"

namespace kr {

enum class ContainerIcon : std::uint32_t {
  kPersonal,
  kWork,
  kShopping,
  kSocial,
  kEvents,
  kBanking,
  kStar,
  kTravel,
  kSchool,
  kPrivate,
  kMessaging
};
enum class ContainerEdit : std::uint32_t { kCreate, kUpdate, kRemove, kMove };

struct Container {
  std::string id, name;
  ContainerIcon icon = ContainerIcon::kPersonal;
  Color color;
  friend bool operator==(const Container&, const Container&) = default;
};

struct ContainerCatalog {
  bool available = false;
  std::vector<Container> entries;
};

struct ContainerKey {
  ProfileId profile;
  std::string id;
  friend auto operator<=>(const ContainerKey&, const ContainerKey&) = default;
};

class ContainerState {
 public:
  [[nodiscard]] Result<void> SetCatalog(ProfileId profile,
                                        ContainerCatalog catalog);
  [[nodiscard]] Result<void> EditCatalog(ProfileId profile,
                                         ContainerEdit edit,
                                         Container value,
                                         std::size_t index);
  void UpsertRuntime(ProfileId profile, Container value);
  void BindTab(TabId tab, ProfileId profile, std::string id);
  void ForgetTab(TabId tab);
  void SetDefault(SpaceId space, ProfileId profile, std::string id);
  void ForgetDefault(SpaceId space);
  void InvalidateMarkers();
  void InvalidateTab(TabId tab);
  [[nodiscard]] const ContainerCatalog* Catalog(ProfileId profile) const;
  [[nodiscard]] const Container* Find(ProfileId profile,
                                      std::string_view id) const;
  [[nodiscard]] std::string_view Default(SpaceId space,
                                         ProfileId profile) const;
  [[nodiscard]] Color Marker(TabId tab, SpaceId space, bool hide_default) const;
  [[nodiscard]] const auto& changed_tabs() const { return changed_tabs_; }
  void ClearChanges() { changed_tabs_.clear(); }

  ProfileId primary_profile;

 private:
  void Invalidate(const ContainerKey& key);
  void Retain(const ContainerKey& key, const Container& value);

  std::unordered_map<ProfileId, ContainerCatalog> catalogs_;
  std::map<ContainerKey, Container> runtime_;
  std::map<ContainerKey, std::unordered_set<TabId>> users_;
  std::unordered_map<TabId, ContainerKey> bindings_;
  std::unordered_map<SpaceId, ContainerKey> defaults_;
  std::unordered_set<TabId> changed_tabs_;
};

// UI symbols follow the engine enum. Unknown values use the person glyph.
[[nodiscard]] std::string_view ContainerGlyph(ContainerIcon icon) noexcept;

}  // namespace kr
