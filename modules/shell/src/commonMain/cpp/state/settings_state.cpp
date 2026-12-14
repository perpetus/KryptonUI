#include "krypton/ui/state/store.hpp"

namespace kr {
Result<void> Store::SetAppearancePrefs(
    const AppearancePrefs& prefs,
    bool icon_pack_editable,
    std::optional<std::string_view> interface_font) {
  if (prefs.flags.Has(AppearanceFlag::kMinimalMenus) &&
      prefs.flags.Has(AppearanceFlag::kNormalMenus))
    return Fail(ErrorCode::kInvalidArgument, "Conflicting menu density flags");
  if (prefs.scheme > ColorScheme::kDark ||
      prefs.menu_material > MenuMaterialKind::kAcrylicThin ||
      prefs.icon_pack > IconPack::kRadix ||
      prefs.glass_mode > GlassMode::kQuality)
    return Fail(ErrorCode::kInvalidArgument, "Invalid appearance preferences");
  auto effective = prefs;
  if (!IsNativeWindowMaterial(effective.window_material))
    effective.window_material = WindowMaterialKind::kSolid;
  effective.glass_mode = GlassMode::kOff;
  if (appearance_ != effective) {
    if (appearance_.flags.Has(AppearanceFlag::kHideShadows) !=
            effective.flags.Has(AppearanceFlag::kHideShadows) ||
        appearance_.customization.corners != effective.customization.corners ||
        appearance_.customization.rows != effective.customization.rows) {
      MarkDirty(Dirty::kLayout | Dirty::kTabs | Dirty::kLibrary);
    }
    appearance_ = effective;
    MarkDirty(Dirty::kSettings | Dirty::kTheme | Dirty::kTabPreview);
  }
  if (this->interface_font() != interface_font) {
    interface_font_ = interface_font
                          ? std::optional<std::string>(*interface_font)
                          : std::nullopt;
    MarkDirty(Dirty::kSettings);
  }
  if (ui_.settings.icon_pack_editable != icon_pack_editable) {
    ui_.settings.icon_pack_editable = icon_pack_editable;
    MarkDirty(Dirty::kSettings);
  }
  return {};
}
void Store::OpenSettings(SettingsSection section,
                         bool appearance_editable,
                         bool layout_editable) {
  auto& settings = ui_.settings;
  settings.open = true;
  settings.section = section;
  settings.appearance_editable = appearance_editable;
  settings.icon_pack_editable &= appearance_editable;
  settings.layout_editable = layout_editable;
  ++settings.open_serial;
  MarkDirty(Dirty::kSettings);
}
void Store::CloseSettings() {
  if (!ui_.settings.open)
    return;
  ui_.settings.open = false;
  MarkDirty(Dirty::kSettings);
}
void Store::SelectSettingsSection(SettingsSection section) {
  if (section == ui_.settings.section)
    return;
  ui_.settings.section = section;
  MarkDirty(Dirty::kSettings);
}
void Store::SetSettingsNavigationCollapsed(bool collapsed) {
  ui_.settings.navigation_collapsed = collapsed;
  MarkDirty(Dirty::kSettings);
}
}  // namespace kr
