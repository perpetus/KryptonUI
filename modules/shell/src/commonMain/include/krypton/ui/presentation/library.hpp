#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "krypton/ui/core/color.hpp"
#include "krypton/ui/model/library.hpp"
#include "krypton/ui/model/ui_text.hpp"

namespace kr {
class Store;
class LibrarySpacesPresenter;
struct LibrarySpaceVm;
struct LibrarySpaceRowVm;
struct ThemeVm;

struct DownloadVm {
  DownloadId id;
  std::string_view file_name;
  std::string_view status;  // "Opens when finished" replaces the host's
  ImageId icon;
  float progress = 0;
  bool pending = false;  // badge draws the progress ring
  bool progress_known = false;
  bool can_cancel = false;
  bool can_show = false;
  bool can_remove = false;
  bool can_open = false;
  std::string_view drag_path;
  DownloadFileGroup file_group = DownloadFileGroup::kOther;
  std::int64_t time_ms = 0;
  std::string_view source_host;
};
struct LibraryMediaFolderVm {
  std::string_view key, name;
};

struct MediaCardVm {
  MediaId id;
  TabId tab;
  std::string_view title, artist;
  ImageId icon;
  double position = 0, duration = 0, playback_rate = 1;
  bool playing = false, muted = false, sharing = false;
  bool can_play_pause = false, can_previous = false, can_next = false;
  bool can_seek = false, can_picture_in_picture = false;
  bool microphone_muted = false, camera_muted = false;
  bool can_toggle_microphone = false, can_toggle_camera = false;
  bool position_visible = false;
};

enum class LibraryRowKind : std::uint8_t {
  kHeading,
  kDownload,
  kItem,
  kSpace,
  kTab
};

// One row or tile of the open section, keyed so native rows can be reused.
struct LibraryRowVm {
  LibraryRowKind kind = LibraryRowKind::kItem;
  std::uint64_t key = 0;
  std::string_view title, subtitle, glyph;
  ImageId image;
  Color color;
  const DownloadVm* download = nullptr;
  LibraryItemId item;
  SpaceId space;
  TabId tab;
  bool active = false, video = false, file = false, enabled = false;
};

// Theme-derived colors, mixed from the active Space's primary
// (workspace) color.
struct LibraryPaletteVm {
  Color accent;       // primary action background
  Color accent_text;  // white
  Color card;         // card background
  Color card_outline;
  Color badge;        // pending download badge fill
  Color badge_track;  // pending download badge border and ring track
  Color progress;     // media progress and thumb
  Color opt_in;
  Color opt_in_border;
  Color icon;       // sprite strokes
  Color icon_fill;  // active sprite fills
  // currentColor mixes: tiles, tiles on hover, rail tabs on hover, active.
  Color pill, pill_hover, tab_hover, tab_active;
};

struct LibraryVm {
  bool open = false;
  LibrarySection section = LibrarySection::kHistory;
  std::span<const LibrarySection> sections;  // sidebar rail order
  std::span<const DownloadVm> stack;         // newest four, oldest first
  bool downloading = false;                  // the newest download is pending
  float download_progress = 0;
  std::uint64_t download_start_serial = 0;
  std::span<const MediaCardVm> media;   // shown cards, front first
  std::span<const LibraryRowVm> rows;   // list sections
  std::span<const LibraryRowVm> tiles;  // media grid
  bool media_opt_in = false;            // media section asks to be enabled
  bool loading = false;
  UiText empty = UiText::kCount;  // kCount: the section has content
  std::string_view query;
  const LibraryHistoryState* history = nullptr;
  const LibraryConfirmation* confirmation = nullptr;
  LibraryCapabilities capabilities;
  LibraryWhen when = LibraryWhen::kAnyTime;
  std::optional<DownloadFileGroup> download_group;
  std::string_view media_folder;
  std::span<const LibraryMediaFolderVm> media_folders;
  std::span<const LibrarySpaceVm> spaces;
  std::span<const LibrarySpaceRowVm> space_rows;
  float spaces_width = 0;
  const RoutingEditorState* routing_editor = nullptr;
  float routing_form_max_height = 0;
  LibraryPaletteVm palette;
  std::uint64_t revision = 0;
};

[[nodiscard]] UiText LibrarySectionText(LibrarySection section) noexcept;
// Primary action: the primary color with its OKLCH lightness
// clamped for the scheme.
[[nodiscard]] Color AccentButtonColor(Color primary, bool dark) noexcept;
// The same color with its OKLCH lightness clamped to [low, high].
[[nodiscard]] Color ClampLightness(Color color, float low, float high) noexcept;
// Elapsed time: m:ss, or h:mm:ss from an hour.
[[nodiscard]] std::string FormatMediaTime(double seconds);

// Which Store domains changed since the last render.
struct LibraryChanges {
  bool library = false, tabs = false, spaces = false, theme = false,
       text = false;
};

class LibraryPresenter {
 public:
  LibraryPresenter();
  ~LibraryPresenter();
  void Present(const Store& store,
               const ThemeVm& theme,
               LibraryChanges changed,
               LibraryVm& out);

 private:
  void PresentDownloads(const LibraryState& state, UiTextView text);
  void PresentMedia(const Store& store);
  void PresentSection(const Store& store, LibraryVm& out);

  std::vector<DownloadVm> downloads_;  // host order, newest last
  std::vector<MediaCardVm> media_;
  std::vector<LibraryRowVm> rows_, tiles_;
  std::vector<LibrarySection> sections_;
  std::vector<LibraryMediaFolderVm> media_folders_;
  std::unordered_map<std::int64_t, std::string> date_labels_;
  std::int64_t today_ = 0;
  std::unique_ptr<LibrarySpacesPresenter> spaces_;
  std::uint64_t revision_ = ~std::uint64_t{0};
  bool horizontal_ = false;
};
}  // namespace kr
