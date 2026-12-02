#pragma once

#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>

#include <functional>
#include <memory>

#include "icon_view.hpp"
#include "view_context.hpp"

// Native pieces shared by the download stack, media cards and Library.
namespace kr::win {
namespace shapes = xaml::Shapes;

// Segoe Fluent glyphs for Library controls.
namespace library_glyphs {
inline constexpr std::wstring_view kRouting = L"\uE8AB";
inline constexpr std::wstring_view kMedia = L"";      // Photo2
inline constexpr std::wstring_view kDownloads = L"";  // Download
inline constexpr std::wstring_view kBoosts = L"";     // Brush
inline constexpr std::wstring_view kSpaces = L"";     // Copy
inline constexpr std::wstring_view kHistory = L"";    // History
inline constexpr std::wstring_view kFolder = L"";     // FolderOpen
inline constexpr std::wstring_view kFile = L"";       // Document
inline constexpr std::wstring_view kPictureInPicture = L"";
}  // namespace library_glyphs

// Whether a routed event's source lies inside `ancestor`.
[[nodiscard]] bool IsWithin(const IInspectable& source,
                            const xaml::UIElement& ancestor);

[[nodiscard]] std::wstring_view LibrarySectionGlyph(
    LibrarySection section) noexcept;

// A path icon that can switch between two shapes, e.g. play and pause.
struct SwitchIcon {
  controls::Viewbox root{nullptr};
  shapes::Path first{nullptr}, second{nullptr};
  void Show(bool second_shape) const;
  void Fill(const media::Brush& brush) const;
};
[[nodiscard]] SwitchIcon MakeSwitchIcon(const design::icons::Icon& first,
                                        const design::icons::Icon* second,
                                        double size);

// A download's badge: its picture, or a ring showing its progress while it
// is pending. The slot includes the badge margins.
class DownloadBadge {
 public:
  explicit DownloadBadge(ViewContext& context);
  void Update(const DownloadVm& download,
              const LibraryPaletteVm& palette,
              const media::ImageSource& picture);
  void SetCompact(bool compact);
  [[nodiscard]] const controls::Grid& Root() const noexcept { return root_; }

 private:
  void SizePicture();
  ViewContext& context_;
  controls::Grid root_;
  controls::Border picture_, placeholder_;
  controls::Grid pending_;
  shapes::Ellipse fill_, track_, arc_;
  std::unique_ptr<IconView> arrow_;
  media::ImageBrush picture_brush_;
  xaml::FrameworkElement::Loaded_revoker picture_loaded_;
  xaml::FrameworkElement::Unloaded_revoker picture_unloaded_;
  xaml::XamlRoot::Changed_revoker picture_scale_changed_;
  float progress_ = -1;
  bool is_pending_ = false, compact_ = false, has_picture_ = false;
};

// One entry of the hover stack or the library's downloads list.
class DownloadEntry {
 public:
  // `bounds` places menus for rows outside the chrome's islands.
  DownloadEntry(ViewContext& context,
                bool library_row,
                std::function<Rect(const xaml::FrameworkElement&)> bounds = {});
  ~DownloadEntry();
  void Update(const DownloadVm& download,
              const LibraryPaletteVm& palette,
              const media::ImageSource& picture);
  void SetCompact(bool compact);
  void SetActionSpaceReserved(bool reserved);
  void SetText(UiTextView text);
  void CancelPress();
  [[nodiscard]] const controls::Grid& Root() const noexcept { return root_; }
  [[nodiscard]] DownloadId id() const noexcept { return id_; }

 private:
  void Refresh();
  void CancelDrag();
  void CancelFileDrag() noexcept;
  void DragMoved(const xaml::Input::PointerRoutedEventArgs& args);
  static winrt::fire_and_forget PrepareFileDrag(
      DownloadEntry* row,
      std::weak_ptr<int> alive,
      DownloadId id,
      winrt::hstring path,
      xaml::DragStartingEventArgs args,
      xaml::DragOperationDeferral deferral);
  using DragOperation = foundation::IAsyncOperation<
      winrt::Windows::ApplicationModel::DataTransfer::DataPackageOperation>;
  static winrt::fire_and_forget WatchFileDrag(
      DownloadEntry* row,
      std::weak_ptr<int> alive,
      DragOperation operation,
      std::move_only_function<void()> finish);
  ViewContext& context_;
  std::function<Rect(const xaml::FrameworkElement&)> bounds_;
  controls::Grid root_;
  DownloadBadge badge_;
  controls::StackPanel text_;
  controls::TextBlock title_, subtitle_;
  std::unique_ptr<NativeButton> action_;
  DownloadId id_;
  bool can_cancel_ = false, can_show_ = false, can_open_ = false,
       hovered_ = false;
  DownloadId pressed_, released_;
  std::uint32_t pressed_pointer_ = 0;
  xaml::Input::Pointer drag_pointer_{nullptr};
  winrt::Windows::Foundation::Point drag_origin_{};
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  std::uint64_t drag_generation_ = 0, drag_press_generation_ = 0;
  std::string drag_path_;
  media::Imaging::WriteableBitmap drag_picture_{nullptr};
  DragOperation file_drag_{nullptr};
  bool starting_file_drag_ = false;
  xaml::UIElement::DragStarting_revoker file_drag_starting_;
  xaml::UIElement::DropCompleted_revoker file_drop_completed_;
  xaml::Input::PointerEventHandler pressed_event_{nullptr}, moved_{nullptr},
      released_event_{nullptr}, canceled_{nullptr}, capture_lost_{nullptr};
  bool compact_ = false;
  winrt::hstring cancel_text_, show_text_;
  xaml::UIElement::PointerEntered_revoker entered_;
  xaml::UIElement::PointerExited_revoker exited_;
  xaml::FrameworkElement::Unloaded_revoker unloaded_;
  xaml::UIElement::Tapped_revoker tapped_;
  xaml::UIElement::RightTapped_revoker context_menu_;
};
}  // namespace kr::win
