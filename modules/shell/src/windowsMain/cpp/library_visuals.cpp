#include "library_visuals.hpp"

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Storage.h>

#include <cmath>
#include <format>
#include <limits>
#include <numbers>
#include <utility>

#include "native_appearance.hpp"

namespace kr::win {
namespace {
constexpr auto& kStack = design::kTokens.download_stack;
using winrt::Windows::ApplicationModel::DataTransfer::DataPackageOperation;

bool DownloadPrimaryHeld() noexcept {
  const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
  return GetAsyncKeyState(swapped ? VK_RBUTTON : VK_LBUTTON) < 0 &&
         GetAsyncKeyState(swapped ? VK_LBUTTON : VK_RBUTTON) >= 0;
}

shapes::Path LoadPath(const design::icons::Icon& icon) {
  const auto markup = std::format(
      LR"(<Path xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" Data="{}" />)",
      icon.data);
  return xaml::Markup::XamlReader::Load(markup).as<shapes::Path>();
}
}  // namespace

bool IsWithin(const IInspectable& source, const xaml::UIElement& ancestor) {
  auto element = source.try_as<xaml::DependencyObject>();
  while (element) {
    if (element == ancestor)
      return true;
    element = media::VisualTreeHelper::GetParent(element);
  }
  return false;
}

IconRole LibrarySectionIcon(LibrarySection section) noexcept {
  switch (section) {
    case LibrarySection::kRouting:
      return IconRole::kLink;
    case LibrarySection::kMedia:
      return IconRole::kImage;
    case LibrarySection::kDownloads:
      return IconRole::kDownload;
    case LibrarySection::kBoosts:
      return IconRole::kColor;
    case LibrarySection::kSpaces:
      return IconRole::kApps;
    case LibrarySection::kHistory:
      break;
  }
  return IconRole::kHistory;
}

SwitchIcon MakeSwitchIcon(const design::icons::Icon& first,
                          const design::icons::Icon* second,
                          double size) {
  SwitchIcon result;
  controls::Canvas canvas;
  canvas.Width(first.width);
  canvas.Height(first.height);
  result.first = LoadPath(first);
  canvas.Children().Append(result.first);
  if (second) {
    result.second = LoadPath(*second);
    result.second.Visibility(xaml::Visibility::Collapsed);
    canvas.Children().Append(result.second);
  }
  result.root = controls::Viewbox();
  result.root.Width(size);
  result.root.Height(size);
  result.root.Stretch(media::Stretch::Uniform);
  result.root.Child(canvas);
  return result;
}

void SwitchIcon::Show(bool second_shape) const {
  if (!second)
    return;
  const auto on = xaml::Visibility::Visible, off = xaml::Visibility::Collapsed;
  if (first.Visibility() != (second_shape ? off : on))
    first.Visibility(second_shape ? off : on);
  if (second.Visibility() != (second_shape ? on : off))
    second.Visibility(second_shape ? on : off);
}

void SwitchIcon::Fill(const media::Brush& brush) const {
  first.Fill(brush);
  if (second)
    second.Fill(brush);
}

DownloadBadge::DownloadBadge(ViewContext& context) : context_(context) {
  const auto picture_size = kStack.badge_size * kStack.badge_scale;
  root_.Width(kStack.badge_margin_start + kStack.badge_size +
              kStack.badge_margin_end);
  root_.VerticalAlignment(xaml::VerticalAlignment::Center);
  root_.IsHitTestVisible(false);

  picture_.Width(picture_size);
  picture_.Height(picture_size);
  SetChromeCorners(picture_,
                   UniformCorners(kStack.badge_radius * kStack.badge_scale));
  picture_brush_.Stretch(media::Stretch::Uniform);
  picture_.Background(picture_brush_);
  picture_.UseLayoutRounding(true);
  picture_loaded_ = root_.Loaded(winrt::auto_revoke, [this](auto&&, auto&&) {
    if (const auto root = root_.XamlRoot())
      picture_scale_changed_ = root.Changed(
          winrt::auto_revoke, [this](auto&&, auto&&) { SizePicture(); });
    SizePicture();
  });
  picture_unloaded_ = root_.Unloaded(
      winrt::auto_revoke,
      [this](auto&&, auto&&) { picture_scale_changed_.revoke(); });
  placeholder_.Width(picture_size);
  placeholder_.Height(picture_size);
  placeholder_.CornerRadius(picture_.CornerRadius());
  placeholder_.Background(context_.brushes.pill);
  auto glyph = context_.icons.Path(IconRole::kFile, kTokens.type.size_large);
  glyph.Foreground(context_.brushes.icon);
  glyph.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  placeholder_.Child(glyph);

  // The pending badge: a filled 25px circle with a 3px transparent border,
  // a 31px ring around it and the down arrow inside.
  const auto ring = kStack.pending_size + 2 * kStack.pending_border;
  pending_.Width(ring);
  pending_.Height(ring);
  fill_.Width(kStack.pending_size - 2 * kStack.pending_border);
  fill_.Height(fill_.Width());
  for (auto* circle : {&track_, &arc_}) {
    const auto diameter = ring - kStack.ring_thickness;
    circle->Width(diameter);
    circle->Height(diameter);
    circle->StrokeThickness(kStack.ring_thickness);
  }
  arc_.RenderTransformOrigin({0.5, 0.5});
  media::RotateTransform rotate;
  rotate.Angle(-90);
  arc_.RenderTransform(rotate);
  arrow_ =
      std::make_unique<IconView>(context_.icons, IconRole::kArrowDown,
                                 fill_.Width() - 2 * 2, context_.brushes.icon);
  for (const xaml::UIElement& part :
       {fill_.as<xaml::UIElement>(), track_.as<xaml::UIElement>(),
        arc_.as<xaml::UIElement>(), arrow_->Root().as<xaml::UIElement>()})
    pending_.Children().Append(part);
  for (const auto& part : {picture_.as<xaml::FrameworkElement>(),
                           placeholder_.as<xaml::FrameworkElement>(),
                           pending_.as<xaml::FrameworkElement>()}) {
    part.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    part.VerticalAlignment(xaml::VerticalAlignment::Center);
    root_.Children().Append(part.as<xaml::UIElement>());
  }
  SetCompact(false);
}

void DownloadBadge::SetCompact(bool compact) {
  compact_ = compact;
  // Badges centre on the 8px start margin plus half of the 20px badge; the
  // pending one sits 2px further left. The collapsed rail centres them.
  const double centre = kStack.badge_margin_start + kStack.badge_size / 2;
  const auto place = [&](const xaml::FrameworkElement& part, double shift) {
    part.HorizontalAlignment(compact ? xaml::HorizontalAlignment::Center
                                     : xaml::HorizontalAlignment::Left);
    part.Margin({compact ? 0 : centre - part.Width() / 2 + shift, 0, 0, 0});
  };
  place(picture_, 0);
  place(placeholder_, 0);
  place(pending_, -2);
  root_.Width(compact ? std::numeric_limits<double>::quiet_NaN()
                      : kStack.badge_margin_start + kStack.badge_size +
                            kStack.badge_margin_end);
  root_.HorizontalAlignment(compact ? xaml::HorizontalAlignment::Stretch
                                    : xaml::HorizontalAlignment::Left);
}

void DownloadBadge::SizePicture() {
  const auto bitmap =
      picture_brush_.ImageSource().try_as<media::Imaging::WriteableBitmap>();
  const auto root = root_.XamlRoot();
  if (!bitmap || !root || root.RasterizationScale() <= 0)
    return;
  const auto scale = root.RasterizationScale();
  const auto max_pixels =
      std::floor(kStack.badge_size * kStack.badge_scale * scale);
  const auto size =
      std::min(max_pixels, static_cast<double>(std::min(
                               bitmap.PixelWidth(), bitmap.PixelHeight()))) /
      scale;
  if (picture_.Width() != size) {
    picture_.Width(size);
    picture_.Height(size);
    const auto margin = picture_.Margin();
    picture_.Margin(
        {compact_ ? 0
                  : kStack.badge_margin_start + (kStack.badge_size - size) / 2,
         margin.Top, margin.Right, margin.Bottom});
  }
}

void DownloadBadge::Update(const DownloadVm& download,
                           const LibraryPaletteVm& palette,
                           const media::ImageSource& picture) {
  is_pending_ = download.pending;
  has_picture_ = static_cast<bool>(picture);
  const auto show = [](const xaml::UIElement& part, bool visible) {
    const auto value =
        visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
    if (part.Visibility() != value)
      part.Visibility(value);
  };
  show(pending_, is_pending_);
  show(picture_, !is_pending_ && has_picture_);
  show(placeholder_, !is_pending_ && !has_picture_);
  if (!is_pending_) {
    if (has_picture_ && picture_brush_.ImageSource() != picture) {
      picture_brush_.ImageSource(picture);
      SizePicture();
    }
    return;
  }
  const auto badge = context_.brushes.For(palette.badge);
  const auto track = context_.brushes.For(palette.badge_track);
  fill_.Fill(badge);
  track_.Stroke(track);
  arc_.Stroke(context_.brushes.For(palette.accent));
  arrow_->SetBrush(track);
  const float progress = download.progress_known ? download.progress : 0;
  if (progress == progress_)
    return;
  progress_ = progress;
  // Dash lengths count stroke widths.
  const double circumference =
      std::numbers::pi * arc_.Width() / kStack.ring_thickness;
  media::DoubleCollection dashes;
  dashes.Append(circumference * progress);
  dashes.Append(circumference);
  arc_.StrokeDashArray(dashes);
}

DownloadEntry::DownloadEntry(
    ViewContext& context,
    bool library_row,
    std::function<Rect(const xaml::FrameworkElement&)> bounds)
    : context_(context), bounds_(std::move(bounds)), badge_(context) {
  root_.Height(kStack.entry_height);
  SetChromeCorners(root_, UniformCorners(kStack.entry_radius));
  root_.Padding(
      {kStack.entry_padding_inline, 0, kStack.entry_padding_inline, 0});
  root_.Background(context_.brushes.transparent);
  AddColumn(root_, 0, xaml::GridUnitType::Auto);
  AddColumn(root_, 1, xaml::GridUnitType::Star);
  AddColumn(root_, 0, xaml::GridUnitType::Auto);
  root_.Children().Append(badge_.Root());

  title_ = Label(L"", kStack.title_size);
  title_.Foreground(context_.brushes.text);
  title_.Opacity(kStack.title_opacity);
  subtitle_ = Label(L"", kStack.subtitle_size);
  subtitle_.Foreground(context_.brushes.text);
  subtitle_.Opacity(kStack.subtitle_opacity);
  text_.VerticalAlignment(xaml::VerticalAlignment::Center);
  text_.Children().Append(title_);
  text_.Children().Append(subtitle_);
  controls::Grid::SetColumn(text_, 1);
  root_.Children().Append(text_);

  action_ = PackButton(
      context_.icons, context_.brushes, IconRole::kClose, L"",
      [this] {
        const auto press = std::exchange(pressed_action_generation_, 0);
        if (id_ && command_ && (!press || press == action_generation_) &&
            action_->control.Visibility() == xaml::Visibility::Visible)
          context_.delegate.OnDownloadCommand(id_, *command_);
      },
      kTokens.spacing.icon_size, IconArtwork::kFixedFluent);
  action_->control.AllowFocusOnInteraction(false);
  action_->control.Width(kStack.action_size);
  action_->control.Height(kStack.action_size);
  action_->control.Margin({0, 0, kStack.action_margin_end, 0});
  action_->control.VerticalAlignment(xaml::VerticalAlignment::Center);
  action_->control.Visibility(xaml::Visibility::Collapsed);
  controls::Grid::SetColumn(action_->control, 2);
  root_.Children().Append(action_->control);

  entered_ = root_.PointerEntered(winrt::auto_revoke,
                                  [this](auto&&, auto&&) { RefreshHover(); });
  exited_ = root_.PointerExited(winrt::auto_revoke,
                                [this](auto&&, auto&&) { RefreshHover(); });
  canceled_ = xaml::Input::PointerEventHandler(
      [this](auto&&, auto&&) { CancelPress(); });
  // Implicit release after a completed click must leave Tapped eligible.
  capture_lost_ = xaml::Input::PointerEventHandler(
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        if (args.Pointer().PointerId() != pressed_pointer_)
          return;
        pressed_action_generation_ = 0;
        pressed_ = {};
        if (context_.download_press == this)
          context_.download_press = nullptr;
        if (std::exchange(drag_pointer_, nullptr))
          ++drag_generation_;
      });
  unloaded_ = root_.Unloaded(winrt::auto_revoke, [this](auto&&, auto&&) {
    CancelPress();
    CancelFileDrag();
    hovered_ = false;
    Refresh();
  });
  file_drag_starting_ = root_.DragStarting(
      winrt::auto_revoke,
      [this](auto&&, const xaml::DragStartingEventArgs& args) {
        if (!starting_file_drag_ || drag_path_.empty()) {
          args.Cancel(true);
          return;
        }
        args.AllowedOperations(DataPackageOperation::Copy);
        args.Data().RequestedOperation(DataPackageOperation::Copy);
        const auto path = winrt::to_hstring(drag_path_);
        const auto deferral = args.GetDeferral();
        PrepareFileDrag(this, lifetime_, id_, path, args, deferral);
      });
  file_drop_completed_ = root_.DropCompleted(
      winrt::auto_revoke,
      [this](auto&&, const xaml::DropCompletedEventArgs& args) {
        context_.download_drag_trace(args.DropResult() ==
                                             DataPackageOperation::None
                                         ? DownloadDragTrace::kDropCanceled
                                         : DownloadDragTrace::kDropAccepted);
      });
  pressed_event_ = xaml::Input::PointerEventHandler(
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        if (IsWithin(args.OriginalSource(), action_->control)) {
          if (id_ && command_ && action_->control.IsPressed()) {
            if (auto* previous = context_.download_press;
                previous && previous != this)
              previous->CancelPress();
            context_.download_press = this;
            pressed_pointer_ = args.Pointer().PointerId();
            pressed_action_generation_ = action_generation_;
          }
          return;
        }
        CancelPress();
        if (!id_ || !can_open_)
          return;
        const auto point = args.GetCurrentPoint(root_);
        using winrt::Microsoft::UI::Input::PointerDeviceType;
        using winrt::Microsoft::UI::Input::PointerUpdateKind;
        const auto device = args.Pointer().PointerDeviceType();
        const bool mouse = device == PointerDeviceType::Mouse ||
                           device == PointerDeviceType::Touchpad;
        const auto update = point.Properties().PointerUpdateKind();
        if (mouse && update != PointerUpdateKind::LeftButtonPressed &&
            (update != PointerUpdateKind::RightButtonPressed ||
             !GetSystemMetrics(SM_SWAPBUTTON) || !DownloadPrimaryHeld()))
          return;
        if (auto* previous = context_.download_press)
          previous->CancelPress();
        context_.download_press = this;
        pressed_ = id_;
        pressed_pointer_ = args.Pointer().PointerId();
        if (!mouse)
          return;
        if (drag_path_.empty()) {
          context_.download_drag_trace(DownloadDragTrace::kIneligible);
          return;
        }
        if (!DownloadPrimaryHeld()) {
          context_.download_drag_trace(DownloadDragTrace::kButtonChanged);
          return;
        }
        const auto generation = context_.download_drag_generation();
        if (!generation) {
          context_.download_drag_trace(DownloadDragTrace::kSurfaceChanged);
          return;
        }
        if (!root_.CapturePointer(args.Pointer())) {
          context_.download_drag_trace(DownloadDragTrace::kCaptureFailed);
          return;
        }
        drag_pointer_ = args.Pointer();
        drag_origin_ = point.Position();
        drag_press_generation_ = generation->first;
        context_.download_drag_trace(DownloadDragTrace::kArmed);
      });
  moved_ = xaml::Input::PointerEventHandler(
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        DragMoved(args);
      });

  released_event_ = xaml::Input::PointerEventHandler(
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        const auto pressed = std::exchange(pressed_, DownloadId{});
        const auto at = args.GetCurrentPoint(root_).Position();
        if (pressed == id_ && pressed && can_open_ &&
            args.Pointer().PointerId() == pressed_pointer_ &&
            !IsWithin(args.OriginalSource(), action_->control) && at.X >= 0 &&
            at.Y >= 0 && at.X < root_.ActualWidth() &&
            at.Y < root_.ActualHeight())
          released_ = pressed;
        if (args.Pointer().PointerId() == pressed_pointer_) {
          pressed_action_generation_ = 0;
          CancelDrag();
        }
      });
  // Stay on the row's routed input path even when a container handles
  // the event. The row only consumes movement after crossing the threshold.
  root_.AddHandler(xaml::UIElement::PointerPressedEvent(),
                   winrt::box_value(pressed_event_), true);
  root_.AddHandler(xaml::UIElement::PointerMovedEvent(),
                   winrt::box_value(moved_), true);
  root_.AddHandler(xaml::UIElement::PointerReleasedEvent(),
                   winrt::box_value(released_event_), true);
  root_.AddHandler(xaml::UIElement::PointerCanceledEvent(),
                   winrt::box_value(canceled_), true);
  root_.AddHandler(xaml::UIElement::PointerCaptureLostEvent(),
                   winrt::box_value(capture_lost_), true);
  tapped_ = root_.Tapped(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::TappedRoutedEventArgs& args) {
        const auto released = std::exchange(released_, DownloadId{});
        if (released == id_ && released && can_open_ &&
            !IsWithin(args.OriginalSource(), action_->control))
          context_.delegate.OnDownloadCommand(id_, DownloadCommand::kOpen);
      });
  context_menu_ = root_.RightTapped(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
        CancelPress();
        if (!id_)
          return;
        context_.request_menu(
            MenuKind::kDownload, id_.value,
            bounds_ ? bounds_(root_) : context_.bounds(root_));
        args.Handled(true);
      });
  if (library_row)
    root_.Margin({0, 0, 0, kStack.entry_gap});
  SetText({});
}

void DownloadEntry::SetLibraryRowHeight(RowHeight height) {
  const auto value = ResolveRowHeight(kStack.entry_height, height);
  if (root_.Height() != value)
    root_.Height(value);
}

DownloadEntry::~DownloadEntry() {
  file_drag_starting_.revoke();
  file_drop_completed_.revoke();
  lifetime_.reset();
  CancelFileDrag();
  root_.RemoveHandler(xaml::UIElement::PointerPressedEvent(),
                      winrt::box_value(pressed_event_));
  root_.RemoveHandler(xaml::UIElement::PointerMovedEvent(),
                      winrt::box_value(moved_));
  root_.RemoveHandler(xaml::UIElement::PointerReleasedEvent(),
                      winrt::box_value(released_event_));
  root_.RemoveHandler(xaml::UIElement::PointerCanceledEvent(),
                      winrt::box_value(canceled_));
  root_.RemoveHandler(xaml::UIElement::PointerCaptureLostEvent(),
                      winrt::box_value(capture_lost_));
  CancelPress();
}

void DownloadEntry::SetText(UiTextView text) {
  cancel_text_ = NativeText(UiText::kDownloadCancel, text);
  show_text_ = NativeText(UiText::kDownloadShow, text);
  remove_text_ = NativeText(UiText::kDownloadRemove, text);
  Refresh();
}

void DownloadEntry::SetCompact(bool compact) {
  compact_ = compact;
  badge_.SetCompact(compact);
  text_.Visibility(compact ? xaml::Visibility::Collapsed
                           : xaml::Visibility::Visible);
  Refresh();
}

void DownloadEntry::SetActionSpaceReserved(bool reserved) {
  // Hover reveals the folder/cancel button without changing the row's desired
  // width. The dropdown's natural width is the widest complete row.
  const xaml::GridLength width{
      reserved ? kStack.action_size + kStack.action_margin_end : 0,
      reserved ? xaml::GridUnitType::Pixel : xaml::GridUnitType::Auto};
  const auto column = root_.ColumnDefinitions().GetAt(2);
  if (column.Width() != width)
    column.Width(width);
}

void DownloadEntry::Update(const DownloadVm& download,
                           const LibraryPaletteVm& palette,
                           const media::ImageSource& picture) {
  std::optional<DownloadCommand> command;
  if (download.can_cancel)
    command = DownloadCommand::kCancel;
  else if (download.can_show)
    command = DownloadCommand::kShowInFolder;
  else if (download.can_remove)
    command = DownloadCommand::kRemove;
  const bool rebound = id_ != download.id;
  if (rebound || command_ != command || drag_path_ != download.drag_path) {
    CancelPress();
    CancelFileDrag();
    drag_path_ = download.drag_path;
  }
  if (rebound)
    hovered_ = false;
  id_ = download.id;
  command_ = command;
  drag_picture_ = picture.try_as<media::Imaging::WriteableBitmap>();
  can_open_ = download.can_open;
  badge_.Update(download, palette, picture);
  const auto title = winrt::to_hstring(download.file_name);
  if (title_.Text() != title) {
    title_.Text(title);
    Accessible(root_, title);
    SetToolTip(root_, title);
  }
  const auto status = winrt::to_hstring(download.status);
  if (subtitle_.Text() != status)
    subtitle_.Text(status);
  Refresh();
}

void DownloadEntry::CancelPress() {
  ++action_generation_;
  if (pressed_action_generation_) {
    // ButtonBase fires Click during release, before the event reaches the row.
    // Dropping capture clears its native press before reusing the action slot.
    action_->control.ReleasePointerCaptures();
    pressed_action_generation_ = 0;
  }
  pressed_ = {};
  released_ = {};
  CancelDrag();
}

void DownloadEntry::Reset() {
  if (!id_)
    return;
  id_ = {};
  CancelPress();
  CancelFileDrag();
  command_.reset();
  can_open_ = false;
  hovered_ = false;
  drag_path_.clear();
  drag_picture_ = nullptr;
  Refresh();
}

void DownloadEntry::RefreshHover() {
  const bool hovered = id_ && context_.pointer_over(root_);
  if (hovered_ == hovered)
    return;
  hovered_ = hovered;
  Refresh();
}

void DownloadEntry::CancelDrag() {
  if (context_.download_press == this)
    context_.download_press = nullptr;
  ++drag_generation_;
  if (const auto pointer = std::exchange(drag_pointer_, nullptr))
    root_.ReleasePointerCapture(pointer);
}

void DownloadEntry::CancelFileDrag() noexcept try {
  if (file_drag_ && file_drag_.Status() == foundation::AsyncStatus::Started) {
    context_.download_drag_trace(DownloadDragTrace::kSourceCanceled);
    file_drag_.Cancel();
  }
} catch (...) {
}

winrt::fire_and_forget DownloadEntry::PrepareFileDrag(
    DownloadEntry* row,
    std::weak_ptr<int> alive,
    DownloadId id,
    winrt::hstring path,
    xaml::DragStartingEventArgs args,
    xaml::DragOperationDeferral deferral) {
  using namespace winrt::Windows::Storage;
  using namespace winrt::Windows::Graphics::Imaging;
  auto trace = DownloadDragTrace::kStorageUnavailable;
  try {
    const auto interaction = row->context_.download_drag_generation();
    const auto root = row->root_.XamlRoot();
    const auto file = co_await StorageFile::GetFileFromPathAsync(path);
    if (!alive.expired() && interaction &&
        interaction == row->context_.download_drag_generation() &&
        (row->starting_file_drag_ ||
         (row->file_drag_ &&
          row->file_drag_.Status() == foundation::AsyncStatus::Started)) &&
        row->id_ == id && row->root_.XamlRoot() == root &&
        !row->drag_path_.empty() && DownloadPrimaryHeld() &&
        row->context_.download_drag_owns_input(row->root_)) {
      auto files = winrt::single_threaded_vector<IStorageItem>();
      files.Append(file.as<IStorageItem>());
      args.Data().SetStorageItems(files, true);
      trace = DownloadDragTrace::kStorageReady;
      if (const auto& icon = row->drag_picture_) {
        try {
          args.DragUI().SetContentFromSoftwareBitmap(
              SoftwareBitmap::CreateCopyFromBuffer(
                  icon.PixelBuffer(), BitmapPixelFormat::Bgra8,
                  icon.PixelWidth(), icon.PixelHeight(),
                  BitmapAlphaMode::Premultiplied));
        } catch (...) {
          // The system's file preview remains available.
        }
      }
    }
  } catch (...) {
  }
  if (!alive.expired())
    row->context_.download_drag_trace(trace);
  if (trace != DownloadDragTrace::kStorageReady) {
    try {
      args.Cancel(true);
    } catch (...) {
    }
  }
  try {
    deferral.Complete();
  } catch (...) {
    // The source may have been torn down while the file was resolving.
  }
}

winrt::fire_and_forget DownloadEntry::WatchFileDrag(
    DownloadEntry* row,
    std::weak_ptr<int> alive,
    DragOperation operation,
    std::move_only_function<void()> finish) {
  try {
    (void)co_await operation;
  } catch (...) {
    if (!alive.expired())
      row->context_.download_drag_trace(DownloadDragTrace::kDropCanceled);
  }
  if (!alive.expired() && row->file_drag_ == operation)
    row->file_drag_ = nullptr;
  if (finish)
    finish();
}

void DownloadEntry::DragMoved(const xaml::Input::PointerRoutedEventArgs& args) {
  if (!drag_pointer_ || drag_pointer_.PointerId() != args.Pointer().PointerId())
    return;
  const auto point = args.GetCurrentPoint(root_);
  const auto before_release = context_.download_drag_generation();
  const bool held = DownloadPrimaryHeld();
  if (!held || !before_release ||
      before_release->first != drag_press_generation_) {
    context_.download_drag_trace(!held ? DownloadDragTrace::kButtonChanged
                                 : !before_release
                                     ? DownloadDragTrace::kSurfaceChanged
                                     : DownloadDragTrace::kInputChanged);
    pressed_ = {};
    released_ = {};
    CancelDrag();
    return;
  }
  const auto root = root_.XamlRoot();
  if (!root) {
    context_.download_drag_trace(DownloadDragTrace::kRowChanged);
    CancelDrag();
    return;
  }
  const auto scale = root.RasterizationScale();
  const auto dpi =
      static_cast<UINT>(std::lround(scale * USER_DEFAULT_SCREEN_DPI));
  const auto position = point.Position();
  if (std::abs(position.X - drag_origin_.X) * scale <
          GetSystemMetricsForDpi(SM_CXDRAG, dpi) &&
      std::abs(position.Y - drag_origin_.Y) * scale <
          GetSystemMetricsForDpi(SM_CYDRAG, dpi))
    return;

  pressed_ = {};
  released_ = {};
  CancelDrag();
  hovered_ = false;
  root_.Background(context_.brushes.transparent);
  Refresh();
  args.Handled(true);

  const auto interaction = context_.download_drag_generation();
  if (interaction != before_release) {
    context_.download_drag_trace(interaction && interaction->first !=
                                                    before_release->first
                                     ? DownloadDragTrace::kInputChanged
                                     : DownloadDragTrace::kSurfaceChanged);
    return;
  }
  const auto generation = drag_generation_;
  const auto id = id_;
  const std::weak_ptr<int> weak = lifetime_;
  const auto queued = root_.DispatcherQueue().TryEnqueue(
      [this, weak, root, generation, interaction, id, point] {
        if (weak.expired())
          return;
        if (generation != drag_generation_ || id != id_ || !root_.IsLoaded() ||
            root_.XamlRoot() != root) {
          context_.download_drag_trace(DownloadDragTrace::kRowChanged);
          return;
        }
        if (drag_path_.empty()) {
          context_.download_drag_trace(DownloadDragTrace::kIneligible);
          return;
        }
        if (const auto current = context_.download_drag_generation();
            current != interaction) {
          context_.download_drag_trace(
              current && current->first != interaction->first
                  ? DownloadDragTrace::kInputChanged
                  : DownloadDragTrace::kSurfaceChanged);
          return;
        }
        if ((bounds_ ? bounds_(root_) : context_.bounds(root_)).empty()) {
          context_.download_drag_trace(DownloadDragTrace::kBoundsEmpty);
          return;
        }
        if (!DownloadPrimaryHeld()) {
          context_.download_drag_trace(DownloadDragTrace::kButtonChanged);
          return;
        }
        if (!context_.download_drag_owns_input(root_)) {
          context_.download_drag_trace(DownloadDragTrace::kInputOwnedElsewhere);
          return;
        }
        auto finish = context_.begin_file_drag(root_, [this, weak] {
          if (!weak.expired())
            CancelFileDrag();
        });
        if (!finish)
          return;
        try {
          starting_file_drag_ = true;
          file_drag_ = root_.StartDragAsync(point);
          starting_file_drag_ = false;
          context_.download_drag_trace(DownloadDragTrace::kStarted);
          WatchFileDrag(this, weak, file_drag_, std::move(finish));
        } catch (...) {
          starting_file_drag_ = false;
          CancelFileDrag();
          file_drag_ = nullptr;
          context_.download_drag_trace(DownloadDragTrace::kDropCanceled);
          if (finish)
            finish();
        }
      });
  if (!queued)
    context_.download_drag_trace(DownloadDragTrace::kQueueFailed);
}

void DownloadEntry::Refresh() {
  const auto& background =
      hovered_ ? context_.brushes.hover : context_.brushes.transparent;
  if (root_.Background() != background)
    root_.Background(background);
  const bool visible = hovered_ && command_ &&
                       (!compact_ || command_ == DownloadCommand::kRemove);
  const int badge_span = compact_ ? (visible ? 2 : 3) : 1;
  if (controls::Grid::GetColumnSpan(badge_.Root()) != badge_span)
    controls::Grid::SetColumnSpan(badge_.Root(), badge_span);
  const auto value =
      visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
  if (action_->control.Visibility() != value)
    action_->control.Visibility(value);
  if (!command_)
    return;
  const bool show = command_ == DownloadCommand::kShowInFolder;
  action_->icon->SetRole(show ? IconRole::kFolder : IconRole::kClose);
  SetButtonText(*action_, show ? show_text_
                          : command_ == DownloadCommand::kRemove
                              ? remove_text_
                              : cancel_text_);
}
}  // namespace kr::win
