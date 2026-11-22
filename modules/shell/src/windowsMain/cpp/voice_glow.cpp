#include "voice_glow.hpp"

#include <d2d1.h>
#include <d2d1effects.h>
// The effects interop header brings the ABI foundation headers, so it comes
// before the geometry interop header, whose namespace depends on them.
#include <windows.graphics.effects.interop.h>
#include <windows.graphics.interop.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Effects.h>
#include <winrt/Windows.Graphics.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "krypton/ui/platform/platform.hpp"

namespace kr::win {
namespace composition = winrt::Microsoft::UI::Composition;

namespace {
constexpr auto& kGlow = kTokens.dictation.voice_glow;
constexpr std::size_t kLobes = kGlow.lobe_x.size();
constexpr std::size_t kFringes = kGlow.dark.band_colors.size();
static_assert(kGlow.lobe_width.size() == kLobes &&
              kGlow.lobe_height.size() == kLobes &&
              kGlow.lobe_band.size() == kLobes &&
              kGlow.dark.palette.size() == kLobes &&
              kGlow.light.palette.size() == kLobes);
static_assert(kGlow.band.ramp_width.size() == kGlow.band.ramp_opacity.size());
static_assert(kGlow.band.fringe_opacity.size() == kFringes &&
              kGlow.band.fringe_split.size() == kFringes);
static_assert(kGlow.wobble_cycles.size() == kGlow.wobble_depth.size() &&
              kGlow.wobble_cycles.size() == kGlow.wobble_phase.size());
// Colour slots: the lobes, the band's fringes and ridge, then the edge core.
constexpr std::size_t kBandSlot = kLobes;
constexpr std::size_t kCoreSlot = kBandSlot + kFringes;
constexpr std::size_t kSlots = kCoreSlot + 1;

#if defined(____x_ABI_CWindows_CFoundation_CIClosable_FWD_DEFINED__) || \
    defined(MIDL_NS_PREFIX)
using GeometryInterop = ABI::Windows::Graphics::IGeometrySource2DInterop;
#else
using GeometryInterop = ::Windows::Graphics::IGeometrySource2DInterop;
#endif

// Hands a Direct2D geometry to CompositionPath.
struct GeometrySource
    : winrt::implements<GeometrySource,
                        winrt::Windows::Graphics::IGeometrySource2D,
                        GeometryInterop> {
  explicit GeometrySource(winrt::com_ptr<ID2D1Geometry> geometry)
      : geometry_(std::move(geometry)) {}
  HRESULT __stdcall GetGeometry(ID2D1Geometry** value) noexcept final {
    if (!value)
      return E_POINTER;
    geometry_.copy_to(value);
    return S_OK;
  }
  HRESULT __stdcall TryGetGeometryUsingFactory(
      ID2D1Factory*,
      ID2D1Geometry** value) noexcept final {
    if (!value)
      return E_POINTER;
    *value = nullptr;
    return E_NOTIMPL;
  }

 private:
  winrt::com_ptr<ID2D1Geometry> geometry_;
};

namespace effects = winrt::Windows::Graphics::Effects;
namespace effects_abi = ABI::Windows::Graphics::Effects;

// Direct2D's Gaussian blur as a composition effect description, written the
// way the platform's own effects are, without a graphics library. Its only
// animatable property is "BlurAmount", the standard deviation.
struct GaussianBlur
    : winrt::implements<GaussianBlur,
                        effects::IGraphicsEffect,
                        effects::IGraphicsEffectSource,
                        effects_abi::IGraphicsEffectD2D1Interop> {
  GaussianBlur(winrt::hstring name, effects::IGraphicsEffectSource source)
      : name_(std::move(name)), source_(std::move(source)) {}
  winrt::hstring Name() const { return name_; }
  void Name(const winrt::hstring& name) { name_ = name; }

  HRESULT __stdcall GetEffectId(GUID* id) noexcept final {
    if (!id)
      return E_POINTER;
    // CLSID_D2D1GaussianBlur, without requiring dxguid.lib.
    *id = {0x1feb6d69,
           0x2fe6,
           0x4ac9,
           {0x8c, 0x58, 0x1d, 0x7f, 0x93, 0xe7, 0xa6, 0xa5}};
    return S_OK;
  }
  HRESULT __stdcall GetNamedPropertyMapping(
      LPCWSTR name,
      UINT* index,
      effects_abi::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept final {
    if (!name || !index || !mapping)
      return E_POINTER;
    const std::wstring_view key{name};
    if (key == L"BlurAmount")
      *index = D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION;
    else if (key == L"Optimization")
      *index = D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION;
    else if (key == L"BorderMode")
      *index = D2D1_GAUSSIANBLUR_PROP_BORDER_MODE;
    else
      return E_INVALIDARG;
    *mapping = effects_abi::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;
    return S_OK;
  }
  HRESULT __stdcall GetPropertyCount(UINT* count) noexcept final {
    if (!count)
      return E_POINTER;
    *count = 3;
    return S_OK;
  }
  HRESULT __stdcall GetProperty(
      UINT index,
      ABI::Windows::Foundation::IPropertyValue** value) noexcept final {
    if (!value)
      return E_POINTER;
    *value = nullptr;
    try {
      using winrt::Windows::Foundation::PropertyValue;
      winrt::Windows::Foundation::IInspectable boxed;
      switch (index) {
        case D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION:
          // Animated through the brush; this is only the initial value.
          boxed = PropertyValue::CreateSingle(0);
          break;
        case D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION:
          boxed = PropertyValue::CreateUInt32(
              D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED);
          break;
        case D2D1_GAUSSIANBLUR_PROP_BORDER_MODE:
          boxed = PropertyValue::CreateUInt32(D2D1_BORDER_MODE_SOFT);
          break;
        default:
          return E_INVALIDARG;
      }
      winrt::copy_to_abi(boxed.as<winrt::Windows::Foundation::IPropertyValue>(),
                         reinterpret_cast<void*&>(*value));
      return S_OK;
    } catch (...) {
      return winrt::to_hresult();
    }
  }
  HRESULT __stdcall GetSource(
      UINT index,
      effects_abi::IGraphicsEffectSource** source) noexcept final {
    if (!source)
      return E_POINTER;
    *source = nullptr;
    if (index != 0)
      return E_INVALIDARG;
    winrt::copy_to_abi(source_, reinterpret_cast<void*&>(*source));
    return S_OK;
  }
  HRESULT __stdcall GetSourceCount(UINT* count) noexcept final {
    if (!count)
      return E_POINTER;
    *count = 1;
    return S_OK;
  }

 private:
  winrt::hstring name_;
  effects::IGraphicsEffectSource source_;
};

// The band's bell, exp(-(|t| / spread)^curve), 1 at the centre and 0 at both
// ends; skew widens the right and steepens the left.
float Bell(float t) {
  constexpr auto& b = kGlow.band;
  const float side = t < 0 ? 1 - b.skew : 1 + b.skew;
  const float spread = std::max(0.05f, b.spread * side);
  const float value = std::exp(-std::pow(std::abs(t) / spread, b.curve));
  const float floor = std::exp(-std::pow(1 / spread, b.curve));
  return std::max(0.0f, (value - floor) / (1 - floor));
}

// The bell over t in [-1, 1] at heights in [0, 1]; shapes scale it to the bar.
composition::CompositionPath BellPath() {
  winrt::com_ptr<ID2D1Factory> factory;
  winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                         __uuidof(ID2D1Factory), nullptr,
                                         factory.put_void()));
  winrt::com_ptr<ID2D1PathGeometry> path;
  winrt::check_hresult(factory->CreatePathGeometry(path.put()));
  winrt::com_ptr<ID2D1GeometrySink> sink;
  winrt::check_hresult(path->Open(sink.put()));
  const int samples = std::max(2, static_cast<int>(kGlow.band.samples));
  sink->BeginFigure({-1, Bell(-1)}, D2D1_FIGURE_BEGIN_HOLLOW);
  for (int i = 1; i <= samples; ++i) {
    const float t =
        -1 + 2 * static_cast<float>(i) / static_cast<float>(samples);
    sink->AddLine({t, Bell(t)});
  }
  sink->EndFigure(D2D1_FIGURE_END_OPEN);
  winrt::check_hresult(sink->Close());
  winrt::com_ptr<ID2D1Geometry> geometry;
  geometry.copy_from(path.get());
  return composition::CompositionPath(
      winrt::make<GeometrySource>(std::move(geometry)));
}

// The CSS hue-rotate, brightness and saturate chain (the Filter Effects
// matrices) applied to one colour. The chain is linear, so the layers take
// filtered colours instead of a filter.
Color Filtered(Color color, const design::VoiceGlowTheme& theme) {
  const float angle = theme.hue * std::numbers::pi_v<float> / 180;
  const float c = std::cos(angle), s = std::sin(angle);
  const float k = theme.brightness, v = theme.saturation;
  const std::array<float, 9> hue{(0.213f + c * 0.787f - s * 0.213f) * k,
                                 (0.715f - c * 0.715f - s * 0.715f) * k,
                                 (0.072f - c * 0.072f + s * 0.928f) * k,
                                 (0.213f - c * 0.213f + s * 0.143f) * k,
                                 (0.715f + c * 0.285f + s * 0.140f) * k,
                                 (0.072f - c * 0.072f - s * 0.283f) * k,
                                 (0.213f - c * 0.213f - s * 0.787f) * k,
                                 (0.715f - c * 0.715f + s * 0.715f) * k,
                                 (0.072f + c * 0.928f + s * 0.072f) * k};
  const std::array<float, 9> saturate{
      0.213f + 0.787f * v, 0.715f - 0.715f * v, 0.072f - 0.072f * v,
      0.213f - 0.213f * v, 0.715f + 0.285f * v, 0.072f - 0.072f * v,
      0.213f - 0.213f * v, 0.715f - 0.715f * v, 0.072f + 0.928f * v};
  const std::array<float, 3> in{color.r() / 255.0f, color.g() / 255.0f,
                                color.b() / 255.0f};
  std::array<std::uint8_t, 3> out{};
  for (std::size_t row = 0; row < 3; ++row) {
    float sum = 0;
    for (std::size_t column = 0; column < 3; ++column) {
      float chain = 0;
      for (std::size_t i = 0; i < 3; ++i)
        chain += saturate[row * 3 + i] * hue[i * 3 + column];
      sum += chain * in[column];
    }
    out[row] = static_cast<std::uint8_t>(
        std::lround(std::clamp(sum, 0.0f, 1.0f) * 255));
  }
  return Color::FromArgb(255, out[0], out[1], out[2]);
}

std::uint8_t Alpha(float opacity) {
  return static_cast<std::uint8_t>(
      std::lround(std::clamp(opacity, 0.0f, 1.0f) * 255));
}

// A constant in expression text, parenthesised so a sign never merges with
// an operator. std::format does not use the locale.
std::wstring F(float value) {
  return std::format(L"({})", value);
}

constexpr std::array<const wchar_t*, 5> kInputs{L"Breathe", L"Clock", L"Phase",
                                                L"Level", L"Surge"};
}  // namespace

VoiceGlow::~VoiceGlow() {
  lifetime_.reset();
  Stop();
  try {
    if (root_ && host_)
      xaml::Hosting::ElementCompositionPreview::SetElementChildVisual(host_,
                                                                      nullptr);
  } catch (...) {
    // A closed native island may already have released its composition tree.
  }
}

void VoiceGlow::Ensure() {
  if (root_)
    return;
  constexpr auto& t = kGlow;
  // Built locally and committed together: a failure leaves nothing partial.
  const auto host =
      xaml::Hosting::ElementCompositionPreview::GetElementVisual(host_);
  const auto compositor = host.Compositor();
  auto metrics = compositor.CreatePropertySet();
  for (const auto name : kInputs)
    metrics.InsertScalar(name, 0);
  for (const auto name :
       {L"Reach", L"Spread", L"Strength", L"InnerOpacity", L"StrokeOpacity",
        L"BloomOpacity", L"BandStrength", L"CoreWidth", L"CoreHeight"})
    metrics.InsertScalar(name, 0);
  auto frame = compositor.CreatePropertySet();
  auto shape = compositor.CreatePropertySet();
  const auto bind = [&](const composition::CompositionObject& target,
                        std::wstring_view property, const std::wstring& text) {
    auto expression =
        compositor.CreateExpressionAnimation(winrt::hstring{text});
    expression.SetReferenceParameter(L"host", host);
    expression.SetReferenceParameter(L"m", metrics);
    expression.SetReferenceParameter(L"f", frame);
    expression.SetReferenceParameter(L"g", shape);
    target.StartAnimation(winrt::hstring{property}, expression);
  };
  const auto derive = [&](const composition::CompositionPropertySet& set,
                          const std::wstring& name, const std::wstring& text) {
    set.InsertScalar(winrt::hstring{name}, 0);
    bind(set, name, text);
  };

  // Geometry is in px of the reference host, anchored to the bottom edge. sx
  // fits it to the bar's width. sy shrinks it into a shorter bar but never
  // stretches it: as in the original, the light keeps its size on a taller
  // host, such as the bar with its results, instead of rising up the surface.
  const float width = t.reference_width, height = t.reference_height;
  const std::wstring sx = L"(host.Size.X / " + F(width) + L")";
  const std::wstring sy = L"Min(host.Size.Y / " + F(height) + L", 1)";
  // The soft layers' box, anchored to the edge: as tall as their range masks
  // reach at full voice (effective level 1), so a taller host never cuts the
  // light with the box's top edge. The host's own clip still bounds it.
  const float full_height =
      t.height_floor + std::max(kGlow.dark.reach, kGlow.light.reach);
  const float depth = std::max(
      height, std::ceil(std::max(t.inner.mask_height, t.bloom.mask_height) *
                            t.range_height * full_height +
                        t.bend));
  const float span = t.lobe_step * t.lobe_spacing * static_cast<float>(kLobes);
  const float half = span / 2;

  // The voice: the effective level with the idle breath folded in, the
  // fringes' split, the out-of-phase band wobbles and each lobe's place on
  // the flow, wrapped around a ring of the lobes' width.
  derive(frame, L"Eff",
         L"m.Level + (1 - m.Level) * " + F(t.idle) + L" * m.Breathe");
  derive(frame, L"Split",
         F(t.band.aberration) + L" * (" + F(t.band.split_floor) + L" + " +
             F(t.band.split_gain) + L" * m.Level)");
  for (std::size_t wave = 0; wave < t.wobble_cycles.size(); ++wave)
    derive(frame, L"Wave" + std::to_wstring(wave + 1),
           F(1 - t.wobble_depth[wave]) + L" + " + F(t.wobble_depth[wave]) +
               L" * Sin(m.Clock * " +
               F(2 * std::numbers::pi_v<float> * t.wobble_cycles[wave]) +
               L" + " + F(t.wobble_phase[wave]) + L")");
  for (std::size_t i = 0; i < kLobes; ++i)
    derive(frame, L"X" + std::to_wstring(i),
           L"Mod(" + F(t.lobe_x[i] * t.lobe_spacing + half) +
               L" + m.Phase + m.Surge, " + F(span) + L") - " + F(half));
  derive(shape, L"Glow",
         F(t.glow_floor) + L" + " + F(1 - t.glow_floor) + L" * f.Eff");
  derive(shape, L"H", F(t.height_floor) + L" + m.Reach * f.Eff");
  derive(shape, L"W", F(t.width_floor) + L" + m.Spread * f.Eff");
  derive(shape, L"Lift", F(t.bend) + L" * f.Eff");
  // Each lobe's height: its frequency band lifts it, and it fades out at the
  // wrap so a lobe never jumps sides.
  for (std::size_t i = 0; i < kLobes; ++i) {
    const auto band = static_cast<int>(t.lobe_band[i]);
    const std::wstring wave =
        band <= 0 ? L"1" : L"f.Wave" + std::to_wstring(band);
    derive(shape, L"L" + std::to_wstring(i),
           L"(" + F(t.band_lift_base) + L" + " + F(t.band_lift_gain) +
               L" * m.Level * " + wave + L") * Max(0, 1 - Square(f.X" +
               std::to_wstring(i) + L" / " + F(half + t.envelope_margin) +
               L"))");
  }

  std::vector<Tint> tints;
  const auto tinted = [&](composition::CompositionGradientBrush brush,
                          std::span<const float> positions,
                          std::span<const float> opacity, std::size_t slot,
                          Role role, float alpha) {
    for (std::size_t i = 0; i < positions.size(); ++i) {
      auto stop = compositor.CreateColorGradientStop();
      stop.Offset(positions[i]);
      brush.ColorStops().Append(stop);
      tints.push_back(
          {stop, static_cast<std::uint8_t>(slot), role, alpha * opacity[i]});
    }
  };
  // The ellipse a soft layer is masked to: on the edge, growing with the
  // level and humped by the bend.
  const auto range = [&](std::span<const float> positions,
                         std::span<const float> opacity, float half_width,
                         float ceiling) {
    auto brush = compositor.CreateRadialGradientBrush();
    brush.MappingMode(composition::CompositionMappingMode::Absolute);
    for (std::size_t i = 0; i < positions.size(); ++i)
      brush.ColorStops().Append(compositor.CreateColorGradientStop(
          positions[i],
          NativeColor(Color::FromArgb(Alpha(opacity[i]), 255, 255, 255))));
    bind(brush, L"EllipseCenter",
         L"Vector2(" + F(width / 2) + L", " + F(depth) + L")");
    bind(brush, L"EllipseRadius",
         L"Vector2(" + F(half_width * t.range_width) + L" * g.W, " +
             F(ceiling * t.range_height) + L" * g.H + g.Lift)");
    return brush;
  };
  struct LobeLayer {
    std::span<const float> positions, opacity;
    Role role;
    float alpha, width, height, growth;
  };
  // A soft layer, drawn in reference px and scaled to the bar: each lobe an
  // elliptical gradient on the edge, masked to the layer's range.
  const auto soft = [&](const LobeLayer& layer,
                        const composition::CompositionBrush& mask,
                        std::wstring_view opacity) {
    auto visual = compositor.CreateContainerVisual();
    visual.Size({width, depth});
    bind(visual, L"Scale", L"Vector3(" + sx + L", " + sy + L", 1)");
    bind(visual, L"Offset",
         L"Vector3(0, host.Size.Y - " + F(depth) + L" * " + sy + L", 0)");
    bind(visual, L"Opacity",
         L"Min(1, g.Glow * m.Strength * m." + std::wstring{opacity} + L")");
    // The first lobe is on top.
    for (std::size_t i = kLobes; i-- > 0;) {
      const std::wstring n = std::to_wstring(i);
      const float rx =
          std::round(t.lobe_width[i] * t.glow_width * layer.width) *
          layer.growth;
      const float ry =
          std::round(t.lobe_height[i] * t.glow_height * layer.height) *
          layer.growth;
      auto gradient = compositor.CreateRadialGradientBrush();
      gradient.MappingMode(composition::CompositionMappingMode::Absolute);
      tinted(gradient, layer.positions, layer.opacity, i, layer.role,
             layer.alpha);
      bind(gradient, L"EllipseCenter",
           L"Vector2(" + F(width / 2) + L" + f.X" + n + L" * g.W, " + F(depth) +
               L")");
      bind(gradient, L"EllipseRadius",
           L"Vector2(" + F(rx) + L" * g.W, Max(0.01, " + F(ry) +
               L" * g.H * g.L" + n + L"))");
      auto brush = compositor.CreateMaskBrush();
      brush.Source(gradient);
      brush.Mask(mask);
      auto sprite = compositor.CreateSpriteVisual();
      sprite.RelativeSizeAdjustment({1, 1});
      sprite.Brush(brush);
      visual.Children().InsertAtTop(sprite);
    }
    return visual;
  };
  const std::array<float, 2> fade_positions{0, t.lobe_fade};
  const std::array<float, 2> fade_opacity{1, 0};
  auto inner = soft({fade_positions, fade_opacity, Role::kPlain, t.inner.alpha,
                     t.inner.width, t.inner.height, 1},
                    range(t.inner.mask_positions, t.inner.mask_opacity,
                          t.inner.mask_half_width, t.inner.mask_height),
                    L"InnerOpacity");
  auto bloom =
      soft({t.bloom.falloff_positions, t.bloom.falloff_opacity, Role::kBloom, 1,
            t.bloom.width, t.bloom.height, t.bloom.radius_growth},
           range(t.bloom.mask_positions, t.bloom.mask_opacity,
                 t.bloom.mask_half_width, t.bloom.mask_height),
           L"BloomOpacity");

  // The edge stroke: the lobes painted into the bar's own edge line, in DIPs.
  // Each lobe's line dims with the range mask at the lobe's place on the
  // edge, which is one visual opacity, not a per-pixel mask.
  auto stroke = compositor.CreateContainerVisual();
  stroke.RelativeSizeAdjustment({1, 1});
  bind(stroke, L"Opacity", L"Min(1, g.Glow * m.Strength * m.StrokeOpacity)");
  const float inset = t.stroke.line_width / 2;
  auto ring = compositor.CreateRoundedRectangleGeometry();
  ring.Offset({inset, inset});
  bind(ring, L"Size",
       L"Vector2(Max(0, host.Size.X - " + F(2 * inset) +
           L"), Max(0, host.Size.Y - " + F(2 * inset) + L"))");
  const std::wstring edge_y =
      L"host.Size.Y + " + F(t.stroke.offset_y) + L" * " + sy;
  const auto line = [&](composition::CompositionRadialGradientBrush brush) {
    auto visual = compositor.CreateShapeVisual();
    visual.RelativeSizeAdjustment({1, 1});
    auto edge = compositor.CreateSpriteShape(ring);
    edge.StrokeThickness(t.stroke.line_width);
    edge.StrokeBrush(brush);
    visual.Shapes().Append(edge);
    stroke.Children().InsertAtTop(visual);
    return visual;
  };
  const float mid = std::clamp(t.stroke.mask_mid, 0.01f, 0.99f);
  for (std::size_t i = kLobes; i-- > 0;) {
    const std::wstring n = std::to_wstring(i);
    const float rx = std::round(t.lobe_width[i] * t.glow_width);
    const float ry = std::round(t.lobe_height[i] * t.glow_height);
    auto gradient = compositor.CreateRadialGradientBrush();
    gradient.MappingMode(composition::CompositionMappingMode::Absolute);
    tinted(gradient, fade_positions, fade_opacity, i, Role::kPlain, 1);
    bind(gradient, L"EllipseCenter",
         L"Vector2(host.Size.X / 2 + f.X" + n + L" * g.W * " + sx + L", " +
             edge_y + L")");
    bind(gradient, L"EllipseRadius",
         L"Vector2(" + F(rx) + L" * g.W * " + sx + L", Max(0.01, " + F(ry) +
             L" * g.H * g.L" + n + L" * " + sy + L"))");
    const std::wstring d = L"(Abs(f.X" + n + L") / " +
                           F(t.stroke.mask_half_width * t.range_width) + L")";
    bind(line(gradient), L"Opacity",
         d + L" <= " + F(mid) + L" ? 1 - 0.5 * " + d + L" / " + F(mid) +
             L" : Max(0, 0.5 * (1 - " + d + L") / " + F(1 - mid) + L")");
  }
  // The hot core at the centre of the edge, above the lobes.
  auto core = compositor.CreateRadialGradientBrush();
  core.MappingMode(composition::CompositionMappingMode::Absolute);
  std::array<composition::CompositionColorGradientStop, 3> core_stops{
      nullptr, nullptr, nullptr};
  for (auto& stop : core_stops) {
    stop = compositor.CreateColorGradientStop();
    core.ColorStops().Append(stop);
  }
  bind(core, L"EllipseCenter", L"Vector2(host.Size.X / 2, " + edge_y + L")");
  bind(core, L"EllipseRadius",
       L"Vector2(m.CoreWidth * g.W * " + sx + L", m.CoreHeight * g.H * " + sy +
           L")");
  line(core);

  // The band: the bell scaled to the glow's ceiling, its fringes split with
  // the level. Fringe and ridge strokes are stacked in shrinking widths and
  // blurred together, as the original's canvas does; unblurred, the stacked
  // strokes read as bands of solid colour. A shadow of the layer is its halo.
  auto band = compositor.CreateLayerVisual();
  band.RelativeSizeAdjustment({1, 1});
  bind(band, L"Opacity",
       L"m.Strength * Min(1, " + F(t.band.alpha_gain) +
           L" * m.BandStrength * f.Eff)");
  auto halo = compositor.CreateDropShadow();
  // The halo follows the ridges' own alpha. With the default policy a layer's
  // shadow is a rectangle of the whole layer, a white box over the field.
  halo.SourcePolicy(
      composition::CompositionDropShadowSourcePolicy::InheritFromVisualContent);
  halo.Offset({0, 0, 0});
  halo.Opacity(t.band.halo_opacity);
  bind(halo, L"BlurRadius", F(t.band.halo_blur) + L" * " + sy);
  band.Shadow(halo);
  auto ridges = compositor.CreateShapeVisual();
  ridges.RelativeSizeAdjustment({1, 1});
  const auto bell = compositor.CreatePathGeometry(BellPath());
  const std::wstring apex =
      L"Max(0.5, Min(host.Size.Y * " + F(t.band.apex_cap) + L", (" +
      F(t.ceiling_height * t.range_height) + L" * g.H + g.Lift) * " +
      F(t.band.position) + L" * " + sy + L"))";
  const std::wstring scale = L"Vector2(" +
                             F(t.ceiling_half_width * t.range_width) +
                             L" * g.W * " + sx + L", -" + apex + L")";
  const std::wstring base = L"host.Size.Y - " + F(t.band.offset) + L" * " + sy;
  const std::array<float, 4> edge_positions{0, t.band.fade_stop,
                                            1 - t.band.fade_stop, 1};
  const std::array<float, 4> edge_opacity{0, 1, 1, 0};
  for (std::size_t fringe = 0; fringe < kFringes; ++fringe) {
    const float split = t.band.fringe_split[fringe];
    const std::wstring offset =
        L"Vector2(host.Size.X / 2 + " + F(split * t.band.split_gain_x) +
        L" * f.Split * " + sy + L", " + base + L" - " + F(split) + L" * (" +
        F(t.band.split_base_y) + L" + " + F(t.band.split_gain_y) +
        L" * f.Split) * " + sy + L")";
    for (std::size_t ramp = 0; ramp < t.band.ramp_width.size(); ++ramp) {
      auto brush = compositor.CreateLinearGradientBrush();
      brush.StartPoint({0, 0.5f});
      brush.EndPoint({1, 0.5f});
      tinted(brush, edge_positions, edge_opacity, kBandSlot + fringe,
             Role::kBand,
             t.band.fringe_opacity[fringe] * t.band.ramp_opacity[ramp]);
      auto ridge = compositor.CreateSpriteShape(bell);
      ridge.IsStrokeNonScaling(true);
      ridge.StrokeStartCap(composition::CompositionStrokeCap::Round);
      ridge.StrokeEndCap(composition::CompositionStrokeCap::Round);
      ridge.StrokeLineJoin(composition::CompositionStrokeLineJoin::Round);
      ridge.StrokeBrush(brush);
      bind(ridge, L"StrokeThickness",
           F(t.band.thickness_unit * t.band.width * t.band.ramp_width[ramp]) +
               L" * (1 + " + F(t.band.level_thickening) + L" * m.Level) * " +
               sy);
      bind(ridge, L"Offset", offset);
      bind(ridge, L"Scale", scale);
      ridges.Shapes().Append(ridge);
    }
  }
  // The ridges render, unparented, into a host-sized visual surface that a
  // Gaussian blur draws into the band (how the platform blurs a visual).
  try {
    auto source = compositor.CreateContainerVisual();
    bind(source, L"Size", L"host.Size");
    auto surface = compositor.CreateVisualSurface();
    surface.SourceVisual(source);
    bind(surface, L"SourceSize", L"host.Size");
    auto surface_brush = compositor.CreateSurfaceBrush(surface);
    surface_brush.Stretch(composition::CompositionStretch::None);
    const auto factory = compositor.CreateEffectFactory(
        winrt::make<GaussianBlur>(
            L"Blur", composition::CompositionEffectSourceParameter(L"source")),
        {L"Blur.BlurAmount"});
    auto blurred_brush = factory.CreateBrush();
    blurred_brush.SetSourceParameter(L"source", surface_brush);
    bind(blurred_brush, L"Blur.BlurAmount", F(t.band.blur) + L" * " + sy);
    auto blurred = compositor.CreateSpriteVisual();
    blurred.RelativeSizeAdjustment({1, 1});
    blurred.Brush(blurred_brush);
    source.Children().InsertAtTop(ridges);
    band.Children().InsertAtTop(blurred);
  } catch (const winrt::hresult_error& error) {
    // Without the effect the ridges still draw, unblurred.
    band.Children().InsertAtTop(ridges);
    platform::WriteDefaultLog(
        LogLevel::kWarning,
        std::format("Voice glow band blur is unavailable: 0x{:08X}",
                    static_cast<unsigned int>(error.code().value)));
  }

  // Bottom to top as the layers stack: inner light, edge stroke, bloom, band.
  auto root = compositor.CreateContainerVisual();
  bind(root, L"Size", L"host.Size");
  root.Opacity(0);
  root.IsVisible(false);
  auto clip = compositor.CreateRectangleClip();
  bind(clip, L"Right", L"host.Size.X");
  bind(clip, L"Bottom", L"host.Size.Y");
  root.Clip(clip);
  root.Children().InsertAtTop(inner);
  root.Children().InsertAtTop(stroke);
  root.Children().InsertAtTop(bloom);
  root.Children().InsertAtTop(band);

  // The loops: breath, wobble clock and the idle flow, all while listening.
  const auto linear = compositor.CreateLinearEasingFunction();
  const auto forever = [](const composition::ScalarKeyFrameAnimation& loop,
                          float milliseconds) {
    loop.Duration(Ms(std::max(1.0f, milliseconds)));
    loop.IterationBehavior(composition::AnimationIterationBehavior::Forever);
  };
  auto breathe = compositor.CreateScalarKeyFrameAnimation();
  const auto breath = Bezier(compositor, t.breathe_bezier);
  breathe.InsertKeyFrame(0, 0);
  breathe.InsertKeyFrame(0.5f, 1, breath);
  breathe.InsertKeyFrame(1, 0, breath);
  forever(breathe, t.breathe_ms);
  auto clock = compositor.CreateScalarKeyFrameAnimation();
  clock.InsertKeyFrame(0, 0);
  clock.InsertKeyFrame(1, 1, linear);
  forever(clock, t.wobble_ms);
  auto phase = compositor.CreateScalarKeyFrameAnimation();
  phase.InsertKeyFrame(0, 0);
  phase.InsertKeyFrame(1, span, linear);
  forever(phase,
          t.idle_flow > 0 ? std::max(1.0f, span / t.idle_flow * 1000) : 1.0f);
  // One voice pulse: rise to the update's strength, hold through the gap to
  // the next word, then settle. A newer pulse continues from where it is.
  const float attack = std::max(1.0f, t.attack_ms);
  const float total =
      attack + std::max(0.0f, t.hold_ms) + std::max(1.0f, t.release_ms);
  auto level = compositor.CreateScalarKeyFrameAnimation();
  level.SetScalarParameter(L"Peak", 0);
  level.InsertExpressionKeyFrame(0, L"this.StartingValue");
  level.InsertExpressionKeyFrame(attack / total,
                                 L"Max(this.StartingValue, Peak)",
                                 Bezier(compositor, t.attack_bezier));
  level.InsertExpressionKeyFrame((attack + std::max(0.0f, t.hold_ms)) / total,
                                 L"Max(this.StartingValue, Peak)");
  level.InsertKeyFrame(1, 0, Bezier(compositor, t.release_bezier));
  level.Duration(Ms(total));
  // The flow the pulse carries the lobes along.
  auto surge = compositor.CreateScalarKeyFrameAnimation();
  surge.SetScalarParameter(L"Distance", 0);
  surge.InsertExpressionKeyFrame(0, L"this.StartingValue");
  surge.InsertExpressionKeyFrame(1, L"this.StartingValue + Distance",
                                 Bezier(compositor, t.surge_bezier));
  surge.Duration(Ms(std::max(1.0f, t.surge_ms)));
  const auto fade = [&](float to, float milliseconds) {
    auto animation = compositor.CreateScalarKeyFrameAnimation();
    animation.InsertExpressionKeyFrame(0, L"this.StartingValue");
    animation.InsertKeyFrame(1, to, Bezier(compositor, t.fade_bezier));
    animation.Duration(Ms(std::max(1.0f, milliseconds)));
    return animation;
  };
  auto fade_in = fade(1, t.fade_in_ms);
  auto fade_out = fade(0, t.fade_out_ms);

  xaml::Hosting::ElementCompositionPreview::SetElementChildVisual(host_, root);
  compositor_ = compositor;
  root_ = std::move(root);
  clip_ = std::move(clip);
  ring_ = std::move(ring);
  halo_ = std::move(halo);
  metrics_ = std::move(metrics);
  frame_ = std::move(frame);
  shape_ = std::move(shape);
  tints_ = std::move(tints);
  core_stops_ = std::move(core_stops);
  breathe_ = std::move(breathe);
  clock_ = std::move(clock);
  phase_ = std::move(phase);
  level_ = std::move(level);
  surge_ = std::move(surge);
  fade_in_ = std::move(fade_in);
  fade_out_ = std::move(fade_out);
  painted_ = false;
}

void VoiceGlow::Palette(bool dark) {
  const auto& theme = dark ? kGlow.dark : kGlow.light;
  std::array<Color, kSlots> colors{};
  for (std::size_t i = 0; i < kLobes; ++i)
    colors[i] = Filtered(Color{theme.palette[i]}, theme);
  for (std::size_t i = 0; i < kFringes; ++i)
    colors[kBandSlot + i] = Filtered(Color{theme.band_colors[i]}, theme);
  colors[kCoreSlot] = Filtered(Color{theme.core_color}, theme);
  for (const auto& tint : tints_) {
    const float alpha =
        tint.alpha * (tint.role == Role::kBloom  ? theme.bloom_alpha
                      : tint.role == Role::kBand ? theme.band_base
                                                 : 1.0f);
    tint.stop.Color(NativeColor(colors[tint.slot].WithAlpha(Alpha(alpha))));
  }
  for (std::size_t i = 0; i < core_stops_.size(); ++i) {
    core_stops_[i].Offset(theme.core_positions[i]);
    core_stops_[i].Color(
        NativeColor(colors[kCoreSlot].WithAlpha(Alpha(theme.core_opacity[i]))));
  }
  // The halo takes the ridge's colour, the band's last.
  halo_.Color(NativeColor(colors[kBandSlot + kFringes - 1]));
  metrics_.InsertScalar(L"Reach", theme.reach);
  metrics_.InsertScalar(L"Spread", theme.spread);
  metrics_.InsertScalar(L"Strength", theme.strength);
  metrics_.InsertScalar(L"InnerOpacity", theme.inner_opacity);
  metrics_.InsertScalar(L"StrokeOpacity", theme.stroke_opacity);
  metrics_.InsertScalar(L"BloomOpacity", theme.bloom_opacity);
  metrics_.InsertScalar(L"BandStrength", theme.band_strength);
  metrics_.InsertScalar(L"CoreWidth", theme.core_width);
  metrics_.InsertScalar(L"CoreHeight", theme.core_height);
  dark_ = dark;
  painted_ = true;
}

void VoiceGlow::Render(bool listening,
                       std::uint32_t voice_serial,
                       float voice_level,
                       bool dark,
                       const NativeMotion& motion,
                       bool high_contrast) noexcept {
  const bool animated = motion.Enabled(high_contrast);
  if (!listening || !host_ || !kGlow.enabled || !animated) {
    voice_serial_ = voice_serial;
    if (shown_ && animated)
      FadeOut();
    else if (shown_ || running_)
      Stop();
    return;
  }
  try {
    if (!shown_) {
      Ensure();
      if (!painted_ || dark != dark_)
        Palette(dark);
      voice_serial_ = voice_serial;
      Show();
    } else if (dark != dark_) {
      Palette(dark);
    }
    if (voice_serial != voice_serial_) {
      voice_serial_ = voice_serial;
      Pulse(voice_level);
    }
  } catch (const winrt::hresult_error& error) {
    Stop();
    platform::WriteDefaultLog(
        LogLevel::kWarning,
        std::format("Voice glow could not start: 0x{:08X} {}",
                    static_cast<unsigned int>(error.code().value),
                    winrt::to_string(error.message())));
  } catch (...) {
    Stop();
    platform::WriteDefaultLog(LogLevel::kWarning, "Voice glow could not start");
  }
}

void VoiceGlow::Show() {
  ResetBatch();
  ++generation_;
  ApplyRadius();
  if (!running_) {
    for (const auto name : kInputs)
      metrics_.InsertScalar(name, 0);
    root_.Opacity(0);
    metrics_.StartAnimation(L"Breathe", breathe_);
    metrics_.StartAnimation(L"Clock", clock_);
    if (kGlow.idle_flow > 0)
      metrics_.StartAnimation(L"Phase", phase_);
    running_ = true;
  }
  root_.IsVisible(true);
  root_.StartAnimation(L"Opacity", fade_in_);
  shown_ = true;
}

void VoiceGlow::Pulse(float level) {
  const float peak = std::clamp(level, 0.0f, 1.0f);
  level_.SetScalarParameter(L"Peak", peak);
  metrics_.StartAnimation(L"Level", level_);
  if (kGlow.flow != 0) {
    surge_.SetScalarParameter(
        L"Distance", std::abs(kGlow.flow) * peak * kGlow.surge_seconds);
    metrics_.StartAnimation(L"Surge", surge_);
  }
}

void VoiceGlow::FadeOut() {
  shown_ = false;
  try {
    ResetBatch();
    const auto generation = ++generation_;
    batch_ = compositor_.CreateScopedBatch(
        composition::CompositionBatchTypes::Animation);
    batch_token_ = batch_.Completed([this, weak = std::weak_ptr<int>(lifetime_),
                                     generation](auto&&, auto&&) {
      if (!weak.expired() && generation == generation_)
        Rest();
    });
    root_.StartAnimation(L"Opacity", fade_out_);
    batch_.End();
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Voice glow could not fade out");
    Stop();
  }
}

void VoiceGlow::Rest() noexcept {
  ResetBatch();
  if (!std::exchange(running_, false) || !root_)
    return;
  try {
    for (const auto name : kInputs)
      metrics_.StopAnimation(name);
    root_.StopAnimation(L"Opacity");
    root_.Opacity(0);
    root_.IsVisible(false);
  } catch (...) {
    // A closed native island may already have released its composition tree.
  }
}

void VoiceGlow::Stop() noexcept {
  ++generation_;
  shown_ = false;
  Rest();
}

void VoiceGlow::SetRadius(float radius) noexcept {
  radius = std::max(0.0f, radius);
  if (radius == radius_)
    return;
  radius_ = radius;
  if (!root_)
    return;
  try {
    ApplyRadius();
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Voice glow could not follow the corners");
  }
}

void VoiceGlow::ApplyRadius() {
  // Corner radii cannot be animated; they change with the bar's mode.
  clip_.TopLeftRadius({radius_, radius_});
  clip_.TopRightRadius({radius_, radius_});
  clip_.BottomLeftRadius({radius_, radius_});
  clip_.BottomRightRadius({radius_, radius_});
  const float inner = std::max(0.0f, radius_ - kGlow.stroke.line_width / 2);
  ring_.CornerRadius({inner, inner});
}

void VoiceGlow::ResetBatch() noexcept {
  if (const auto batch = std::exchange(batch_, nullptr)) {
    try {
      batch.Completed(std::exchange(batch_token_, {}));
    } catch (...) {
      platform::WriteDefaultLog(LogLevel::kWarning,
                                "Voice glow completion could not detach");
    }
  }
}
}  // namespace kr::win
