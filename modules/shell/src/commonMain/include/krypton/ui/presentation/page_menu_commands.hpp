#pragma once

#include <array>
#include <optional>

#include "krypton/ui/model/model.hpp"
#include "krypton/ui/model/ui_text.hpp"

namespace kr {
struct PageMenuCell {
  MenuIcon icon;
  const MenuItem* host_item = nullptr;
  std::optional<NavCommand> navigation;
  std::string_view default_shortcut;
  bool enabled = false;
};

using PageMenuCells = std::array<std::optional<PageMenuCell>, 6>;
inline constexpr std::array kPageMenuLabels{
    UiText::kBack,    UiText::kForward,  UiText::kMenuRefresh,
    UiText::kMenuCut, UiText::kMenuCopy, UiText::kMenuPaste};
[[nodiscard]] PageMenuCells PageMenuCommands(const MenuTree& tree) noexcept;
}  // namespace kr
