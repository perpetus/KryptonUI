#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "xaml_factory.hpp"

namespace kr {
enum class LibrarySection : std::uint32_t;
struct UiTextView;
}  // namespace kr

namespace kr::win {
struct ViewContext;

class LibrarySearchHeader {
 public:
  explicit LibrarySearchHeader(ViewContext& context);
  [[nodiscard]] const controls::Grid& Root() const noexcept { return root_; }
  void Render(LibrarySection section,
              std::string_view query,
              bool visible,
              bool search_enabled,
              const LibraryVm& library,
              UiTextView text);
  void CloseFilters();
  [[nodiscard]] bool HandleEscape();

 private:
  struct Selection {
    LibraryFilter filter = LibraryFilter::kWhen;
    std::uint32_t value = 0;
    std::string key;
    bool clear_downloads = false;
  };
  void ShowFilters();
  void QueueSelection(Selection choice);
  void DispatchSelection();

  ViewContext& context_;
  controls::Grid root_;
  controls::TextBox search_;
  controls::Button filter_;
  controls::MenuFlyout filters_{nullptr};
  LibrarySection section_{};
  LibraryWhen when_ = LibraryWhen::kAnyTime;
  HistorySource source_ = HistorySource::kHistory;
  HistorySort sort_ = HistorySort::kDate;
  std::optional<DownloadFileGroup> file_type_;
  std::string folder_, history_site_;
  std::vector<std::pair<std::string, std::string>> folders_;
  std::unordered_map<UiText, std::pair<std::string, winrt::hstring>> labels_;
  std::optional<Selection> selected_;
  std::uint64_t generation_ = 0;
  bool library_commands_ = false;
  bool updating_ = false;
  bool filters_open_ = false;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  controls::TextBox::TextChanged_revoker changed_;
  controls::Button::Click_revoker filter_clicked_;
  std::vector<controls::MenuFlyoutItem::Click_revoker> commands_;
  controls::MenuFlyout::Closed_revoker closed_;
};
}  // namespace kr::win
