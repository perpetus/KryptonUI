#pragma once

#include "krypton/ui/model/model.hpp"
#include "krypton/ui/model/ui_text.hpp"

namespace kr {
void ResolveMenuIcons(MenuTree& tree, MenuKind kind, std::uint64_t target);
[[nodiscard]] std::optional<MenuIcon> FolderMenuIcon(UiText label) noexcept;
}  // namespace kr
