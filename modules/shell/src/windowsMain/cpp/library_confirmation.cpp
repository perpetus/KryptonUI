#include "library_confirmation.hpp"

#include <winrt/Microsoft.UI.Dispatching.h>

#include <utility>

#include "view_context.hpp"

namespace kr::win {
LibraryConfirmationDialog::LibraryConfirmationDialog(
    ViewContext& context,
    const xaml::FrameworkElement& owner)
    : context_(context), owner_(owner) {}

void LibraryConfirmationDialog::Render(const LibraryConfirmation* request,
                                       bool archive,
                                       UiTextView text) {
  if (!request) {
    Close();
    return;
  }
  if (serial_ == request->serial || open_ || !owner_.XamlRoot())
    return;
  if (!dialog_) {
    dialog_ = controls::ContentDialog();
    detail_ = Label(L"", kTokens.type.size_small);
    detail_.TextWrapping(xaml::TextWrapping::Wrap);
    detail_.Foreground(context_.brushes.text);
    dialog_.Content(detail_);
    dialog_.DefaultButton(controls::ContentDialogButton::Close);
    const auto weak = std::weak_ptr<int>(lifetime_);
    closed_ = dialog_.Closed(
        winrt::auto_revoke,
        [this, weak](auto&&,
                     const controls::ContentDialogClosedEventArgs& args) {
          if (weak.expired())
            return;
          open_ = false;
          const auto serial = std::exchange(serial_, 0);
          const bool accepted =
              args.Result() == controls::ContentDialogResult::Primary;
          const auto interaction = context_.input_generation();
          if (serial &&
              !owner_.DispatcherQueue().TryEnqueue([this, weak, serial,
                                                    interaction, accepted] {
                if (!weak.expired())
                  context_.delegate.OnLibraryCommandConfirmed(
                      serial,
                      accepted && interaction == context_.input_generation());
              }))
            context_.delegate.OnLibraryCommandConfirmed(serial, false);
          context_.hover_changed();
        });
  }
  const bool site = request->command == LibraryCommand::kForgetSite;
  const bool downloads = request->command == LibraryCommand::kClearDownloads;
  const auto title = site        ? UiText::kLibraryDeleteSite
                     : downloads ? UiText::kLibraryClearDownloadsTitle
                     : archive   ? UiText::kLibraryDeleteArchive
                                 : UiText::kLibraryDeleteEntry;
  const auto help = site        ? UiText::kLibraryDeleteSiteHelp
                    : downloads ? UiText::kLibraryClearDownloadsHelp
                    : archive   ? UiText::kLibraryDeleteArchiveHelp
                                : UiText::kLibraryDeleteEntryHelp;
  dialog_.Title(winrt::box_value(NativeText(title, text)));
  detail_.Text(NativeText(help, text));
  dialog_.PrimaryButtonText(NativeText(
      downloads ? UiText::kLibraryClearDownloads : UiText::kLibraryDeleteAction,
      text));
  dialog_.CloseButtonText(NativeText(UiText::kWorkspaceCancel, text));
  dialog_.XamlRoot(owner_.XamlRoot());
  dialog_.RequestedTheme(owner_.ActualTheme());
  dialog_.FlowDirection(owner_.FlowDirection());
  serial_ = request->serial;
  open_ = true;
  try {
    (void)dialog_.ShowAsync();
  } catch (...) {
    open_ = false;
    context_.delegate.OnLibraryCommandConfirmed(std::exchange(serial_, 0),
                                                false);
  }
}

void LibraryConfirmationDialog::Close() {
  if (open_)
    dialog_.Hide();
}

bool LibraryConfirmationDialog::HandleEscape() {
  if (!open_)
    return false;
  Close();
  return true;
}
}  // namespace kr::win
