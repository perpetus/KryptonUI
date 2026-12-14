#include "library_spaces.hpp"

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "krypton/ui/design/library_spaces.generated.hpp"
#include "library_space_card.hpp"
#include "native_appearance.hpp"
#include "tab_list.hpp"
#include "view_context.hpp"

namespace kr::win {
namespace {
constexpr auto& kSpaces = design::kLibrarySpacesTokens.library_spaces;
constexpr double kStep = kSpaces.card_width + kSpaces.card_gap;
namespace hosting = xaml::Hosting;
namespace composition = winrt::Microsoft::UI::Composition;
using winrt::Microsoft::UI::Input::PointerUpdateKind;
}  // namespace

struct LibrarySpaces::Slot {
  SpaceId id;
  std::uint64_t seen = 0;
  controls::Border frame;
  composition::Visual visual{nullptr};
  std::unique_ptr<LibrarySpaceCard> card;
  std::size_t count = 0;
  float shift = 0;
};

LibrarySpaces::LibrarySpaces(ViewContext& context,
                             TabList& sidebar,
                             Task create)
    : context_(context), sidebar_(sidebar) {
  root_.HorizontalScrollMode(controls::ScrollMode::Enabled);
  root_.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Hidden);
  root_.VerticalScrollMode(controls::ScrollMode::Disabled);
  root_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
  root_.HorizontalContentAlignment(xaml::HorizontalAlignment::Left);
  root_.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
  root_.Content(cards_);
  cards_.Orientation(controls::Orientation::Horizontal);
  cards_.Spacing(kSpaces.card_gap);
  cards_.Padding({kSpaces.card_padding, kSpaces.card_block_padding,
                  kSpaces.card_padding, kSpaces.card_block_padding});
  add_ = IconButton(context_.brushes, L"\uE710", L"", std::move(create));
  add_->control.AllowFocusOnInteraction(false);
  add_->control.VerticalAlignment(xaml::VerticalAlignment::Center);
  add_->control.Width(kSpaces.add_size);
  add_->control.Height(kSpaces.add_size);
  add_->control.Padding({});
  SetChromeCorners(add_->control, UniformCorners(kSpaces.add_size / 2));
  add_->glyph.FontSize(kSpaces.icon_size);
  for (const auto* key : {L"ButtonBackground", L"ButtonBackgroundPointerOver",
                          L"ButtonBackgroundPressed"})
    add_->control.Resources().Insert(winrt::box_value(key), add_fill_);
  cards_.Children().Append(add_->control);
  scrolled_ = root_.ViewChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
    if (drag_.space)
      UpdateCardMove();
    ViewportChanged();
  });
  sized_ = root_.SizeChanged(winrt::auto_revoke,
                             [this](auto&&, auto&&) { ViewportChanged(); });
}

LibrarySpaces::~LibrarySpaces() {
  Close();
}

void LibrarySpaces::Render(const ShellViewModel& vm) {
  const bool opened = !std::exchange(open_, true);
  window_active_ = vm.header.window_active;
  move_enabled_ = vm.library.capabilities.move_spaces;
  const auto spaces = vm.library.spaces;
  if (drag_.space &&
      (!window_active_ || !move_enabled_ || spaces.size() != order_.size() ||
       !std::equal(spaces.begin(), spaces.end(), order_.begin(),
                   [](const auto& space, const auto* slot) {
                     return space.id == slot->id;
                   })))
    CancelCardMove();
  ++generation_;
  if (opened ||
      vm.changed.HasAny(Dirty::kTabs | Dirty::kSpaces | Dirty::kActiveTab)) {
    active_rows_.clear();
    active_space_ = {};
    active_count_ = 0;
    if (const auto active =
            std::ranges::find(spaces, true, &LibrarySpaceVm::active);
        active != spaces.end()) {
      active_space_ = active->id;
      active_count_ = active->tab_count;
      for (const auto& row :
           vm.library.space_rows.subspan(active->first, active->count))
        if (row.tab && row.movable)
          active_rows_.push_back(
              {.tab = row.tab, .index = row.index, .movable = true});
    }
  }
  const auto children = cards_.Children();
  order_.clear();
  for (std::uint32_t i = 0; i < spaces.size(); ++i) {
    const auto& space = spaces[i];
    auto& slot = slots_[space.id];
    if (!slot) {
      slot = std::make_unique<Slot>();
      slot->id = space.id;
      slot->frame.Width(kSpaces.card_width);
      hosting::ElementCompositionPreview::SetIsTranslationEnabled(slot->frame,
                                                                  true);
      slot->visual =
          hosting::ElementCompositionPreview::GetElementVisual(slot->frame);
      slot->card =
          std::make_unique<LibrarySpaceCard>(context_, *this, space.id);
      slot->frame.Child(slot->card->Root());
    }
    slot->seen = generation_;
    slot->count = space.tab_count;
    order_.push_back(slot.get());
    if (i < children.Size() && children.GetAt(i) == slot->frame)
      continue;
    if (std::uint32_t old = 0; children.IndexOf(slot->frame, old))
      children.RemoveAt(old);
    children.InsertAt(i, slot->frame);
  }
  while (children.Size() > order_.size() + 1)
    children.RemoveAt(static_cast<std::uint32_t>(order_.size()));
  std::erase_if(slots_, [this](const auto& value) {
    return value.second->seen != generation_;
  });
  SetButtonText(*add_, NativeText(UiText::kSettingsCreateWorkspace, vm.text));
  const bool contrast = context_.brushes.high_contrast();
  const auto fill =
      contrast ? context_.brushes.active.Color()
               : NativeColor(AccentButtonColor(vm.library.palette.accent,
                                               context_.brushes.dark()));
  if (add_fill_.Color() != fill)
    add_fill_.Color(fill);
  if (add_->control.Background() != add_fill_)
    add_->control.Background(add_fill_);
  const auto ink = contrast ? context_.brushes.text
                            : context_.brushes.For(Color{kSpaces.add_ink});
  if (add_->glyph.Foreground() != ink)
    add_->glyph.Foreground(ink);
  add_->control.Visibility(vm.library.capabilities.edit_spaces
                               ? xaml::Visibility::Visible
                               : xaml::Visibility::Collapsed);
  rendered_ = opened ? std::pair<std::size_t, std::size_t>{} : VisibleRange();
  for (std::size_t i = 0; i < order_.size(); ++i) {
    auto& card = *order_[i]->card;
    const auto& space = spaces[i];
    const bool nearby = space.active || card.HasRowInteraction() ||
                      (i >= rendered_.first && i < rendered_.second);
    card.Render(space,
                nearby ? vm.library.space_rows.subspan(space.first, space.count)
                     : std::span<const LibrarySpaceRowVm>{},
                vm, nearby);
  }
}

std::pair<std::size_t, std::size_t> LibrarySpaces::VisibleRange() const {
  const auto viewport = root_.ViewportWidth();
  if (viewport <= 0)
    return {};
  const auto offset = root_.HorizontalOffset() - kSpaces.card_padding;
  const auto first = std::floor((offset - kSpaces.preload_distance) / kStep);
  const auto last =
      std::ceil((offset + viewport + kSpaces.preload_distance) / kStep);
  return {
      std::min(order_.size(), static_cast<std::size_t>(std::max(0.0, first))),
      std::min(order_.size(), static_cast<std::size_t>(std::max(0.0, last)))};
}

void LibrarySpaces::ViewportChanged() {
  if (open_ && VisibleRange() != rendered_)
    context_.delegate.OnLibraryViewportChanged();
}

void LibrarySpaces::BeginCardMove(
    SpaceId id,
    const xaml::UIElement& handle,
    const xaml::Input::PointerRoutedEventArgs& args) {
  if (drag_.space || !open_ || !window_active_ || !move_enabled_ ||
      args.GetCurrentPoint(handle).Properties().PointerUpdateKind() !=
          PointerUpdateKind::LeftButtonPressed)
    return;
  const auto found = std::ranges::find(order_, id, &Slot::id);
  if (found == order_.end())
    return;
  const auto pointer = args.Pointer();
  if (!handle.CapturePointer(pointer))
    return;
  const auto index = static_cast<std::size_t>(found - order_.begin());
  const auto x = args.GetCurrentPoint(root_).Position().X;
  drag_ = {id, handle, pointer, index, index, x, x, root_.HorizontalOffset()};
  auto& slot = **found;
  controls::Canvas::SetZIndex(slot.frame, 1);
  slot.card->SetRaised(true);
  // Registration is drag-local. Escape, capture loss, and teardown revoke it.
  drag_frame_ = media::CompositionTarget::Rendering(
      [this, weak = std::weak_ptr(lifetime_)](auto&&, auto&&) {
        if (!weak.expired())
          ScrollCardMove();
      });
  watching_frames_ = true;
  args.Handled(true);
}

void LibrarySpaces::MoveCardPointer(
    const xaml::Input::PointerRoutedEventArgs& args) {
  if (!drag_.pointer || drag_.pointer.PointerId() != args.Pointer().PointerId())
    return;
  drag_.pointer_x = args.GetCurrentPoint(root_).Position().X;
  UpdateCardMove();
  args.Handled(true);
}

void LibrarySpaces::UpdateCardMove() {
  const auto delta =
      static_cast<float>(drag_.pointer_x - drag_.start_x +
                         root_.HorizontalOffset() - drag_.start_scroll);
  ShiftCard(*order_[drag_.from], delta, false);
  const double center = drag_.from * kStep + delta;
  std::size_t to = 0;
  for (std::size_t i = 0; i < order_.size(); ++i)
    if (i != drag_.from && i * kStep < center)
      ++to;
  if (std::exchange(drag_.to, to) == to)
    return;
  for (std::size_t i = 0; i < order_.size(); ++i) {
    if (i == drag_.from)
      continue;
    const float shift = drag_.from < i && i <= to   ? -kStep
                        : to <= i && i < drag_.from ? kStep
                                                    : 0.0;
    ShiftCard(*order_[i], shift, true);
  }
}

void LibrarySpaces::ShiftCard(Slot& slot, float offset, bool animate) {
  if (std::exchange(slot.shift, offset) == offset && animate)
    return;
  const winrt::Windows::Foundation::Numerics::float3 translation{offset, 0, 0};
  if (!animate || !context_.motion.Enabled(context_.brushes.high_contrast())) {
    slot.visual.StopAnimation(L"Translation");
    slot.visual.Properties().InsertVector3(L"Translation", translation);
    return;
  }
  if (!shift_) {
    const auto compositor = slot.visual.Compositor();
    shift_ = compositor.CreateVector3KeyFrameAnimation();
    shift_.InsertExpressionKeyFrame(0, L"this.StartingValue");
    shift_.InsertExpressionKeyFrame(1, L"destination",
                                    Bezier(compositor, kSpaces.drag_easing));
  }
  shift_.Duration(Ms(context_.motion.Duration(kSpaces.drag_duration)));
  shift_.SetVector3Parameter(L"destination", translation);
  slot.visual.StartAnimation(L"Translation", shift_);
}

void LibrarySpaces::ScrollCardMove() {
  if (!drag_.space)
    return;
  const auto viewport = root_.ViewportWidth();
  if (viewport <= 0 || (drag_.pointer_x >= kSpaces.drag_edge &&
                        drag_.pointer_x <= viewport - kSpaces.drag_edge))
    return;
  const auto before = root_.HorizontalOffset();
  const auto after = std::clamp(
      before + (drag_.pointer_x < kSpaces.drag_edge ? -kSpaces.drag_step
                                                    : kSpaces.drag_step),
      0.0, root_.ScrollableWidth());
  if (before != after)
    (void)root_.ChangeView(after, nullptr, nullptr, true);
}

void LibrarySpaces::ReleaseCardPointer(
    const xaml::Input::PointerRoutedEventArgs& args) {
  if (!drag_.pointer || drag_.pointer.PointerId() != args.Pointer().PointerId())
    return;
  if (args.GetCurrentPoint(root_).Properties().PointerUpdateKind() !=
      PointerUpdateKind::LeftButtonReleased)
    return;
  MoveCardPointer(args);
  const auto id = drag_.space;
  const auto from = drag_.from;
  const auto to = drag_.to;
  CancelCardMove();
  if (from != to)
    context_.delegate.OnLibrarySpaceMove(id, to);
}

void LibrarySpaces::CancelCardMove(std::uint32_t pointer_id) {
  if (!drag_.pointer || (pointer_id && drag_.pointer.PointerId() != pointer_id))
    return;
  const auto drag = std::exchange(drag_, {});
  if (std::exchange(watching_frames_, false))
    media::CompositionTarget::Rendering(drag_frame_);
  if (auto found = slots_.find(drag.space); found != slots_.end()) {
    controls::Canvas::SetZIndex(found->second->frame, 0);
    found->second->card->SetRaised(false);
  }
  for (auto* slot : order_)
    ShiftCard(*slot, 0, false);
  drag.handle.ReleasePointerCapture(drag.pointer);
  context_.hover_changed();
}

void LibrarySpaces::MoveCardWithKey(SpaceId id, int step) {
  if (!open_ || !window_active_ || !move_enabled_ || drag_.space)
    return;
  const auto found = std::ranges::find(order_, id, &Slot::id);
  if (found == order_.end())
    return;
  const auto index = (found - order_.begin()) + step;
  if (index >= 0 && static_cast<std::size_t>(index) < order_.size())
    context_.delegate.OnLibrarySpaceMove(id, static_cast<std::size_t>(index));
}

bool LibrarySpaces::DropTab(SpaceId source,
                            TabId tab,
                            Point point,
                            bool commit) {
  if (!open_ || !window_active_ || drag_.space)
    return false;
  const auto viewport = context_.bounds(root_);
  if (!viewport.Contains(point)) {
    if (source && active_space_ && source != active_space_ &&
        context_.bounds(sidebar_.Root()).Contains(point)) {
      if (!drop_on_sidebar_)
        ClearTabTarget();
      drop_on_sidebar_ = true;
      const auto index =
          sidebar_.LibraryDropIndex(point, active_rows_, active_count_);
      if (commit) {
        ClearTabTarget();
        context_.delegate.OnLibrarySpaceTabMove(tab, active_space_, index);
      }
      return true;
    }
    ClearTabTarget();
    return false;
  }
  const double x =
      point.x - viewport.x + root_.HorizontalOffset() - kSpaces.card_padding;
  if (x < 0 || x >= kStep * order_.size() ||
      std::fmod(x, kStep) >= kSpaces.card_width) {
    ClearTabTarget();
    return false;
  }
  const auto& slot = *order_[static_cast<std::size_t>(x / kStep)];
  if (slot.id == (source ? source : active_space_)) {
    ClearTabTarget();
    return false;
  }
  if (drop_space_ != slot.id)
    ClearTabTarget();
  drop_space_ = slot.id;
  const auto index = slot.card->DropIndex(point, slot.count);
  if (commit) {
    ClearTabTarget();
    context_.delegate.OnLibrarySpaceTabMove(tab, slot.id, index);
  }
  return true;
}

void LibrarySpaces::ClearTabTarget() {
  if (std::exchange(drop_on_sidebar_, false))
    sidebar_.ClearLibraryInsertion();
  if (const auto id = std::exchange(drop_space_, {}); id) {
    const auto slot = slots_.find(id);
    if (slot != slots_.end())
      slot->second->card->ClearInsertion();
  }
}

void LibrarySpaces::Close() {
  open_ = false;
  ClearTabTarget();
  CancelCardMove();
  for (const auto& [id, slot] : slots_)
    slot->card->Close();
}

void LibrarySpaces::RefreshHover() {
  if (!open_)
    return;
  for (const auto* slot : order_)
    slot->card->RefreshHover();
}

TabList* LibrarySpaces::TabsFor(TabId tab) const {
  if (open_)
    for (const auto* slot : order_)
      if (auto* tabs = slot->card->TabsFor(tab))
        return tabs;
  return nullptr;
}

TabList* LibrarySpaces::TabsFor(SpaceId space, FolderId folder) const {
  const auto slot = slots_.find(space);
  return open_ && slot != slots_.end() ? slot->second->card->TabsFor(folder)
                                       : nullptr;
}

bool LibrarySpaces::IsComposing() const noexcept {
  return std::ranges::any_of(slots_, [](const auto& entry) {
    return entry.second->card->IsComposing();
  });
}

bool LibrarySpaces::HandleEscape() {
  if (drag_.space) {
    CancelCardMove();
    return true;
  }
  for (const auto& [id, slot] : slots_)
    if (slot->card->HandleEscape())
      return true;
  return false;
}
}  // namespace kr::win
