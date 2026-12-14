#include "krypton/ui/presentation/menu_icons.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "krypton/ui/design/icon_roles.generated.hpp"
#include "krypton/ui/presentation/menu_glyph_roles.hpp"

namespace kr {
namespace {
using Role = design::icon_packs::IconRole;

struct MenuIconEntry {
  MenuKind kind;
  std::int32_t source_command;
  MenuIcon icon;
  std::string_view element = {};
};

// Source menu-model IDs, before the transport remaps them for dispatch.
// Site tools includes its overflow submenu. The action range below is
// scoped to the translation action because other action menus use local IDs.
constexpr std::uint64_t kTranslateAction = std::uint64_t{7} << 56;
constexpr MenuIconEntry kHostIcons[] = {
    {MenuKind::kPage, 35011, {Role::kCast}},  // IDC_ROUTE_MEDIA
    {MenuKind::kPage,
     41107,
     {Role::kTextGrammarCheckmark}},  // IDC_CHECK_SPELLING_WHILE_TYPING
    {MenuKind::kPage,
     41110,
     {Role::kTextGrammarCheckmark}},  // IDC_SPELLCHECK_ADD_TO_DICTIONARY
    {MenuKind::kPage,
     41111,
     {Role::kLocalLanguage}},  // IDC_SPELLCHECK_MULTI_LINGUAL
    {MenuKind::kPage,
     50108,
     {Role::kTab}},  // IDC_CONTENT_CONTEXT_OPENLINKINPROFILE
    {MenuKind::kPage,
     50109,
     {Role::kTab}},  // IDC_CONTENT_CONTEXT_OPENLINKBOOKMARKAPP
    {MenuKind::kPage, 50126, {Role::kImage}},  // IDC_CONTENT_CONTEXT_LOAD_IMAGE
    {MenuKind::kPage,
     50129,
     {Role::kFilmstrip},
     "kVideoFrameSubmenuItem"},  // IDC_CONTENT_CONTEXT_VIDEO_FRAME
    {MenuKind::kPage,
     50130,
     {Role::kSaveImage}},  // IDC_CONTENT_CONTEXT_SAVEVIDEOFRAMEAS
    {MenuKind::kPage,
     50131,
     {Role::kDownload}},  // IDC_CONTENT_CONTEXT_SAVEAVAS
    {MenuKind::kPage,
     50132,
     {Role::kLink}},  // IDC_CONTENT_CONTEXT_COPYAVLOCATION
    {MenuKind::kPage,
     50133,
     {Role::kImageCopy}},  // IDC_CONTENT_CONTEXT_COPYVIDEOFRAME
    {MenuKind::kPage, 50136, {Role::kTab}},  // IDC_CONTENT_CONTEXT_OPENAVNEWTAB
    {MenuKind::kPage,
     50137,
     {Role::kPictureInPicture}},  // IDC_CONTENT_CONTEXT_PICTUREINPICTURE
    {MenuKind::kPage,
     50140,
     {Role::kArrowRepeatAll}},                   // IDC_CONTENT_CONTEXT_LOOP
    {MenuKind::kPage, 50141, {Role::kOptions}},  // IDC_CONTENT_CONTEXT_CONTROLS
    {MenuKind::kPage,
     50142,
     {Role::kArrowRotateClockwise}},  // IDC_CONTENT_CONTEXT_ROTATECW
    {MenuKind::kPage,
     50143,
     {Role::kArrowRotateCounterclockwise}},  // IDC_CONTENT_CONTEXT_ROTATECCW
    {MenuKind::kPage,
     50149,
     {Role::kClipboardPaste}},  // IDC_CONTENT_CONTEXT_FORCE_PASTE
    {MenuKind::kPage,
     50164,
     {Role::kLocalLanguage}},  // IDC_CONTENT_CONTEXT_LANGUAGE_SETTINGS
    {MenuKind::kPage,
     50167,
     {Role::kTextGrammarCheckmark}},  // IDC_CONTENT_CONTEXT_SPELLING_SUGGESTION
    {MenuKind::kPage,
     50169,
     {Role::kBookOpen}},  // IDC_CONTENT_CONTEXT_OPEN_IN_READING_MODE
    {MenuKind::kPage,
     50170,
     {Role::kSave}},  // IDC_CONTENT_CONTEXT_SAVEPLUGINAS
    {MenuKind::kPage,
     50171,
     {Role::kCommand}},  // IDC_CONTENT_CONTEXT_INSPECTBACKGROUNDPAGE
    {MenuKind::kPage,
     50172,
     {Role::kReload}},  // IDC_CONTENT_CONTEXT_RELOAD_PACKAGED_APP
    {MenuKind::kPage,
     50173,
     {Role::kReload}},  // IDC_CONTENT_CONTEXT_RESTART_PACKAGED_APP
    {MenuKind::kPage,
     50177,
     {Role::kClose}},  // IDC_CONTENT_CONTEXT_EXIT_FULLSCREEN
    {MenuKind::kPage,
     50179,
     {Role::kLocalLanguage}},  // IDC_CONTENT_CONTEXT_PARTIAL_TRANSLATE
    {MenuKind::kPage,
     50180,
     {Role::kReload}},  // IDC_CONTENT_CONTEXT_RELOADFRAME
    {MenuKind::kPage,
     50181,
     {Role::kCommand}},  // IDC_CONTENT_CONTEXT_VIEWFRAMESOURCE
    {MenuKind::kPage,
     50183,
     {Role::kSave}},  // IDC_CONTENT_CONTEXT_SAVE_TO_MEMORY_BANKS
    {MenuKind::kPage, 50190, {Role::kLink}},  // IDC_CONTENT_CONTEXT_GOTOURL
    {MenuKind::kPage,
     50191,
     {Role::kSearch}},  // IDC_CONTENT_CONTEXT_SEARCHWEBFOR
    {MenuKind::kPage,
     50195,
     {Role::kPlay}},  // IDC_CONTENT_CONTEXT_LISTEN_TO_THIS_PAGE
    {MenuKind::kPage, 50220, {Role::kEmoji}},  // IDC_CONTENT_CONTEXT_EMOJI
    {MenuKind::kPage, 50230, {Role::kMore}},   // IDC_CONTEXT_COMPOSE
    {MenuKind::kPage,
     50232,
     {Role::kReload}},  // IDC_CONTENT_CONTEXT_RELOAD_GLIC
    {MenuKind::kPage,
     50233,
     {Role::kArchive}},  // IDC_CONTENT_CONTEXT_ARCHIVE_GLIC
    {MenuKind::kPage,
     51037,
     {Role::kClipboardPaste}},  // IDC_CONTENT_PASTE_FROM_CLIPBOARD
    {MenuKind::kPage,
     52200,
     {Role::kSettings}},  // IDC_CONTENT_CONTEXT_PROTOCOL_HANDLER_SETTINGS
    {MenuKind::kPage, 53251, {Role::kClosedCaption}},  // IDC_LIVE_CAPTION
    {MenuKind::kPage, 57316, {Role::kTab}},  // IDC_CONTENT_CONTEXT_OPENLINKWITH
    {MenuKind::kPage,
     57329,
     {Role::kTextProofingTools}},  // kSubMenuPlaceholder
    {MenuKind::kApp,
     57336,
     {Role::kPerson},
     "kProfileMenuItem"},                         // kProfileMenuPlaceholder
    {MenuKind::kPage, 56353, {Role::kArchive}},   // kOpenInContainer
    {MenuKind::kPage, 56354, {Role::kTab}},       // kOpenWithoutContainer
    {MenuKind::kPage, 56454, {Role::kSettings}},  // kManageContainers
    {MenuKind::kPage, 56458, {Role::kAdd}},       // kNewTemporaryContainer
    {MenuKind::kApp, 34031, {Role::kExit}},       // IDC_EXIT
    {MenuKind::kApp,
     0x4b520008,
     {Role::kWindowArrowUp}},                  // kShortcutQuickWindow
    {MenuKind::kApp, 57342, {Role::kZoomIn}},  // kZoomMenuPlaceholder
    {MenuKind::kApp, 57343, {Role::kEdit}},    // kEditMenuPlaceholder
    {MenuKind::kDownload,
     0,
     {Role::kFolder}},  // DownloadCommands::SHOW_IN_FOLDER
    {MenuKind::kDownload,
     1,
     {Role::kArrowDownload}},  // DownloadCommands::OPEN_WHEN_COMPLETE
    {MenuKind::kDownload,
     3,
     {Role::kArrowExportUp}},  // DownloadCommands::PLATFORM_OPEN
    {MenuKind::kDownload, 4, {Role::kClose}},   // DownloadCommands::CANCEL
    {MenuKind::kDownload, 5, {Role::kPause}},   // DownloadCommands::PAUSE
    {MenuKind::kDownload, 6, {Role::kPlay}},    // DownloadCommands::RESUME
    {MenuKind::kDownload, 7, {Role::kDelete}},  // DownloadCommands::DISCARD
    {MenuKind::kDownload,
     8,
     {Role::kShieldCheckmark}},  // DownloadCommands::KEEP
    {MenuKind::kDownload,
     9,
     {Role::kInfo}},  // DownloadCommands::LEARN_MORE_SCANNING
    {MenuKind::kDownload,
     10,
     {Role::kInfo}},  // DownloadCommands::LEARN_MORE_INTERRUPTED
    {MenuKind::kDownload,
     11,
     {Role::kInfo}},  // DownloadCommands::LEARN_MORE_INSECURE_DOWNLOAD
    {MenuKind::kDownload,
     15,
     {Role::kShieldCheckmark}},  // DownloadCommands::DEEP_SCAN
    {MenuKind::kDownload,
     20,
     {Role::kShieldError}},  // DownloadCommands::BYPASS_DEEP_SCANNING_AND_OPEN
    {MenuKind::kDownload, 23, {Role::kLink}},  // DownloadCommands::OPEN_WITH
    {MenuKind::kDownload, 0x4b530001, {Role::kDownload}},  // kRecycleDownload
    {MenuKind::kLibraryItem, 1, {Role::kFolder}},          // kOpen
    {MenuKind::kLibraryItem, 2, {Role::kDelete}},          // kRemove
    {MenuKind::kSecurity, 0x6b00001b, {Role::kGlobe}},     // kRelatedSites
    {MenuKind::kSiteData, 0x6c000000, {Role::kFile}},      // kPageActions
    {MenuKind::kSiteData,
     0x6c000002,
     {Role::kLayoutCellFour}},                           // kExtensionsGrid
    {MenuKind::kSiteData, 0x6c000010, {Role::kColor}},   // kAddToEasel
    {MenuKind::kSiteData, 0x6c000011, {Role::kColor}},   // kEaselArea
    {MenuKind::kSiteData, 0x6c000013, {Role::kColor}},   // kEaselFullPage
    {MenuKind::kSiteData, 0x6c200000, {Role::kDelete}},  // kClearSiteData
    {MenuKind::kSiteData,
     0x6c200001,
     {Role::kPlugPuzzle}},  // kManageExtensions
    {MenuKind::kSiteData, 0x6c200002, {Role::kPlugPuzzle}},  // kAddExtensions
    {MenuKind::kSiteData, 0x6c200003, {Role::kSettings}},    // kAllSiteSettings
    {MenuKind::kSiteData,
     0x6c200004,
     {Role::kDelete}},                                  // kConfirmClearSiteData
    {MenuKind::kSiteData, 0x6c200005, {Role::kClose}},  // kCancel
    {MenuKind::kTab,
     4,
     {Role::kTabDesktopMultiple}},  // TabStripModel::CommandCloseOtherTabs
    {MenuKind::kTab,
     5,
     {Role::kTabDesktopMultiple}},  // TabStripModel::CommandCloseTabsToRight
    {MenuKind::kTab,
     6,
     {Role::kTabDesktopMultiple}},  // TabStripModel::CommandCloseTabsToLeft
    {MenuKind::kTab, 12, {Role::kAdd}},  // TabStripModel::CommandAddToNewGroup
    {MenuKind::kTab,
     13,
     {Role::kAdd}},  // TabStripModel::CommandAddToExistingGroup
    {MenuKind::kTab,
     18,
     {Role::kDelete}},  // TabStripModel::CommandRemoveFromGroup
    {MenuKind::kTab,
     19,
     {Role::kWindowArrowUp}},  // TabStripModel::CommandMoveToExistingWindow
    {MenuKind::kTab, 21, {Role::kCopy}},   // TabStripModel::CommandCopyURL
    {MenuKind::kTab, 23, {Role::kClose}},  // TabStripModel::CommandCloseAllTabs
    {MenuKind::kTab,
     24,
     {Role::kSidebar, true}},  // TabStripModel::CommandToggleVertical
    {MenuKind::kTab, 28, {Role::kShare}},  // TabStripModel::CommandGlicUnshare
    {MenuKind::kTab,
     32,
     {Role::kTarget}},  // TabStripModel::CommandToggleFocusGroup
    {MenuKind::kTab,
     35,
     {Role::kPin}},  // TabStripModel::CommandReturnToPinnedUrl
    {MenuKind::kTab,
     36,
     {Role::kPin}},  // TabStripModel::CommandUseCurrentUrlAsPinnedUrl
    {MenuKind::kTab, 56353, {Role::kArchive}},     // kOpenInContainer
    {MenuKind::kTab, 56354, {Role::kTab}},         // kOpenWithoutContainer
    {MenuKind::kTab, 56454, {Role::kSettings}},    // kManageContainers
    {MenuKind::kTab, 56458, {Role::kAdd}},         // kNewTemporaryContainer
    {MenuKind::kTab, 0x6d620000, {Role::kImage}},  // kChangeTabIcon
    {MenuKind::kTab, 0x6d630000, {Role::kWeatherMoon}},  // kSleepTab
    {MenuKind::kTab,
     0x6f000000,
     {Role::kBookmark}},  // WorkspaceTabMenuModel::kEssential
    {MenuKind::kAction, 41000, {Role::kLocalLanguage}},  // kHeading
    {MenuKind::kAction, 41002, {Role::kLocalLanguage}},  // kSourceMenu
    {MenuKind::kAction, 41003, {Role::kLocalLanguage}},  // kTargetMenu
    {MenuKind::kAction, 41005, {Role::kLocalLanguage}},  // kTranslate
    {MenuKind::kAction, 41006, {Role::kLocalLanguage}},  // kOriginal
    {MenuKind::kAction, 41007, {Role::kLocalLanguage}},  // kAlways
    {MenuKind::kAction, 41008, {Role::kLocalLanguage}},  // kNeverLanguage
    {MenuKind::kAction, 41009, {Role::kLocalLanguage}},  // kNeverSite
    {MenuKind::kAction, 41010, {Role::kLocalLanguage}},  // kManageLanguages
    {MenuKind::kAction, 41012, {Role::kLocalLanguage}},  // kSourceCaption
    {MenuKind::kAction, 41013, {Role::kLocalLanguage}},  // kTargetCaption
    {MenuKind::kAction, 41015, {Role::kClose}},          // kNotNow
};
}  // namespace

void ResolveMenuIcons(MenuTree& tree, MenuKind kind, std::uint64_t target) {
  const bool match_metadata =
      kind != MenuKind::kAction || target == kTranslateAction;
  for (auto& menu : tree.menus) {
    for (auto& item : menu) {
      if (item.type == MenuItemType::kSeparator)
        continue;
      if (match_metadata && item.metadata) {
        const auto& source = *item.metadata;
        const auto found =
            std::ranges::find_if(kHostIcons, [&](const auto& entry) {
              return entry.kind == kind &&
                     entry.source_command == source.source_command_id;
            });
        if (found != std::end(kHostIcons)) {
          item.role_icon = found->icon;
        } else if (!source.element_identifier.empty()) {
          const auto element =
              std::ranges::find_if(kHostIcons, [&](const auto& entry) {
                return entry.kind == kind &&
                       entry.element == source.element_identifier;
              });
          if (element != std::end(kHostIcons))
            item.role_icon = element->icon;
        }
      }
      if (!item.role_icon)
        item.role_icon = HostMenuGlyphRole(item.glyph);
    }
  }
}

namespace {
// The host's workspace menu numbers its switch rows from this id, in catalog
// order. Spaces are published in the same order.
constexpr std::int32_t kFirstWorkspaceCommand = 100;

// Host labels double a literal ampersand.
bool SameSpaceName(std::string_view label, std::string_view name) noexcept {
  std::size_t at = 0;
  for (std::size_t i = 0; i < label.size(); ++i, ++at) {
    if (label[i] == '&' && i + 1 < label.size() && label[i + 1] == '&')
      ++i;
    if (at >= name.size() || label[i] != name[at])
      return false;
  }
  return at == name.size();
}
}  // namespace

void ResolveSpaceMenuIcons(MenuTree& tree, std::span<const Space> spaces) {
  if (tree.menus.empty())
    return;
  for (auto& item : tree.menus.front()) {
    if (item.type != MenuItemType::kRadio || !item.metadata)
      continue;
    const auto index =
        static_cast<std::int64_t>(item.metadata->source_command_id) -
        kFirstWorkspaceCommand;
    if (index < 0 || index >= static_cast<std::int64_t>(spaces.size()))
      continue;
    const auto& space = spaces[static_cast<std::size_t>(index)];
    if (!SameSpaceName(item.label, space.name))
      continue;
    // A Space without its own symbol or emoji shows the pack's home icon.
    item.glyph = space.glyph;
    item.role_icon = space.glyph.empty() ? std::optional{MenuIcon{Role::kHome}}
                                         : std::nullopt;
  }
}

std::optional<MenuIcon> FolderMenuIcon(UiText label) noexcept {
  constexpr std::pair<UiText, Role> icons[] = {
      {UiText::kNewTab, Role::kTab},
      {UiText::kNewSubfolder, Role::kFolder},
      {UiText::kRenameFolder, Role::kFolder},
      {UiText::kLiveFolderSettings, Role::kFolder},
      {UiText::kRefreshLiveFolder, Role::kReload},
      {UiText::kRestoreLiveItems, Role::kClose},
      {UiText::kMoveFolderToRoot, Role::kFolder},
      {UiText::kMoveFolderWorkspace, Role::kApps},
      {UiText::kUnpackFolder, Role::kFolder},
      {UiText::kDeleteFolder, Role::kDelete},
      {UiText::kLiveFolderMenu, Role::kFolder},
      {UiText::kMoveFolderMenu, Role::kFolder},
      {UiText::kLiveFolderSignIn, Role::kPerson},
  };
  const auto found =
      std::ranges::find(icons, label, &std::pair<UiText, Role>::first);
  if (found == std::end(icons))
    return std::nullopt;
  return MenuIcon{found->second};
}
}  // namespace kr
