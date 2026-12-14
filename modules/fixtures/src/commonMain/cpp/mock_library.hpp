#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "krypton_ui/abi.h"

namespace kr::fixtures {
// Fixture state for downloads, the sidebar media session and the library.
// Everything here is sample data for the preview and tests.
struct LibraryFixture {
  struct Download {
    KrDownloadId id = 0;
    std::uint32_t state = KR_DOWNLOAD_COMPLETE;
    std::uint32_t flags = 0;
    float progress = 0;
    std::string name, status;
    KrImageId icon = 0;
    std::uint32_t file_group = KR_DOWNLOAD_FILE_OTHER;
    std::int64_t time_ms = 0;
    std::string source_host;
  };
  struct HistoryEntry {
    KrLibraryItemId id = 0;
    std::string title, url, group;
    std::uint32_t color = 0;
    std::int64_t time_ms = 0;
    std::string site;
  };
  std::vector<Download> downloads;
  std::vector<HistoryEntry> history;
  std::vector<HistoryEntry> archive;
  std::vector<KrLibraryItemId> history_published;
  std::string history_search, history_site;
  std::uint32_t history_source = KR_LIBRARY_HISTORY_SOURCE_HISTORY;
  std::uint32_t history_sort = KR_LIBRARY_HISTORY_SORT_DATE;
  std::int64_t history_start = 0, history_end = 0;
  std::uint64_t history_generation = 0;
  std::size_t history_limit = 0;
  bool boost_enabled = true, boost_exists = true;
  KrTabId media_tab = 0;
  std::uint32_t media_flags = 0;
  std::size_t track = 0;
  double position = 42;
  bool media_present = false;
  bool media_enabled = false;
  std::array<bool, KR_LIBRARY_ROUTING + 1> visible{};
  std::uint32_t menu_kind = 0;
  std::uint64_t menu_target = 0;
};
}  // namespace kr::fixtures
