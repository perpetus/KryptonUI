#include "icon_view.hpp"

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.Xaml.Interop.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <utility>

#include "icon_outline.hpp"
#include "krypton/ui/design/icon_packs.generated.hpp"
#include "native_motion.hpp"
#include "native_theme.hpp"

namespace kr::win {
namespace {
namespace packs = design::icon_packs;
constexpr auto& kSwap = design::kTokens.icon_packs;

const packs::PackIcon& Lookup(IconPack pack, IconRole role) noexcept {
  return packs::kIcons[static_cast<std::size_t>(pack)]
                      [static_cast<std::size_t>(role)];
}

xaml::Shapes::Path Parse(std::wstring_view data) {
  const auto markup = std::format(
      LR"(<Path xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" Data="{}" />)",
      data);
  return xaml::Markup::XamlReader::Load(markup).as<xaml::Shapes::Path>();
}

void Show(const xaml::UIElement& element, bool visible) {
  const auto value =
      visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
  if (element.Visibility() != value)
    element.Visibility(value);
}
}  // namespace

static_assert(packs::kPackCount == kIconPackCount);

void IconViewDeleter::operator()(IconView* view) const noexcept {
  delete view;
}

bool IconSet::Animates() const noexcept {
  return motion_.Enabled(brushes_.high_contrast());
}

controls::PathIcon IconSet::Path(IconRole role,
                                 double size,
                                 bool mirror,
                                 IconSurface surface) {
  controls::PathIcon icon;
  SetPathRole(icon, role, size, mirror, surface);
  return icon;
}

controls::PathIcon IconSet::PreviewPath(IconPack pack,
                                        IconRole role,
                                        double size) {
  controls::PathIcon icon;
  icon.Width(size);
  icon.Height(size);
  icon.IsHitTestVisible(false);
  icon.Foreground(brushes_.text);
  NativePath path{
      winrt::make_weak(icon), winrt::get_abi(icon), role, size, false,
      IconSurface::kChrome};
  PaintPath(icon, path, pack, false);
  return icon;
}

void IconSet::SetPathRole(const controls::PathIcon& icon,
                          IconRole role,
                          double size,
                          bool mirror,
                          IconSurface surface) {
  const auto identity = winrt::get_abi(icon);
  const auto found = path_indices_.find(identity);
  if (found != path_indices_.end()) {
    auto& path = paths_[found->second];
    if (path.icon.get() == icon && path.role == role && path.size == size &&
        path.mirror == mirror && path.surface == surface)
      return;
  }
  icon.Width(size);
  icon.Height(size);
  icon.IsHitTestVisible(false);
  if (mirror)
    icon.ClearValue(xaml::FrameworkElement::FlowDirectionProperty());
  else
    icon.FlowDirection(xaml::FlowDirection::LeftToRight);
  NativePath path{
      winrt::make_weak(icon), identity, role, size, mirror, surface};
  if (found != path_indices_.end()) {
    auto& previous = paths_[found->second];
    if (previous.icon.get() == icon) {
      path.enabled = previous.enabled;
      path.accent = previous.accent;
      path.accent_shape = previous.accent_shape;
    }
    PaintPath(icon, path, pack_);
    previous = std::move(path);
    return;
  }
  PaintPath(icon, path, pack_);
  paths_.push_back(std::move(path));
  try {
    path_indices_.emplace(identity, paths_.size() - 1);
  } catch (...) {
    paths_.pop_back();
    throw;
  }
  if (++paths_added_ >= 32 && !refresh_queued_)
    PrunePaths();
}

void IconSet::PrunePaths() {
  std::erase_if(paths_, [this](const NativePath& path) {
    if (path.icon.get())
      return false;
    path_indices_.erase(path.identity);
    return true;
  });
  for (std::size_t i = 0; i < paths_.size(); ++i)
    path_indices_.find(paths_[i].identity)->second = i;
  paths_added_ = 0;
}

void IconSet::SetPathEnabled(const controls::PathIcon& icon, bool enabled) {
  const auto found = path_indices_.find(winrt::get_abi(icon));
  if (found == path_indices_.end())
    return;
  auto& path = paths_[found->second];
  if (path.enabled == enabled)
    return;
  path.enabled = enabled;
  if (path.accent)
    path.accent.IsVisible(enabled && path.accent_current);
}

void IconSet::PaintPath(const controls::PathIcon& icon,
                        NativePath& entry,
                        IconPack pack,
                        bool accent) {
  const auto role = entry.role;
  const auto* source = &Lookup(pack, role);
  if (entry.painted == source) {
    if (accent)
      PaintNativeAccent(icon, entry, false);
    return;
  }
  std::wstring_view data = source->data;
  if (source->stroke > 0) {
    auto& outline = outlines_[static_cast<std::size_t>(pack)]
                             [static_cast<std::size_t>(role)];
    if (outline.empty()) {
      try {
        outline = WidenIconOutline(data, source->fill,
                                   static_cast<float>(source->stroke));
      } catch (...) {
        // An unsupported outline falls back once for this role and pack.
        outline = L"-";
      }
    }
    if (outline == L"-") {
      source = &Lookup(IconPack::kFluent, role);
      data = source->data;
    } else {
      data = outline;
    }
  }
  const auto path = Parse(data);
  const auto geometry = path.Data();
  path.Data(nullptr);
  const auto scale =
      static_cast<float>(entry.size / std::max(source->width, source->height));
  // WinUI's GetPrintGeometry returns a null geometry for an identity transform.
  if (scale != 1.0f) {
    media::ScaleTransform transform;
    transform.ScaleX(scale);
    transform.ScaleY(scale);
    geometry.Transform(transform);
  }
  icon.Data(geometry);
  entry.painted = source;
  if (accent)
    PaintNativeAccent(icon, entry, true);
}

void IconSet::PaintNativeAccent(const controls::PathIcon& icon,
                                NativePath& entry,
                                bool changed) {
  if (changed && entry.accent) {
    entry.accent.IsVisible(false);
    entry.accent_current = false;
  }
  if (!two_tone_ || entry.painted->accent.empty()) {
    return;
  }
  if (!changed && entry.accent_current)
    return;
  try {
    const auto& source = *entry.painted;
    auto& cached = accent_paths_[static_cast<std::size_t>(pack_)]
                                [static_cast<std::size_t>(entry.role)];
    if (!cached) {
      cached.emplace(nullptr);
      *cached = MakeIconCompositionPath(
          source.accent, static_cast<float>(source.accent_stroke));
    }
    if (!*cached)
      return;
    const auto compositor =
        xaml::Hosting::ElementCompositionPreview::GetElementVisual(icon)
            .Compositor();
    auto geometry = compositor.CreatePathGeometry(*cached);
    if (!entry.accent) {
      entry.accent = compositor.CreateShapeVisual();
      entry.accent_shape = compositor.CreateSpriteShape();
      entry.accent.Shapes().Append(entry.accent_shape);
      xaml::Hosting::ElementCompositionPreview::SetElementChildVisual(
          icon, entry.accent);
    }
    entry.accent_shape.Geometry(geometry);
    entry.accent_shape.FillBrush(AccentBrush(entry.surface, compositor));
    const auto scale =
        static_cast<float>(entry.size / std::max(source.width, source.height));
    entry.accent_shape.Scale({scale, scale});
    const auto size = static_cast<float>(entry.size);
    entry.accent.Size({size, size});
    entry.accent_current = true;
    entry.accent.IsVisible(entry.enabled);
  } catch (const winrt::hresult_error&) {
    entry.accent_current = false;
    if (entry.accent)
      entry.accent.IsVisible(false);
  }
}

void IconSet::SetPack(IconPack pack, bool animate) {
  if (static_cast<std::size_t>(pack) >= packs::kPackCount || pack == pack_)
    return;
  pack_ = pack;
  animate_ = animate && Animates();
  next_icon_ = next_path_ = 0;
  QueueRefresh();
}

void IconSet::QueueRefresh() {
  if (refresh_queued_)
    return;
  const auto queue =
      winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
  if (!queue)
    return;
  refresh_queued_ = queue.TryEnqueue(
      winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
      [this, alive = std::weak_ptr<int>(lifetime_)] {
        if (!alive.expired()) {
          refresh_queued_ = false;
          Refresh();
        }
      });
}

void IconSet::Refresh() {
  // A pack can affect a large realized list. Keep the work out of Render
  // and yield to input between small dispatcher batches.
  constexpr std::size_t kBatchSize = 4;
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(1);
  std::size_t remaining = kBatchSize;
  const auto has_budget = [&] {
    return remaining && (remaining == kBatchSize ||
                         std::chrono::steady_clock::now() < deadline);
  };
  while (has_budget() && next_icon_ < icons_.size()) {
    auto* icon = icons_[next_icon_++];
    --remaining;
    try {
      icon->Apply(animate_);
    } catch (...) {
      // The visual can be leaving its root during an appearance change.
    }
  }
  while (has_budget() && next_path_ < paths_.size()) {
    const auto index = next_path_++;
    if (const auto icon = paths_[index].icon.get()) {
      --remaining;
      try {
        PaintPath(icon, paths_[index], pack_);
      } catch (...) {
      }
    }
  }
  if (next_icon_ < icons_.size() || next_path_ < paths_.size()) {
    QueueRefresh();
  } else {
    PrunePaths();
  }
}

IconView::IconView(IconSet& set,
                   IconRole role,
                   double size,
                   const media::Brush& brush,
                   IconArtwork artwork) try
    : set_(set), role_(role), size_(size), brush_(brush), artwork_(artwork) {
  std::string_view stage = "root properties";
  try {
    root_.Width(size);
    root_.Height(size);
    root_.IsHitTestVisible(false);
    root_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    root_.VerticalAlignment(xaml::VerticalAlignment::Center);
    stage = "create layer";
    layers_[0] = MakeLayer();
    stage = "attach layer";
    root_.Children().Append(layers_[0].box);
    stage = "paint layer";
    Apply(false);
    if (artwork_ == IconArtwork::kSelectedPack)
      set_.icons_.push_back(this);
  } catch (const winrt::hresult_error& error) {
    throw winrt::hresult_error(
        error.code(), winrt::to_hstring(std::format(
                          "{}: {}", stage, winrt::to_string(error.message()))));
  }
} catch (const winrt::hresult_error& error) {
  throw winrt::hresult_error(
      error.code(),
      winrt::to_hstring(std::format(
          "Toolbar icon (pack {}, role {}, size {}): {}",
          static_cast<std::size_t>(set.pack()), static_cast<std::size_t>(role),
          size, winrt::to_string(error.message()))));
}

IconView::~IconView() {
  const auto found = std::ranges::find(set_.icons_, this);
  if (found != set_.icons_.end()) {
    if (static_cast<std::size_t>(found - set_.icons_.begin()) < set_.next_icon_)
      --set_.next_icon_;
    set_.icons_.erase(found);
  }
}

IconView::Layer IconView::MakeLayer() const {
  Layer layer;
  layer.box = controls::Viewbox();
  layer.box.Width(size_);
  layer.box.Height(size_);
  layer.box.Stretch(media::Stretch::Uniform);
  layer.canvas = controls::Canvas();
  layer.box.Child(layer.canvas);
  return layer;
}

void IconView::Paint(Layer& layer, const packs::PackIcon& icon) {
  if (layer.icon == &icon)
    return;
  std::string_view stage = "canvas size";
  try {
    layer.canvas.Width(icon.width);
    layer.canvas.Height(icon.height);
    stage = "parse native path";
    const auto path = Parse(icon.data);
    stage = "attach native path";
    layer.canvas.Children().Clear();
    layer.canvas.Children().Append(path);
    layer.path = path;
    layer.fill = nullptr;
    layer.accent = nullptr;
    layer.accent_failed = false;
    if (!icon.fill.empty()) {
      layer.fill = Parse(icon.fill);
      layer.canvas.Children().Append(layer.fill);
    }
    layer.icon = &icon;
    if (icon.stroke > 0) {
      layer.path.StrokeThickness(icon.stroke);
      layer.path.StrokeStartLineCap(media::PenLineCap::Round);
      layer.path.StrokeEndLineCap(media::PenLineCap::Round);
      layer.path.StrokeLineJoin(media::PenLineJoin::Round);
    }
    stage = "paint native path";
    PaintBrush(layer);
    PaintAccent(layer);
  } catch (const winrt::hresult_error& error) {
    throw winrt::hresult_error(
        error.code(), winrt::to_hstring(std::format(
                          "{}: {}", stage, winrt::to_string(error.message()))));
  }
}

void IconView::PaintBrush(Layer& layer) const {
  if (layer.icon->stroke > 0) {
    layer.path.Stroke(brush_);
  } else {
    layer.path.Fill(brush_);
  }
  if (layer.fill)
    layer.fill.Fill(brush_);
}

void IconView::PaintAccent(Layer& layer) try {
  if (artwork_ == IconArtwork::kFixedFluent || !set_.two_tone_ ||
      layer.icon->accent.empty() || layer.accent_failed) {
    return;
  }
  if (!layer.accent) {
    const auto& source = *layer.icon;
    auto accent = Parse(source.accent);
    accent.IsHitTestVisible(false);
    if (source.accent_stroke > 0) {
      accent.StrokeThickness(source.accent_stroke);
      accent.StrokeStartLineCap(media::PenLineCap::Round);
      accent.StrokeEndLineCap(media::PenLineCap::Round);
      accent.StrokeLineJoin(media::PenLineJoin::Round);
    }
    layer.canvas.Children().Append(accent);
    layer.accent = accent;
  }
  const auto brush = set_.AccentBrush(accent_surface_);
  if (layer.icon->accent_stroke > 0)
    layer.accent.Stroke(brush);
  else
    layer.accent.Fill(brush);
  Show(layer.accent, enabled_);
} catch (const winrt::hresult_error&) {
  layer.accent_failed = true;
}

void IconView::SetAccentSurface(IconSurface surface) {
  if (surface == accent_surface_)
    return;
  accent_surface_ = surface;
  for (auto& layer : layers_) {
    if (layer.icon)
      PaintAccent(layer);
  }
}

void IconView::ObserveEnabled(const controls::Control& control) {
  enabled_ = control.IsEnabled();
  for (auto& layer : layers_)
    if (layer.accent)
      Show(layer.accent, enabled_);
  enabled_changed_ = control.IsEnabledChanged(
      winrt::auto_revoke,
      [this](auto&&, const xaml::DependencyPropertyChangedEventArgs& args) {
        enabled_ = winrt::unbox_value<bool>(args.NewValue());
        for (auto& layer : layers_)
          if (layer.accent)
            Show(layer.accent, enabled_);
      });
}

void IconView::SetRole(IconRole role) {
  if (role == role_)
    return;
  role_ = role;
  Apply(set_.Animates());
}

void IconView::SetBrush(const media::Brush& brush) {
  if (brush == brush_)
    return;
  brush_ = brush;
  for (auto& layer : layers_)
    if (layer.icon)
      PaintBrush(layer);
}

void IconView::Settle() {
  for (std::size_t index = 0; index < layers_.size(); ++index) {
    auto& layer = layers_[index];
    if (!layer.box)
      continue;
    if (layer.fade)
      layer.box.StopAnimation(layer.fade);
    if (layer.scale)
      layer.box.StopAnimation(layer.scale);
    const bool visible = index == front_;
    layer.box.Opacity(visible ? 1.0 : 0.0);
    const float scale = visible ? 1.0f : kSwap.swap_scale;
    layer.box.Scale({scale, scale, 1});
  }
}

void IconView::Apply(bool animate) {
  // Initial shapes have nothing visible to crossfade. Keep construction off
  // the compositor and retain the second layer only after an actual swap.
  animate = animate && root_.IsLoaded();
  const auto& icon = Lookup(
      artwork_ == IconArtwork::kFixedFluent ? IconPack::kFluent : set_.pack(),
      role_);
  auto& front = layers_[front_];
  if (!animate && layers_[1].box)
    Settle();
  if (front.icon == &icon) {
    PaintAccent(front);
    return;
  }
  if (!animate || !front.icon) {
    Paint(front, icon);
    return;
  }
  // Crossfade: the old shape shrinks and fades as the new one grows in.
  const auto back_index = 1 - front_;
  auto& back = layers_[back_index];
  if (!back.box) {
    back = MakeLayer();
    root_.Children().Append(back.box);
  }
  Paint(back, icon);
  const auto compositor =
      xaml::Hosting::ElementCompositionPreview::GetElementVisual(root_)
          .Compositor();
  const auto duration = Ms(set_.motion_.Duration(kSwap.swap_ms));
  const auto easing = compositor.CreateCubicBezierEasingFunction(
      {kSwap.bezier[0], kSwap.bezier[1]}, {kSwap.bezier[2], kSwap.bezier[3]});
  const auto center = winrt::Windows::Foundation::Numerics::float3{
      static_cast<float>(size_) / 2, static_cast<float>(size_) / 2, 0};
  const auto run = [&](Layer& layer, float from_opacity, float to_opacity,
                       float from_scale, float to_scale) {
    const auto& box = layer.box;
    box.CenterPoint(center);
    if (!layer.fade)
      layer.fade = compositor.CreateScalarKeyFrameAnimation();
    const auto& fade = layer.fade;
    fade.Target(L"Opacity");
    fade.InsertKeyFrame(0, from_opacity);
    fade.InsertKeyFrame(1, to_opacity, easing);
    fade.Duration(duration);
    if (!layer.scale)
      layer.scale = compositor.CreateVector3KeyFrameAnimation();
    const auto& scale = layer.scale;
    scale.Target(L"Scale");
    scale.InsertKeyFrame(0, {from_scale, from_scale, 1});
    scale.InsertKeyFrame(1, {to_scale, to_scale, 1}, easing);
    scale.Duration(duration);
    box.Opacity(to_opacity);
    box.Scale({to_scale, to_scale, 1});
    box.StartAnimation(fade);
    box.StartAnimation(scale);
  };
  run(back, 0, 1, kSwap.swap_scale, 1);
  run(front, 1, 0, 1, kSwap.swap_scale);
  front_ = back_index;
}

std::unique_ptr<NativeButton> PackButton(IconSet& icons,
                                         const Brushes& brushes,
                                         IconRole role,
                                         std::wstring_view name,
                                         Task action,
                                         double size,
                                         IconArtwork artwork) {
  auto result = IconButton(brushes, L"", name, std::move(action));
  result->icon.reset(new IconView(icons, role, size, brushes.icon, artwork));
  result->control.Content(result->icon->Root());
  if (artwork == IconArtwork::kSelectedPack)
    result->icon->ObserveEnabled(result->control);
  return result;
}
}  // namespace kr::win
