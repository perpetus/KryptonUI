#include "krypton/ui/presentation/menu_glyph_roles.hpp"

#include <algorithm>

#include "krypton/ui/design/icon_roles.generated.hpp"

namespace kr {
std::optional<MenuIcon> HostMenuGlyphRole(std::string_view glyph) {
  using Role = design::icon_packs::IconRole;
  struct Mapping {
    std::string_view glyph;
    MenuIcon icon;
  };
  // Host command glyphs are a compatibility input. Menu art and arbitrary
  // glyph strings do not run through this lookup.
  constexpr Mapping mapped[] = {
      {"\uE70B", {Role::kEdit}},  // New note
      {"\uE70F", {Role::kEdit}},  // Rename
      {"\uE710", {Role::kAdd}},
      {"\uE712", {Role::kMore}},
      {"\uE713", {Role::kSettings}},
      {"\uE718", {Role::kPin}},
      {"\uE71B", {Role::kLink}},
      {"\uE721", {Role::kSearch}},
      {"\uE722", {Role::kScreenshot}},
      {"\uE72A", {Role::kForward, true}},
      {"\uE72B", {Role::kBack, true}},
      {"\uE72C", {Role::kReload}},
      {"\uE72D", {Role::kShare}},
      {"\uE72E", {Role::kLock}},
      {"\uE734", {Role::kBookmark}},
      {"\uE738", {Role::kRemove}},
      {"\uE739", {Role::kRoundedSquare}},
      {"\uE73F", {Role::kFullScreen}},
      {"\uE740", {Role::kFullScreen}},
      {"\uE749", {Role::kPrinter}},
      {"\uE74D", {Role::kDelete}},
      {"\uE74E", {Role::kSave}},
      {"\uE74F", {Role::kSpeakerOff}},
      {"\uE767", {Role::kSpeaker}},
      {"\uE771", {Role::kSparkles}},
      {"\uE777", {Role::kReload}},
      {"\uE77F", {Role::kClipboardPaste}},
      {"\uE783", {Role::kWarning}},
      {"\uE78B", {Role::kNewWindow}},
      {"\uE790", {Role::kColor}},
      {"\uE7A6", {Role::kRedo, true}},
      {"\uE7A7", {Role::kUndo, true}},
      {"\uE7C3", {Role::kWindowArrowUp}},
      {"\uE7C5", {Role::kCrop}},
      {"\uE7F4", {Role::kDatabase}},
      {"\uE81C", {Role::kHistory}},
      {"\uE88E", {Role::kUsb}},
      {"\uE890", {Role::kIncognito}},
      {"\uE896", {Role::kDownload}},
      {"\uE897", {Role::kInfo}},
      {"\uE89A", {Role::kSplit}},
      {"\uE89F", {Role::kSidebar, true}},
      {"\uE8A0", {Role::kPanelRight}},
      {"\uE8A1", {Role::kNewWindow}},
      {"\uE8A4", {Role::kBookOpen}},
      {"\uE8A5", {Role::kTab}},
      {"\uE8A7", {Role::kLayoutCellFour}},
      {"\uE8A9", {Role::kLayoutRows}},
      {"\uE8AB", {Role::kApps}},
      {"\uE8AC", {Role::kEdit}},
      {"\uE8B3", {Role::kSelect}},
      {"\uE8BB", {Role::kClose}},
      {"\uE8C6", {Role::kCut}},
      {"\uE8C8", {Role::kCopy}},
      {"\uE8D7", {Role::kPassword}},
      {"\uE8DE", {Role::kFolder}},
      {"\uE8E3", {Role::kWindowTop}},
      {"\uE8F4", {Role::kFolderAdd}},
      {"\uE90A", {Role::kChat}},
      {"\uE90C", {Role::kSidebar}},
      {"\uE90D", {Role::kPanelRight}},
      {"\uE921", {Role::kWindowTop}},
      {"\uE943", {Role::kTerminal}},
      {"\uE946", {Role::kInfo}},
      {"\uE99C", {Role::kSidebar}},
      {"\uE9D9", {Role::kGraph}},
      {"\uEA18", {Role::kShieldCheckmark}},
      {"\uEA86", {Role::kPlugPuzzle}},
      {"\uEC87", {Role::kImage}},
      {"\uF0E2", {Role::kLayoutCellFour}},
      {"\uF2B7", {Role::kLocalLanguage}},
  };
  if (glyph.empty())
    return std::nullopt;
  const auto found = std::ranges::find(mapped, glyph, &Mapping::glyph);
  return found != std::end(mapped) ? std::optional{found->icon} : std::nullopt;
}
}  // namespace kr
