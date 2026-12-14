#include <algorithm>
#include <utility>

#include "krypton/ui/presentation/library_dates.hpp"
#include "krypton/ui/shell/shell.hpp"

namespace kr {
namespace {
[[nodiscard]] KrStr Borrow(std::string_view text) {
  return {text.data(), text.size()};
}

[[nodiscard]] bool CommandNeedsConfirmation(const LibraryState& library,
                                            LibrarySection section,
                                            LibraryItemId item,
                                            LibraryCommand command) {
  if (!library.open || library.section != section)
    return false;
  if (section == LibrarySection::kHistory && library.capabilities.history &&
      (library.history.query_pending || library.history.loading ||
       library.history.failed))
    return false;
  if (command == LibraryCommand::kClearDownloads)
    return section == LibrarySection::kDownloads && !item &&
           library.capabilities.history;
  const auto* value = library.FindItem(item);
  if (!value || value->section != section)
    return false;
  if (command == LibraryCommand::kForgetSite)
    return section == LibrarySection::kHistory &&
           library.history.source == HistorySource::kHistory &&
           !value->site.empty();
  return command == LibraryCommand::kRemove &&
         (section == LibrarySection::kHistory ||
          section == LibrarySection::kBoosts ||
          section == LibrarySection::kRouting);
}
}  // namespace

LibraryCapabilities BrowserPort::LibrarySupport() const noexcept {
  return {
      .history = KR_HAS_SLOT(&table_, KrBrowser, set_library_history_query) &&
                 table_.set_library_history_query,
      .boosts = KR_HAS_SLOT(&table_, KrBrowser, set_library_item_enabled) &&
                table_.set_library_item_enabled,
      .move_spaces =
          KR_HAS_SLOT(&table_, KrBrowser, move_space) && table_.move_space,
      .move_tabs = KR_HAS_SLOT(&table_, KrBrowser, move_space_tab) &&
                   table_.move_space_tab,
      .edit_spaces = CanEditWorkspaces(),
      .edit_themes = CanEditTheme(),
  };
}

bool BrowserPort::SetLibraryHistoryQuery(
    const KrLibraryHistoryQuery& value) const {
  return KR_HAS_SLOT(&table_, KrBrowser, set_library_history_query) &&
         table_.set_library_history_query &&
         table_.set_library_history_query(table_.self, &value) == KR_OK;
}

bool BrowserPort::LoadMoreLibraryHistory(std::uint64_t generation) const {
  return KR_HAS_SLOT(&table_, KrBrowser, load_more_library_history) &&
         table_.load_more_library_history &&
         table_.load_more_library_history(table_.self, generation) == KR_OK;
}

void BrowserPort::SetLibraryItemEnabled(LibrarySection section,
                                        LibraryItemId item,
                                        bool enabled) const {
  if (KR_HAS_SLOT(&table_, KrBrowser, set_library_item_enabled) &&
      table_.set_library_item_enabled)
    (void)table_.set_library_item_enabled(
        table_.self, std::to_underlying(section), item.value, enabled);
}

void Shell::InvalidateLibraryHistory() {
  if (!store_.library().capabilities.history)
    return;
  auto& library = store_.EditLibrary();
  auto& history = library.history;
  ++history.generation;
  history.query_pending = true;
  history.loading = true;
  history.paging = history.has_more = history.failed = false;
  library.confirmation.reset();
  ++library.revision;
}

void Shell::PublishLibraryHistory() {
  const auto& state = store_.library();
  if (!state.open || state.section != LibrarySection::kHistory ||
      !state.history.query_pending)
    return;
  auto& library = store_.EditLibrary();
  auto& history = library.history;
  history.query_pending = false;
  history.range =
      LibraryRange(library.when[SectionIndex(LibrarySection::kHistory)]);
  // Hold the request strings across a synchronous status callback.
  const auto text = library.queries[SectionIndex(LibrarySection::kHistory)];
  const auto site = history.site;
  const KrLibraryHistoryQuery query{sizeof(query),
                                    history.generation,
                                    std::to_underlying(history.source),
                                    std::to_underlying(history.sort),
                                    history.range.start,
                                    history.range.end,
                                    Borrow(text),
                                    Borrow(site)};
  if (!browser_.SetLibraryHistoryQuery(query))
    (void)SetLibraryHistoryState(query.generation,
                                 KR_LIBRARY_HISTORY_QUERY_FAILED, site);
}

Result<void> Shell::SetLibraryHistoryState(std::uint64_t generation,
                                           std::uint32_t flags,
                                           std::string_view site) {
  const auto& state = store_.library();
  if (!state.open || state.section != LibrarySection::kHistory ||
      state.history.query_pending || state.history.generation != generation)
    return {};
  auto& library = store_.EditLibrary();
  auto& history = library.history;
  const bool loading = (flags & KR_LIBRARY_HISTORY_LOADING) != 0;
  history.paging = history.paging && loading;
  history.loading = loading && !history.paging;
  history.has_more = (flags & KR_LIBRARY_HISTORY_HAS_MORE) != 0;
  history.failed = (flags & KR_LIBRARY_HISTORY_QUERY_FAILED) != 0;
  history.site = site;
  ++library.revision;
  ScheduleRender();
  return {};
}

void Shell::OnLibraryNextPage(std::uint64_t generation) {
  const auto& state = store_.library();
  if (!state.open || state.section != LibrarySection::kHistory ||
      state.history.generation != generation || state.history.loading ||
      state.history.paging || !state.history.has_more)
    return;
  auto& library = store_.EditLibrary();
  library.history.paging = true;
  ++library.revision;
  if (!browser_.LoadMoreLibraryHistory(generation))
    (void)SetLibraryHistoryState(generation, KR_LIBRARY_HISTORY_QUERY_FAILED,
                                 std::string(library.history.site));
  ScheduleRender();
}

void Shell::OnLibraryFilterChanged(LibraryFilter filter,
                                   std::uint32_t choice,
                                   std::string_view key) {
  const auto& current = store_.library();
  if (!current.open)
    return;
  const auto section = current.section;
  const bool history =
      section == LibrarySection::kHistory && current.capabilities.history;
  auto& state = store_.EditLibrary();
  switch (filter) {
    case LibraryFilter::kWhen:
      if (!(history || section == LibrarySection::kDownloads) ||
          choice > std::to_underlying(LibraryWhen::kLast30Days))
        return;
      state.when[SectionIndex(section)] = static_cast<LibraryWhen>(choice);
      break;
    case LibraryFilter::kHistorySort:
      if (!history || choice > std::to_underlying(HistorySort::kLastVisited) ||
          (state.history.source == HistorySource::kArchive &&
           choice > std::to_underlying(HistorySort::kSite)))
        return;
      state.history.sort = static_cast<HistorySort>(choice);
      break;
    case LibraryFilter::kHistorySource:
      if (!history || choice > std::to_underlying(HistorySource::kArchive))
        return;
      state.history.source = static_cast<HistorySource>(choice);
      state.history.site.clear();
      if (state.history.source == HistorySource::kArchive &&
          state.history.sort > HistorySort::kSite)
        state.history.sort = HistorySort::kDate;
      break;
    case LibraryFilter::kDownloadGroup:
      if (section != LibrarySection::kDownloads ||
          choice > std::to_underlying(DownloadFileGroup::kApp) + 1)
        return;
      state.download_group =
          choice ? std::optional(static_cast<DownloadFileGroup>(choice - 1))
                 : std::nullopt;
      break;
    case LibraryFilter::kMediaFolder:
      if (section != LibrarySection::kMedia)
        return;
      state.media_folder = key;
      break;
    case LibraryFilter::kClearSite:
      if (!history)
        return;
      state.history.site.clear();
      break;
  }
  if (history)
    InvalidateLibraryHistory();
  else
    ++state.revision;
  ScheduleRender();
}

void Shell::OnLibraryItemEnabled(LibraryItemId item, bool enabled) {
  const auto& library = store_.library();
  const auto* value = library.FindItem(item);
  if (library.open && library.section == LibrarySection::kBoosts && value &&
      value->section == LibrarySection::kBoosts &&
      value->flags.Has(LibraryItemFlag::kEnabled) != enabled)
    browser_.SetLibraryItemEnabled(LibrarySection::kBoosts, item, enabled);
}

Result<void> Shell::ConfirmLibraryCommand(LibrarySection section,
                                          LibraryItemId item,
                                          LibraryCommand command) {
  if (!CommandNeedsConfirmation(store_.library(), section, item, command))
    return Fail(ErrorCode::kInvalidArgument, "Invalid Library action");
  auto& library = store_.EditLibrary();
  if (library.confirmation)
    return Fail(ErrorCode::kInvalidArgument,
                "Library confirmation already open");
  library.confirmation =
      LibraryConfirmation{++library.confirmation_serial,
                          library.history.generation, section, item, command};
  ++library.revision;
  ScheduleRender();
  return {};
}

void Shell::OnLibraryCommandConfirmed(std::uint64_t serial, bool accepted) {
  const auto& current = store_.library();
  if (!current.confirmation || current.confirmation->serial != serial)
    return;
  const auto pending = *current.confirmation;
  auto& library = store_.EditLibrary();
  library.confirmation.reset();
  ++library.revision;
  ScheduleRender();
  if (accepted &&
      (pending.section != LibrarySection::kHistory ||
       pending.history_generation == library.history.generation) &&
      CommandNeedsConfirmation(library, pending.section, pending.item,
                               pending.command))
    browser_.SendLibraryCommand(pending.section, pending.item, pending.command);
}
}  // namespace kr
