#include "library_search_header.hpp"

#include <winrt/Microsoft.UI.Dispatching.h>

#include <array>
#include <utility>

#include "krypton/ui/design/library_history.generated.hpp"
#include "krypton/ui/design/tokens.hpp"
#include "krypton/ui/presentation/library_search.hpp"
#include "menu_item_style.hpp"
#include "native_typography.hpp"
#include "view_context.hpp"

namespace kr::win {
namespace {
void Show(const xaml::UIElement& element, bool visible) {
  const auto value =
      visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
  if (element.Visibility() != value)
    element.Visibility(value);
}
}  // namespace

LibrarySearchHeader::LibrarySearchHeader(ViewContext& context)
    : context_(context) {
  root_.ColumnSpacing(design::kTokens.library.row_gap);
  AddColumn(root_, 1, xaml::GridUnitType::Star);
  AddColumn(root_, 0, xaml::GridUnitType::Auto);
  BindInterfaceFont(search_, InterfaceFontDefault::kSystem);
  search_.MinWidth(0);
  search_.MaxLength(static_cast<int>(
      design::kLibraryHistoryTokens.library_history.search_max_length));
  search_.AllowFocusOnInteraction(true);
  root_.Children().Append(search_);
  filter_.AllowFocusOnInteraction(false);
  controls::Grid::SetColumn(filter_, 1);
  root_.Children().Append(filter_);
  Show(filter_, false);
  filter_clicked_ = filter_.Click(winrt::auto_revoke,
                                  [this](auto&&, auto&&) { ShowFilters(); });
  changed_ = search_.TextChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
    if (!updating_ && search_.IsEnabled())
      context_.delegate.OnLibrarySearchChanged(
          winrt::to_string(search_.Text()));
  });
}

void LibrarySearchHeader::Render(LibrarySection section,
                                 std::string_view query,
                                 bool visible,
                                 bool search_enabled,
                                 const LibraryVm& library,
                                 UiTextView text) {
  if (!visible)
    CloseFilters();
  Show(root_, visible);
  if (!visible)
    return;
  section_ = section;
  when_ = library.when;
  file_type_ = library.download_group;
  folder_ = library.media_folder;
  library_commands_ = library.capabilities.history;
  if (library.history) {
    source_ = library.history->source;
    sort_ = library.history->sort;
    history_site_ = library.history->site;
  }
  folders_.resize(library.media_folders.size());
  for (std::size_t i = 0; i < folders_.size(); ++i) {
    folders_[i].first = library.media_folders[i].key;
    folders_[i].second = library.media_folders[i].name;
  }
  const auto placeholder = NativeText(LibrarySearchPlaceholder(section), text);
  if (search_.PlaceholderText() != placeholder) {
    search_.PlaceholderText(placeholder);
    Accessible(search_, placeholder);
  }
  if (search_.IsEnabled() != search_enabled)
    search_.IsEnabled(search_enabled);
  const auto native_query = winrt::to_hstring(query);
  if (search_.Text() != native_query) {
    updating_ = true;
    search_.Text(native_query);
    updating_ = false;
  }
  const bool has_filters =
      (section == LibrarySection::kDownloads && library_commands_) ||
      (section == LibrarySection::kHistory && library.history) ||
      (section == LibrarySection::kMedia && folders_.size() > 1);
  if (!has_filters && filters_open_)
    CloseFilters();
  Show(filter_, has_filters);
  if (has_filters) {
    for (const auto key :
         {UiText::kLibraryWhen,         UiText::kLibraryAnyTime,
          UiText::kLibraryToday,        UiText::kLibraryLast7Days,
          UiText::kLibraryLast30Days,   UiText::kLibraryDate,
          UiText::kLibrarySite,         UiText::kLibraryMostVisited,
          UiText::kLibraryLastVisited,  UiText::kLibrarySort,
          UiText::kLibraryHistory,      UiText::kLibraryArchive,
          UiText::kLibrarySource,       UiText::kLibraryClearSite,
          UiText::kLibraryAllFileTypes, UiText::kLibraryOtherFiles,
          UiText::kLibraryImages,       UiText::kLibraryVideos,
          UiText::kLibraryAudio,        UiText::kLibraryDocuments,
          UiText::kLibraryArchives,     UiText::kLibraryApps,
          UiText::kLibraryFileType,     UiText::kLibraryClearDownloads,
          UiText::kLibraryFolder,       UiText::kLibraryAllFolders}) {
      auto& [utf8, native] = labels_[key];
      if (const auto value = text[key]; utf8 != value) {
        utf8 = value;
        native = winrt::to_hstring(utf8);
      }
    }
  }
  const auto label = NativeText(UiText::kLibraryFilter, text);
  if (winrt::unbox_value_or<winrt::hstring>(filter_.Content(), {}) != label) {
    filter_.Content(winrt::box_value(label));
    Accessible(filter_, label);
  }
}

void LibrarySearchHeader::ShowFilters() {
  if (filters_open_ || filter_.Visibility() != xaml::Visibility::Visible)
    return;
  if (!filters_) {
    filters_ = controls::MenuFlyout();
    filters_.AreOpenCloseAnimationsEnabled(false);
    const auto weak = std::weak_ptr<int>(lifetime_);
    closed_ = filters_.Closed(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
      if (!weak.expired()) {
        filters_open_ = false;
        DispatchSelection();
        context_.hover_changed();
      }
    });
  }
  commands_.clear();
  const auto menu = filters_.Items();
  menu.Clear();
  const auto weak = std::weak_ptr<int>(lifetime_);
  const auto add = [&](const auto& items, winrt::hstring label, Selection value,
                       std::optional<bool> checked = {}) {
    controls::MenuFlyoutItem item{nullptr};
    if (checked) {
      controls::ToggleMenuFlyoutItem toggle;
      toggle.IsChecked(*checked);
      item = toggle;
    } else {
      item = controls::MenuFlyoutItem();
    }
    item.Text(label);
    commands_.push_back(
        item.Click(winrt::auto_revoke,
                   [this, weak, value = std::move(value)](auto&&, auto&&) {
                     if (!weak.expired())
                       QueueSelection(value);
                   }));
    items.Append(item);
  };
  const auto group = [&](UiText label, LibraryFilter filter,
                         const auto& choices, std::uint32_t selected) {
    controls::MenuFlyoutSubItem submenu;
    submenu.Text(labels_.at(label).second);
    for (std::uint32_t i = 0; i < choices.size(); ++i)
      add(submenu.Items(), labels_.at(choices[i]).second, {filter, i},
          i == selected);
    menu.Append(submenu);
  };
  if (section_ == LibrarySection::kHistory ||
      section_ == LibrarySection::kDownloads) {
    constexpr std::array labels{UiText::kLibraryAnyTime, UiText::kLibraryToday,
                                UiText::kLibraryLast7Days,
                                UiText::kLibraryLast30Days};
    group(UiText::kLibraryWhen, LibraryFilter::kWhen, labels,
          std::to_underlying(when_));
  }
  if (section_ == LibrarySection::kHistory) {
    constexpr std::array sorts{UiText::kLibraryDate, UiText::kLibrarySite,
                               UiText::kLibraryMostVisited,
                               UiText::kLibraryLastVisited};
    const auto shown = std::span(sorts).first(
        source_ == HistorySource::kArchive ? 2 : sorts.size());
    group(UiText::kLibrarySort, LibraryFilter::kHistorySort, shown,
          std::to_underlying(sort_));
    constexpr std::array sources{UiText::kLibraryHistory,
                                 UiText::kLibraryArchive};
    group(UiText::kLibrarySource, LibraryFilter::kHistorySource, sources,
          std::to_underlying(source_));
    if (!history_site_.empty()) {
      menu.Append(controls::MenuFlyoutSeparator());
      add(menu, labels_.at(UiText::kLibraryClearSite).second,
          {LibraryFilter::kClearSite});
    }
  } else if (section_ == LibrarySection::kDownloads) {
    constexpr std::array types{
        UiText::kLibraryAllFileTypes, UiText::kLibraryOtherFiles,
        UiText::kLibraryImages,       UiText::kLibraryVideos,
        UiText::kLibraryAudio,        UiText::kLibraryDocuments,
        UiText::kLibraryArchives,     UiText::kLibraryApps};
    group(UiText::kLibraryFileType, LibraryFilter::kDownloadGroup, types,
          file_type_ ? std::to_underlying(*file_type_) + 1 : 0);
    if (library_commands_) {
      menu.Append(controls::MenuFlyoutSeparator());
      add(menu, labels_.at(UiText::kLibraryClearDownloads).second,
          {.clear_downloads = true});
    }
  } else if (section_ == LibrarySection::kMedia) {
    controls::MenuFlyoutSubItem folder;
    folder.Text(labels_.at(UiText::kLibraryFolder).second);
    add(folder.Items(), labels_.at(UiText::kLibraryAllFolders).second,
        {LibraryFilter::kMediaFolder}, folder_.empty());
    for (const auto& [key, name] : folders_)
      add(folder.Items(), winrt::to_hstring(name),
          {LibraryFilter::kMediaFolder, 0, key}, folder_ == key);
    menu.Append(folder);
  }
  SetNativeMenuDensity(filters_, context_.menu_density);
  ++generation_;
  filters_open_ = true;
  try {
    ShowChromeFlyout(filters_, filter_);
  } catch (...) {
    filters_open_ = false;
    throw;
  }
}

void LibrarySearchHeader::QueueSelection(Selection choice) {
  if (!filters_open_)
    return;
  selected_ = std::move(choice);
  filters_.Hide();
}

void LibrarySearchHeader::DispatchSelection() {
  auto choice = std::exchange(selected_, std::nullopt);
  if (!choice)
    return;
  const auto weak = std::weak_ptr<int>(lifetime_);
  const auto generation = generation_;
  const auto interaction = context_.input_generation();
  const auto section = section_;
  (void)root_.DispatcherQueue().TryEnqueue([this, weak, generation, interaction,
                                            section,
                                            choice = std::move(*choice)] {
    // The close itself may return focus within the Library island.
    if (weak.expired() || generation != generation_ || section != section_ ||
        interaction != context_.input_generation())
      return;
    if (choice.clear_downloads)
      context_.delegate.OnLibraryCommand(section, {},
                                         LibraryCommand::kClearDownloads);
    else
      context_.delegate.OnLibraryFilterChanged(choice.filter, choice.value,
                                               choice.key);
  });
}

void LibrarySearchHeader::CloseFilters() {
  selected_.reset();
  ++generation_;
  if (filters_open_ && filters_)
    filters_.Hide();
}

bool LibrarySearchHeader::HandleEscape() {
  if (filters_open_) {
    CloseFilters();
    return true;
  }
  const auto root = search_.XamlRoot();
  if (!root || search_.Text().empty() ||
      xaml::Input::FocusManager::GetFocusedElement(root) != search_)
    return false;
  search_.Text(L"");
  return true;
}
}  // namespace kr::win
