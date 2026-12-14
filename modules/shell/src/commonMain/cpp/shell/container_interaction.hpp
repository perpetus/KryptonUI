#pragma once

#include <optional>

#include "krypton/ui/model/containers.hpp"

namespace kr {

struct ContainerInteraction {
  struct PendingCreate {
    SpaceId origin, candidate;
    ContainerKey choice;
    std::string name, glyph;
    Color color;
    bool posted = false;
    std::unordered_set<SpaceId> existing;
  };
  struct Menu {
    std::uint32_t request = 0;
    SpaceId space;
    ProfileId profile;
    std::vector<std::string> ids;
    std::optional<std::size_t> selected;
  };

  ContainerKey draft;
  std::uint64_t create_generation = 0;
  std::optional<PendingCreate> pending;
  std::optional<Menu> menu;
};

}  // namespace kr
