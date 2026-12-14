#include "krypton/ui/presentation/library.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#include "krypton/ui/design/library_spaces.generated.hpp"
#include "krypton/ui/design/tokens.hpp"
#include "krypton/ui/layout/horizontal_layout.hpp"
#include "krypton/ui/platform/library_calendar.hpp"
#include "krypton/ui/presentation/library_dates.hpp"
#include "krypton/ui/presentation/library_search.hpp"
#include "krypton/ui/presentation/library_spaces.hpp"
#include "krypton/ui/presentation/view_model.hpp"
#include "krypton/ui/state/store.hpp"

namespace kr {
namespace {
constexpr auto& kLibrary = design::kTokens.library;
constexpr auto& kMediaTokens = design::kTokens.media_controls;

bool ItemMatches(const LibraryItem& item, std::string_view query) noexcept {
  return LibrarySearchMatches(item.title, query) ||
         LibrarySearchMatches(item.subtitle, query) ||
         LibrarySearchMatches(item.group, query);
}

[[nodiscard]] float ToLinear(std::uint8_t channel) noexcept {
  const float c = static_cast<float>(channel) / 255.0f;
  return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

[[nodiscard]] std::uint8_t FromLinear(float c) noexcept {
  c = std::clamp(c, 0.0f, 1.0f);
  const float encoded =
      c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1 / 2.4f) - 0.055f;
  return static_cast<std::uint8_t>(std::lround(encoded * 255.0f));
}

// Keys keep native rows stable across renders: the kind in the top byte, the
// host id (or position, for headings) below it.
[[nodiscard]] std::uint64_t RowKey(LibraryRowKind kind,
                                   std::uint64_t value) noexcept {
  return static_cast<std::uint64_t>(kind) << 56 |
         (value & 0x00FF'FFFF'FFFF'FFFFull);
}

[[nodiscard]] LibraryRowVm ItemRow(const LibraryItem& item) {
  return {.kind = LibraryRowKind::kItem,
          .key = RowKey(LibraryRowKind::kItem, item.id.value),
          .title = item.title,
          .subtitle = item.subtitle,
          .image = item.image,
          .item = item.id,
          .video = item.flags.Has(LibraryItemFlag::kVideo),
          .file = item.flags.Has(LibraryItemFlag::kFile),
          .enabled = item.flags.Has(LibraryItemFlag::kEnabled)};
}
}  // namespace

UiText LibrarySectionText(LibrarySection section) noexcept {
  switch (section) {
    case LibrarySection::kMedia:
      return UiText::kLibraryMedia;
    case LibrarySection::kDownloads:
      return UiText::kLibraryDownloads;
    case LibrarySection::kBoosts:
      return UiText::kLibraryBoosts;
    case LibrarySection::kSpaces:
      return UiText::kLibrarySpaces;
    case LibrarySection::kRouting:
      return UiText::kLibraryRouting;
    case LibrarySection::kHistory:
      break;
  }
  return UiText::kLibraryHistory;
}

Color AccentButtonColor(Color primary, bool dark) noexcept {
  return ClampLightness(
      primary, dark ? kLibrary.accent_dark_min : kLibrary.accent_light_min,
      dark ? kLibrary.accent_dark_max : kLibrary.accent_light_max);
}

Color ClampLightness(Color primary, float low, float high) noexcept {
  // sRGB -> OKLab -> clamp lightness (chroma and hue unchanged) -> sRGB.
  const float r = ToLinear(primary.r()), g = ToLinear(primary.g()),
              b = ToLinear(primary.b());
  const float l =
      std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
  const float m =
      std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
  const float s =
      std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
  float lightness = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
  const float a = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
  const float bb = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
  lightness = std::clamp(lightness, low, high);
  const float l2 = lightness + 0.3963377774f * a + 0.2158037573f * bb;
  const float m2 = lightness - 0.1055613458f * a - 0.0638541728f * bb;
  const float s2 = lightness - 0.0894841775f * a - 1.2914855480f * bb;
  const float l3 = l2 * l2 * l2, m3 = m2 * m2 * m2, s3 = s2 * s2 * s2;
  return Color::FromArgb(
      0xFF,
      FromLinear(4.0767416621f * l3 - 3.3077115913f * m3 + 0.2309699292f * s3),
      FromLinear(-1.2684380046f * l3 + 2.6097574011f * m3 - 0.3413193965f * s3),
      FromLinear(-0.0041960863f * l3 - 0.7034186147f * m3 +
                 1.7076147010f * s3));
}

std::string FormatMediaTime(double seconds) {
  if (!std::isfinite(seconds) || seconds <= 0)
    return "0:00";
  const auto total = static_cast<std::uint64_t>(std::ceil(seconds));
  const auto hours = total / 3600, minutes = total % 3600 / 60,
             rest = total % 60;
  return hours ? std::format("{}:{:02}:{:02}", hours, minutes, rest)
               : std::format("{}:{:02}", minutes, rest);
}

LibraryPresenter::LibraryPresenter() = default;
LibraryPresenter::~LibraryPresenter() = default;

void LibraryPresenter::Present(const Store& store,
                               const ThemeVm& theme,
                               LibraryChanges changed,
                               LibraryVm& out) {
  out.routing_form_max_height = std::max(
      0.0f, store.window().client.height * kLibrary.max_client_fraction -
                kLibrary.header_padding_top - kLibrary.row_height * 2);
  const auto& state = store.library();
  const bool horizontal =
      TabLayoutOf(store.layout_prefs().flags) != TabLayout::kVertical;
  const bool spaces_shown =
      state.open && state.section == LibrarySection::kSpaces;
  if (!changed.library && !changed.theme && !changed.text &&
      horizontal_ == horizontal &&
      !(changed.tabs && (!state.media.empty() || spaces_shown)) &&
      !(changed.spaces && spaces_shown) && revision_ != ~std::uint64_t{0})
    return;
  ++revision_;
  horizontal_ = horizontal;
  PresentDownloads(state, store.text());
  PresentMedia(store);

  const Color primary =
      theme.accent.a() ? theme.accent.WithAlpha(0xFF) : Color{0xFF808080u};
  const Color white{0xFFFFFFFFu}, black{0xFF000000u};
  out.palette = {
      .accent = AccentButtonColor(primary, theme.dark),
      .accent_text = white,
      .card = Mix(theme.dark ? black : white, primary,
                  kMediaTokens.card_primary_mix),
      .card_outline =
          theme.dark ? Color{kMediaTokens.card_outline_dark} : Color{},
      .badge = Mix(primary, theme.dark ? Color{0x80000000u} : white, 0.8f),
      .badge_track =
          Mix(primary, theme.dark ? white : Color{0xCC000000u}, 0.7f),
      .progress = Mix(primary, theme.dark ? white : black, 0.3f),
      .opt_in =
          Color{theme.dark ? kLibrary.opt_in_dark : kLibrary.opt_in_light},
      .opt_in_border = Color{theme.dark ? kLibrary.opt_in_border_dark
                                        : kLibrary.opt_in_border_light},
  };
  out.palette.icon = ClampLightness(
      primary, theme.dark ? kLibrary.icon_dark_min : kLibrary.icon_light_min,
      theme.dark ? kLibrary.icon_dark_max : kLibrary.icon_light_max);
  out.palette.icon_fill =
      Mix(out.palette.icon, theme.dark ? black : white, kLibrary.icon_fill_mix);
  const Color text{theme.palette->text};
  const auto mix = [&](float alpha) {
    return text.WithAlpha(static_cast<std::uint8_t>(
        std::lround(alpha * static_cast<float>(text.a()))));
  };
  out.palette.pill = mix(kLibrary.pill_alpha);
  out.palette.pill_hover = mix(kLibrary.pill_hover_alpha);
  out.palette.tab_hover = mix(kLibrary.tab_hover_alpha);
  out.palette.tab_active = mix(kLibrary.tab_active_alpha);

  const auto& stack = design::kTokens.download_stack;
  const auto shown =
      std::min(downloads_.size(), static_cast<std::size_t>(stack.max_entries));
  out.stack = std::span{downloads_}.last(shown);
  out.downloading = !downloads_.empty() && downloads_.back().pending;
  out.download_start_serial = state.download_start_serial;
  out.download_progress = out.downloading ? downloads_.back().progress : 0;
  out.media = media_;
  out.open = state.open;
  out.section = state.section;
  out.query = state.queries[SectionIndex(state.section)];
  out.capabilities = state.capabilities;
  out.history = state.capabilities.history ? &state.history : nullptr;
  out.confirmation = state.confirmation ? &*state.confirmation : nullptr;
  out.when = state.when[SectionIndex(state.section)];
  out.download_group = state.download_group;
  out.media_folder = state.media_folder;
  out.routing_editor = &state.routing_editor;
  sections_.clear();
  for (const auto section :
       {LibrarySection::kRouting, LibrarySection::kMedia,
        LibrarySection::kDownloads, LibrarySection::kBoosts,
        LibrarySection::kSpaces, LibrarySection::kHistory})
    if (!state.Hidden(section))
      sections_.push_back(section);
  out.sections = sections_;
  if (changed.text)
    date_labels_.clear();
  PresentSection(store, out);
  out.rows = rows_;
  out.tiles = tiles_;
  out.media_folders = media_folders_;
  out.spaces = spaces_shown && spaces_ ? spaces_->Spaces()
                                       : std::span<const LibrarySpaceVm>{};
  out.space_rows = spaces_shown && spaces_
                       ? spaces_->Rows()
                       : std::span<const LibrarySpaceRowVm>{};
  out.revision = revision_;
}

void LibraryPresenter::PresentDownloads(const LibraryState& state,
                                        UiTextView text) {
  downloads_.clear();
  for (const auto& download : state.downloads) {
    if (download.state == DownloadState::kComplete &&
        !download.flags.Has(DownloadFlag::kFileExists))
      continue;
    const bool running = download.state == DownloadState::kInProgress;
    const bool known = download.flags.Has(DownloadFlag::kProgressKnown);
    downloads_.push_back({
        .id = download.id,
        .file_name = download.file_name,
        .status = running && download.flags.Has(DownloadFlag::kOpenWhenDone)
                      ? text[UiText::kDownloadOpenWhenDone]
                      : std::string_view(download.status),
        .icon = download.icon,
        .progress = known ? download.progress : 0,
        .pending = download.Pending(),
        .progress_known = known,
        .can_cancel = running,
        .can_show = download.state == DownloadState::kComplete &&
                    download.flags.Has(DownloadFlag::kFileExists),
        .can_remove = download.CanRemove(),
        .can_open = download.state != DownloadState::kInProgress ||
                    download.flags.Has(DownloadFlag::kBlocked),
        .drag_path = download.CanDragFile()
                         ? std::string_view(download.file_path)
                         : std::string_view{},
        .file_group = download.file_group,
        .time_ms = download.time_ms,
        .source_host = download.source_host,
    });
  }
}

void LibraryPresenter::PresentMedia(const Store& store) {
  media_.clear();
  const auto limit = static_cast<std::size_t>(kMediaTokens.max_cards);
  const auto& entries = store.library().media;
  // Newest media sits at the front of the stack.
  for (auto it = entries.rbegin();
       it != entries.rend() && media_.size() < limit; ++it) {
    const auto& value = it->value;
    const bool sharing = value.flags.Has(MediaFlag::kSharing);
    if (!it->revealed ||
        (!sharing && (value.flags.Has(MediaFlag::kPictureInPicture) ||
                      (!horizontal_ && value.tab == store.active_tab()))))
      continue;
    ImageId icon = value.icon;
    if (!icon)
      if (const auto* tab = store.FindTab(value.tab))
        icon = tab->favicon;
    const auto has = [&](MediaFlag flag) { return value.flags.Has(flag); };
    media_.push_back({
        .id = value.id,
        .tab = value.tab,
        .title = value.title,
        .artist = value.artist,
        .icon = icon,
        .position = value.position,
        .duration = value.duration,
        .playback_rate = value.playback_rate,
        .playing = has(MediaFlag::kPlaying),
        .muted = has(MediaFlag::kMuted),
        .sharing = sharing,
        .can_play_pause = has(MediaFlag::kCanPlayPause),
        .can_previous = has(MediaFlag::kCanPrevious),
        .can_next = has(MediaFlag::kCanNext),
        .can_seek = has(MediaFlag::kCanSeek),
        .can_picture_in_picture = has(MediaFlag::kCanPictureInPicture),
        .microphone_muted = has(MediaFlag::kMicrophoneMuted),
        .camera_muted = has(MediaFlag::kCameraMuted),
        .can_toggle_microphone = has(MediaFlag::kCanToggleMicrophone),
        .can_toggle_camera = has(MediaFlag::kCanToggleCamera),
        .position_visible =
            !sharing && value.duration < kMediaTokens.hidden_position_seconds,
    });
  }
}

void LibraryPresenter::PresentSection(const Store& store, LibraryVm& out) {
  rows_.clear();
  tiles_.clear();
  media_folders_.clear();
  out.media_opt_in = false;
  out.loading = false;
  out.empty = UiText::kCount;
  const auto& state = store.library();
  if (!state.open)
    return;
  const auto flags = state.sections[SectionIndex(state.section)];
  out.loading = flags.Has(LibrarySectionFlag::kLoading);
  const auto& items = state.items[SectionIndex(state.section)];
  switch (state.section) {
    case LibrarySection::kMedia:
      if (!flags.Has(LibrarySectionFlag::kEnabled)) {
        out.media_opt_in = true;
        out.loading = false;
        return;
      }
      for (const auto& item : items) {
        if (!item.folder_key.empty() &&
            std::ranges::find(media_folders_, item.folder_key,
                              &LibraryMediaFolderVm::key) ==
                media_folders_.end())
          media_folders_.push_back({item.folder_key, item.folder_name});
      }
      if (media_folders_.size() < 2 ||
          std::ranges::find(media_folders_, out.media_folder,
                            &LibraryMediaFolderVm::key) == media_folders_.end())
        out.media_folder = {};
      for (const auto& item : items) {
        if ((out.media_folder.empty() || out.media_folder == item.folder_key) &&
            ItemMatches(item, out.query))
          tiles_.push_back(ItemRow(item));
      }
      if (out.loading)
        out.empty = UiText::kLibraryMediaLoading;
      else if (tiles_.empty())
        out.empty = out.query.empty() && out.media_folder.empty()
                        ? UiText::kLibraryMediaEmpty
                        : UiText::kLibraryNoMatches;
      return;
    case LibrarySection::kDownloads: {
      const auto download_range = LibraryRange(out.when);
      for (auto it = downloads_.rbegin(); it != downloads_.rend(); ++it)
        if ((LibrarySearchMatches(it->file_name, out.query) ||
             LibrarySearchMatches(it->source_host, out.query)) &&
            (!out.download_group || *out.download_group == it->file_group) &&
            download_range.Contains(it->time_ms))
          rows_.push_back(
              {.kind = LibraryRowKind::kDownload,
               .key = RowKey(LibraryRowKind::kDownload, it->id.value),
               .title = it->file_name,
               .subtitle = it->status,
               .image = it->icon,
               .download = &*it});
      if (rows_.empty())
        out.empty = out.query.empty() && !out.download_group &&
                            out.when == LibraryWhen::kAnyTime
                        ? UiText::kLibraryDownloadsEmpty
                        : UiText::kLibraryNoMatches;
      return;
    }
    case LibrarySection::kSpaces:
      if (!spaces_)
        spaces_ = std::make_unique<LibrarySpacesPresenter>();
      spaces_->Present(store);
      {
        constexpr auto& tokens = design::kLibrarySpacesTokens.library_spaces;
        const auto columns = spaces_->Spaces().size();
        out.spaces_width = static_cast<float>(columns) *
                               (tokens.card_width + tokens.card_gap) +
                           tokens.add_size + 2 * tokens.card_padding;
      }
      return;
    case LibrarySection::kRouting:
      for (const auto& item : items)
        if (ItemMatches(item, out.query))
          rows_.push_back(ItemRow(item));
      if (rows_.empty())
        out.empty = out.query.empty() ? UiText::kLibraryRoutingEmpty
                                      : UiText::kLibraryRoutingNoResults;
      return;
    case LibrarySection::kBoosts:
    case LibrarySection::kHistory: {
      const bool history = state.section == LibrarySection::kHistory;
      const bool archive = history && out.history &&
                           out.history->source == HistorySource::kArchive;
      if (history && out.history &&
          (out.history->loading || out.history->failed)) {
        out.loading = out.history->loading;
        out.empty = out.loading ? UiText::kLibraryHistoryLoading
                                : UiText::kLibraryHistoryFailed;
        return;
      }
      if (history) {
        std::tm local{};
        if (platform::LocalCalendar(std::time(nullptr), local)) {
          const auto today = LibraryDay(local);
          if (today_ != today) {
            today_ = today;
            date_labels_.clear();
          }
        }
      }
      std::string_view group;
      std::uint64_t headings = 0;
      for (const auto& item : items) {
        if (state.section == LibrarySection::kBoosts &&
            !ItemMatches(item, out.query))
          continue;
        std::string_view label = item.group;
        if (history && item.time_ms > 0 &&
            (!out.history || out.history->sort == HistorySort::kDate)) {
          std::tm local{};
          if (platform::LocalCalendar(item.time_ms / 1000, local)) {
            const auto day = LibraryDay(local);
            auto [it, inserted] = date_labels_.try_emplace(day);
            if (inserted)
              it->second = LibraryDayLabel(local, today_ - day, store.text());
            label = it->second;
          }
        } else if (history && out.history &&
                   out.history->sort > HistorySort::kSite) {
          label = {};
        }
        if (!label.empty() && label != group) {
          rows_.push_back({.kind = LibraryRowKind::kHeading,
                           .key = RowKey(LibraryRowKind::kHeading, headings++),
                           .title = label});
        }
        group = label;
        rows_.push_back(ItemRow(item));
      }
      if (rows_.empty() && !out.loading)
        out.empty = !out.query.empty() || (history && out.history &&
                                           (!out.history->site.empty() ||
                                            out.when != LibraryWhen::kAnyTime))
                        ? UiText::kLibraryNoMatches
                    : state.section == LibrarySection::kBoosts
                        ? UiText::kLibraryBoostsEmpty
                    : archive ? UiText::kLibraryArchiveEmpty
                              : UiText::kLibraryHistoryEmpty;
      return;
    }
  }
}
}  // namespace kr
