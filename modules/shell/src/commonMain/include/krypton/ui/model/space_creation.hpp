#pragma once

#include <cstdint>

#include "krypton/ui/core/color.hpp"

namespace kr {

struct SpaceCreationState {
  std::uint64_t interaction = 0;
};

struct SpaceCreationVm {
  std::uint64_t interaction = 0;
  Color accent;
};

}  // namespace kr
