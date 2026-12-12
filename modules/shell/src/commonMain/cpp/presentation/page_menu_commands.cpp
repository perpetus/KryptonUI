#include "krypton/ui/presentation/page_menu_commands.hpp"

#include <algorithm>

#include "krypton/ui/design/icon_roles.generated.hpp"

namespace kr {
PageMenuCells PageMenuCommands(const MenuTree& tree) noexcept {
  using Role = design::icon_packs::IconRole;
  struct Command {
    std::int32_t source_id;
    PageMenuCell cell;
  };
  // Stable page command IDs, before the host assigns request-local IDs.
  constexpr std::array commands{
      Command{33000,
              {{Role::kBack, true}, nullptr, NavCommand::kBack, "Alt+Left"}},
      Command{
          33001,
          {{Role::kForward, true}, nullptr, NavCommand::kForward, "Alt+Right"}},
      Command{33002, {{Role::kReload}, nullptr, NavCommand::kReload, "Ctrl+R"}},
      Command{36000, {{Role::kCut}, nullptr, {}, "Ctrl+X"}},
      Command{36001, {{Role::kCopy}, nullptr, {}, "Ctrl+C"}},
      Command{36003, {{Role::kClipboardPaste}, nullptr, {}, "Ctrl+V"}},
  };
  PageMenuCells result;
  if (!tree.page_context || tree.menus.empty())
    return result;

  for (std::size_t i = 0; i < commands.size(); ++i) {
    const auto& command = commands[i];
    const auto found =
        std::ranges::find_if(tree.menus.front(), [&](const MenuItem& item) {
          return item.IsVisible() && item.type == MenuItemType::kCommand &&
                 item.metadata &&
                 item.metadata->source_command_id == command.source_id;
        });
    auto cell = command.cell;
    const bool navigation = i < 3;
    if (found != tree.menus.front().end() &&
        (i != 2 || tree.page_navigation_safe)) {
      cell.host_item = &*found;
      cell.enabled = found->enabled;
    } else if (navigation && tree.page_navigation_safe) {
      cell.enabled = i == 0   ? tree.page_can_go_back
                     : i == 1 ? tree.page_can_go_forward
                              : true;
    } else {
      continue;
    }
    result[i] = cell;
  }
  return result;
}
}  // namespace kr
