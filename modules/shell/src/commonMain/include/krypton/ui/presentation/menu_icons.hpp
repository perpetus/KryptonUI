#pragma once

#include <span>

#include "krypton/ui/model/model.hpp"
#include "krypton/ui/model/ui_text.hpp"

namespace kr {
void ResolveMenuIcons(MenuTree& tree, MenuKind kind, std::uint64_t target);
// Workspace switcher rows show each Space's own icon, as the sidebar does.
void ResolveSpaceMenuIcons(MenuTree& tree, std::span<const Space> spaces);
[[nodiscard]] std::optional<MenuIcon> FolderMenuIcon(UiText label) noexcept;
}  // namespace kr
