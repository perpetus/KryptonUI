#pragma once

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "native_motion.hpp"
#include "view_context.hpp"

namespace kr::win {

// The existing toolbar or popup grid owns capture only after a primary
// press moves past the tab drag threshold. Ordinary button clicks and
// context menus keep their native routing.
class ExtensionReorder {
 public:
  struct Tile {
    ActionId id;
    controls::Button button{nullptr};
    friend bool operator==(const Tile&, const Tile&) = default;
  };

  ExtensionReorder(ViewContext& context,
                   xaml::FrameworkElement root,
                   bool pinned)
      : context_(context), root_(std::move(root)), pinned_(pinned) {
    pressed_ = Handler([this](const Args& args) { Press(args); });
    moved_ = Handler([this](const Args& args) { Move(args); });
    released_ = Handler([this](const Args& args) { Release(args); });
    canceled_ = Handler([this](const Args& args) {
      if (source_ && !transferring_ &&
          args.Pointer().PointerId() == pointer_id_)
        Cancel();
    });
    using Element = xaml::UIElement;
    const auto add = [this](const auto& event, const auto& handler) {
      root_.AddHandler(event, handler, true);
    };
    add(Element::PointerPressedEvent(), pressed_);
    add(Element::PointerMovedEvent(), moved_);
    add(Element::PointerReleasedEvent(), released_);
    add(Element::PointerCanceledEvent(), canceled_);
    add(Element::PointerCaptureLostEvent(), canceled_);
    unloaded_ = root_.Unloaded(winrt::auto_revoke,
                               [this](auto&&, auto&&) { Cancel(false); });
    resized_ = root_.SizeChanged(winrt::auto_revoke,
                                 [this](auto&&, auto&&) { Cancel(false); });
  }

  ~ExtensionReorder() {
    lifetime_.reset();
    Cancel(false);
    using Element = xaml::UIElement;
    root_.RemoveHandler(Element::PointerPressedEvent(), pressed_);
    root_.RemoveHandler(Element::PointerMovedEvent(), moved_);
    root_.RemoveHandler(Element::PointerReleasedEvent(), released_);
    root_.RemoveHandler(Element::PointerCanceledEvent(), canceled_);
    root_.RemoveHandler(Element::PointerCaptureLostEvent(), canceled_);
  }

  void SetTiles(std::span<const Tile> tiles) {
    if (std::ranges::equal(tiles_, tiles))
      return;
    if (pending_ && !awaiting_layout_ && PublishedPreview(tiles)) {
      // Both presenters set the final order before publishing these keys.
      // Rebase after XAML arranges it, so the visual never visits its old slot.
      const auto generation = generation_;
      arranged_ = root_.LayoutUpdated(
          winrt::auto_revoke, [this, weak = std::weak_ptr<int>(lifetime_),
                               generation](auto&&, auto&&) {
            if (weak.expired() || generation != generation_ || !pending_)
              return;
            RebasePreview();
          });
      awaiting_layout_ = true;
    } else {
      Cancel(false);
    }
    tiles_.assign(tiles.begin(), tiles.end());
    tile_bounds_.reserve(tiles_.size());
    visuals_.reserve(tiles_.size());
  }

  [[nodiscard]] bool IsDragging() const noexcept { return dragging_; }

  void Cancel(bool animate = true) noexcept try {
    ++generation_;
    arranged_.revoke();
    StopCommitCompletion();
    awaiting_layout_ = false;
    pending_.reset();
    target_.reset();
    const auto captured = std::exchange(dragging_, false);
    source_.reset();
    if (captured)
      DropCapture();
    if (!visuals_.empty()) {
      for (auto& visual : visuals_)
        Shift(visual, {}, animate && Motion());
      if (!animate)
        visuals_.clear();
    }
  } catch (...) {
  }

 private:
  using Visual = winrt::Microsoft::UI::Composition::Visual;
  using Vector3 = winrt::Windows::Foundation::Numerics::float3;
  struct TileVisual {
    Visual visual;
    Vector3 target{};
  };
  struct Drop {
    std::size_t from;
    std::size_t to;
  };
  using Args = xaml::Input::PointerRoutedEventArgs;

  static IInspectable Handler(auto callback) {
    return winrt::box_value(xaml::Input::PointerEventHandler(
        [callback = std::move(callback)](auto&&, const Args& args) {
          try {
            callback(args);
          } catch (const winrt::hresult_error&) {
            // The owning visual may disconnect during a routed event.
          }
        }));
  }

  std::optional<std::size_t> Hit(Point at) const {
    for (std::size_t i = 0; i < tile_bounds_.size(); ++i)
      if (tile_bounds_[i].Contains(at))
        return i;
    return std::nullopt;
  }

  Point LocalPoint(const Args& args) const {
    const auto at = args.GetCurrentPoint(root_).Position();
    return {at.X, at.Y};
  }

  void MeasureTiles() {
    tile_bounds_.clear();
    const auto root = context_.bounds(root_);
    const auto width = root_.ActualWidth(), height = root_.ActualHeight();
    if (root.empty() || width <= 0 || height <= 0)
      return;
    const auto sx = static_cast<float>(width / root.width);
    const auto sy = static_cast<float>(height / root.height);
    for (const auto& tile : tiles_) {
      const auto rect = context_.bounds(tile.button);
      if (rect.empty() || tile.button.Visibility() != xaml::Visibility::Visible)
        tile_bounds_.push_back({});
      else
        tile_bounds_.push_back({(rect.x - root.x) * sx, (rect.y - root.y) * sy,
                                rect.width * sx, rect.height * sy});
    }
  }

  void Press(const Args& args) {
    Cancel(false);
    using winrt::Microsoft::UI::Input::PointerDeviceType;
    const auto point = args.GetCurrentPoint(root_);
    if (tiles_.size() < 2 ||
        args.Pointer().PointerDeviceType() != PointerDeviceType::Mouse ||
        !point.Properties().IsLeftButtonPressed())
      return;
    MeasureTiles();
    const auto at = point.Position();
    origin_ = {at.X, at.Y};
    source_ = Hit(origin_);
    if (source_)
      pointer_id_ = args.Pointer().PointerId();
  }

  void Move(const Args& args) {
    if (!source_ || args.Pointer().PointerId() != pointer_id_)
      return;
    try {
      const auto point = args.GetCurrentPoint(root_);
      if (!point.Properties().IsLeftButtonPressed()) {
        Cancel();
        return;
      }
      if (!dragging_) {
        const auto at = point.Position();
        const auto scale = root_.XamlRoot().RasterizationScale();
        if (std::abs(at.X - origin_.x) * scale < GetSystemMetrics(SM_CXDRAG) &&
            std::abs(at.Y - origin_.y) * scale < GetSystemMetrics(SM_CYDRAG))
          return;
        transferring_ = true;
        tiles_[*source_].button.ReleasePointerCapture(args.Pointer());
        dragging_ = root_.CapturePointer(args.Pointer());
        transferring_ = false;
        if (!dragging_) {
          Cancel();
          return;
        }
        Lift();
        context_.hover_changed();
      }
      args.Handled(true);
      const auto at = LocalPoint(args);
      Follow(at);
      const auto hit = Hit(at);
      SetTarget(hit == source_ ? std::nullopt : hit);
    } catch (const winrt::hresult_error&) {
      transferring_ = false;
      Cancel();
    }
  }

  void Release(const Args& args) {
    if (!source_ || args.Pointer().PointerId() != pointer_id_)
      return;
    const auto from = *source_;
    const auto action = tiles_[from].id;
    const auto to = dragging_ ? Hit(LocalPoint(args)) : std::nullopt;
    if (dragging_)
      args.Handled(true);
    if (!to || *to == from) {
      Cancel();
      return;
    }

    SetTarget(to);
    pending_ = Drop{from, *to};
    dragging_ = false;
    source_.reset();
    DropCapture();
    FinishDropPreview(visuals_[from], SlotOffset(from, *to));
    context_.delegate.OnExtensionActionMoved(action, pinned_, *to);
    if (!commit_ && pending_ && !awaiting_layout_) {
      // A rejected request must not leave translated hit targets behind.
      // Let the host's posted publication and coalesced render run first.
      const auto generation = generation_;
      (void)root_.DispatcherQueue().TryEnqueue(
          winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
          [this, weak = std::weak_ptr<int>(lifetime_), generation] {
            if (!weak.expired() && generation == generation_ && pending_ &&
                !awaiting_layout_)
              Cancel(false);
          });
    }
  }

  static std::size_t PreviewIndex(std::size_t index, Drop drop) noexcept {
    if (index == drop.from)
      return drop.to;
    if (drop.from < index && index <= drop.to)
      return index - 1;
    if (drop.to <= index && index < drop.from)
      return index + 1;
    return index;
  }

  bool PublishedPreview(std::span<const Tile> published) const {
    if (published.size() != tiles_.size())
      return false;
    for (std::size_t i = 0; i < tiles_.size(); ++i)
      if (tiles_[i] != published[PreviewIndex(i, *pending_)])
        return false;
    return true;
  }

  Vector3 SlotOffset(std::size_t from, std::size_t to) const noexcept {
    return {tile_bounds_[to].x - tile_bounds_[from].x,
            tile_bounds_[to].y - tile_bounds_[from].y, 0};
  }

  bool Motion() const noexcept {
    return context_.motion.Enabled(context_.brushes.high_contrast());
  }

  void Lift() {
    using xaml::Hosting::ElementCompositionPreview;
    visuals_.clear();
    for (const auto& tile : tiles_) {
      ElementCompositionPreview::SetIsTranslationEnabled(tile.button, true);
      visuals_.push_back(
          {ElementCompositionPreview::GetElementVisual(tile.button)});
    }
    const auto& button = tiles_[*source_].button;
    lifted_ = button;
    source_z_ = controls::Canvas::GetZIndex(button);
    source_opacity_ = button.Opacity();
    controls::Canvas::SetZIndex(button, source_z_ + 1);
    button.Opacity(source_opacity_ * kTokens.tab_drag.ghost_opacity);

    using winrt::Microsoft::UI::Input::InputSystemCursor;
    using winrt::Microsoft::UI::Input::InputSystemCursorShape;
    if (!cursor_)
      cursor_ = InputSystemCursor::Create(InputSystemCursorShape::SizeAll);
    const auto element = root_.as<xaml::IUIElementProtected>();
    old_cursor_ = element.ProtectedCursor();
    element.ProtectedCursor(cursor_);
    cursor_owned_ = true;
  }

  void DropCapture() {
    if (lifted_) {
      controls::Canvas::SetZIndex(lifted_, source_z_);
      lifted_.Opacity(source_opacity_);
      lifted_ = nullptr;
    }
    if (cursor_owned_) {
      root_.as<xaml::IUIElementProtected>().ProtectedCursor(old_cursor_);
      old_cursor_ = nullptr;
      cursor_owned_ = false;
    }
    root_.ReleasePointerCaptures();
    context_.hover_changed();
  }

  void Follow(Point point) {
    auto& tile = visuals_[*source_];
    const Vector3 offset{point.x - origin_.x, point.y - origin_.y, 0};
    if (tile.target != offset) {
      tile.target = offset;
      tile.visual.Properties().InsertVector3(L"Translation", offset);
    }
  }

  void SetTarget(std::optional<std::size_t> target) {
    if (target_ == target)
      return;
    target_ = target;
    const Drop drop{*source_, target.value_or(*source_)};
    const bool animate = Motion();
    for (std::size_t i = 0; i < visuals_.size(); ++i)
      if (i != drop.from)
        Shift(visuals_[i], SlotOffset(i, PreviewIndex(i, drop)), animate);
  }

  void Shift(TileVisual& tile, Vector3 to, bool animate, Vector3 delta = {}) {
    if (animate && tile.target == to && delta == Vector3{})
      return;
    tile.target = to;
    if (!animate) {
      tile.visual.StopAnimation(L"Translation");
      tile.visual.Properties().InsertVector3(L"Translation", to);
      return;
    }
    if (!shift_) {
      const auto compositor = tile.visual.Compositor();
      const auto& motion = kTokens.essentials_grid;
      shift_ = compositor.CreateVector3KeyFrameAnimation();
      shift_.InsertExpressionKeyFrame(0, L"this.StartingValue - change");
      shift_.InsertExpressionKeyFrame(1, L"destination",
                                      Bezier(compositor, motion.reflow_easing));
    }
    shift_.SetVector3Parameter(L"change", delta);
    shift_.SetVector3Parameter(L"destination", to);
    shift_.Duration(
        Ms(context_.motion.Duration(kTokens.essentials_grid.reflow_ms)));
    tile.visual.StartAnimation(L"Translation", shift_);
  }

  void FinishDropPreview(TileVisual& tile, Vector3 target) {
    if (!Motion() || tile.target == target) {
      Shift(tile, target, false);
      return;
    }
    using namespace winrt::Microsoft::UI::Composition;
    const auto generation = generation_;
    commit_ = tile.visual.Compositor().CreateScopedBatch(
        CompositionBatchTypes::Animation);
    commit_completed_ =
        commit_.Completed([this, weak = std::weak_ptr<int>(lifetime_),
                           generation](auto&&, auto&&) {
          if (!weak.expired() && generation == generation_ && pending_ &&
              !awaiting_layout_)
            Cancel();
        });
    Shift(tile, target, true);
    commit_.End();
  }

  void StopCommitCompletion() {
    if (commit_) {
      commit_.Completed(commit_completed_);
      commit_ = nullptr;
    }
  }

  void RebasePreview() noexcept try {
    arranged_.revoke();
    awaiting_layout_ = false;
    StopCommitCompletion();
    const auto drop = *std::exchange(pending_, std::nullopt);
    const bool animate = Motion();
    for (std::size_t i = 0; i < visuals_.size(); ++i) {
      const auto to = PreviewIndex(i, drop);
      if (i != to)
        Shift(visuals_[i], {}, animate, SlotOffset(i, to));
    }
  } catch (const winrt::hresult_error&) {
    Cancel(false);
  }

  ViewContext& context_;
  xaml::FrameworkElement root_;
  bool pinned_;
  std::vector<Tile> tiles_;
  std::vector<Rect> tile_bounds_;
  std::vector<TileVisual> visuals_;
  std::optional<std::size_t> source_, target_;
  std::optional<Drop> pending_;
  winrt::Microsoft::UI::Composition::Vector3KeyFrameAnimation shift_{nullptr};
  winrt::Microsoft::UI::Composition::CompositionScopedBatch commit_{nullptr};
  winrt::event_token commit_completed_;
  controls::Button lifted_{nullptr};
  winrt::Microsoft::UI::Input::InputCursor cursor_{nullptr},
      old_cursor_{nullptr};
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  std::uint64_t generation_ = 0;
  Point origin_;
  std::uint32_t pointer_id_ = 0;
  double source_opacity_ = 1;
  int source_z_ = 0;
  bool dragging_ = false, transferring_ = false;
  bool awaiting_layout_ = false, cursor_owned_ = false;
  IInspectable pressed_, moved_, released_, canceled_;
  xaml::FrameworkElement::LayoutUpdated_revoker arranged_;
  xaml::FrameworkElement::Unloaded_revoker unloaded_;
  xaml::FrameworkElement::SizeChanged_revoker resized_;
};

}  // namespace kr::win
