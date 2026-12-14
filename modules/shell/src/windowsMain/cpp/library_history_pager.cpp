#include "library_history_pager.hpp"

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.h>

#include "krypton/ui/design/library_history.generated.hpp"

namespace kr::win {
namespace {
controls::ScrollViewer Scroll(const xaml::DependencyObject& root) {
  if (const auto scroll = root.try_as<controls::ScrollViewer>())
    return scroll;
  const auto count = xaml::Media::VisualTreeHelper::GetChildrenCount(root);
  for (int i = 0; i < count; ++i)
    if (const auto found =
            Scroll(xaml::Media::VisualTreeHelper::GetChild(root, i)))
      return found;
  return nullptr;
}
}  // namespace

LibraryHistoryPager::LibraryHistoryPager(ShellViewDelegate& delegate,
                                         const controls::ListViewBase& list)
    : delegate_(delegate), list_(list) {
  loaded_ =
      list_.Loaded(winrt::auto_revoke, [this](auto&&, auto&&) { Attach(); });
}

void LibraryHistoryPager::Attach() {
  const auto scroll = Scroll(list_);
  if (!scroll || scroll == scroll_)
    return;
  scroll_ = scroll;
  scrolled_ = scroll_.ViewChanged(
      winrt::auto_revoke,
      [this](auto&&, const controls::ScrollViewerViewChangedEventArgs& args) {
        if (!args.IsIntermediate())
          Request();
      });
}

void LibraryHistoryPager::Render(const LibraryHistoryState* state) {
  generation_ = state && state->has_more && !state->loading && !state->paging &&
                        !state->failed
                    ? std::optional(state->generation)
                    : std::nullopt;
  if (!generation_ || check_pending_)
    return;
  check_pending_ = true;
  const auto weak = std::weak_ptr<int>(lifetime_);
  if (!list_.DispatcherQueue().TryEnqueue(
          winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
          [this, weak] {
            if (weak.expired())
              return;
            check_pending_ = false;
            if (generation_) {
              Attach();
              Request();
            }
          }))
    check_pending_ = false;
}

void LibraryHistoryPager::Request() {
  constexpr auto threshold =
      design::kLibraryHistoryTokens.library_history.page_threshold;
  if (generation_ && scroll_ && scroll_.ViewportHeight() > 0 &&
      list_.Visibility() == xaml::Visibility::Visible &&
      scroll_.ScrollableHeight() - scroll_.VerticalOffset() <= threshold) {
    const auto generation = *generation_;
    generation_.reset();
    delegate_.OnLibraryNextPage(generation);
  }
}
}  // namespace kr::win
