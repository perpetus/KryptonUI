#pragma once
#include <string_view>

#include "krypton/ui/design/icon_roles.generated.hpp"
#include "krypton/ui/model/browser_tools.hpp"
namespace kr::win {
[[nodiscard]] constexpr design::icon_packs::IconRole PermissionIconRole(
    PermissionKind kind) noexcept {
  using Role = design::icon_packs::IconRole;
  switch (kind) {
    case PermissionKind::kLocation:
      return Role::kLocation;
    case PermissionKind::kCamera:
      return Role::kCamera;
    case PermissionKind::kMicrophone:
      return Role::kMicrophone;
    case PermissionKind::kNotifications:
      return Role::kNotifications;
    case PermissionKind::kClipboard:
      return Role::kClipboardPaste;
    case PermissionKind::kSound:
      return Role::kSpeaker;
    case PermissionKind::kUsb:
      return Role::kUsb;
    case PermissionKind::kBluetooth:
      return Role::kBluetooth;
    default:
      return Role::kSettings;
  }
}

[[nodiscard]] constexpr design::icon_packs::IconRole TaskIconRole(
    TaskCategory category) noexcept {
  using Role = design::icon_packs::IconRole;
  return category == TaskCategory::kExtension ? Role::kPlugPuzzle
         : category == TaskCategory::kBrowser ? Role::kWindowTop
                                              : Role::kTab;
}
}  // namespace kr::win
