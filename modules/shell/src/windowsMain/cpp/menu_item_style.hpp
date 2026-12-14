#pragma once

#include "xaml_factory.hpp"

namespace kr::win {
class IconSet;
[[nodiscard]] controls::PathIcon MakeMenuPathIcon(IconSet& icons,
                                                  MenuIcon role);
// Keep native MenuFlyout command, toggle, radio and submenu behavior; only
// replace the visual layout so command icons lead and selection marks trail.
[[nodiscard]] xaml::Controls::ControlTemplate
MenuItemTemplate(bool submenu, bool checkable, MenuDensity density);
void SetMenuItemResources(const controls::Control& control,
                          MenuDensity density);
void SetMenuSeparatorResources(const controls::MenuFlyoutSeparator& item,
                               MenuDensity density);
void SetNativeMenuDensity(const controls::MenuFlyout& menu,
                          MenuDensity density);
}  // namespace kr::win
