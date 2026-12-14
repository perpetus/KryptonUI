// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
// The retained folder layers animate when expanded or collapsed.
// Live folders keep the same shape beneath their provider mark.
#include "folder_icon.hpp"

#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <numbers>

#include "krypton/ui/model/folder.hpp"

namespace kr::win {
namespace composition = winrt::Microsoft::UI::Composition;
namespace shapes = xaml::Shapes;
namespace {
// Coordinates belong to the original 27x27 vector asset.
constexpr std::wstring_view kFolder =
    LR"(
<Canvas xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
        xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
  <Canvas x:Name="Back">
    <Path x:Name="BackFill" Data="M8 5.625H11.9473C12.4866 5.625 13.0105 5.80861 13.4316 6.14551L14.2881 6.83105C14.9308 7.34508 15.7298 7.625 16.5527 7.625H20C21.3117 7.625 22.375 8.68832 22.375 10V20C22.375 21.3117 21.3117 22.375 20 22.375H8C6.68832 22.375 5.625 21.3117 5.625 20V8C5.625 6.68832 6.68832 5.625 8 5.625Z"/>
    <Path x:Name="BackShade" Data="M8 5.625H11.9473C12.4866 5.625 13.0105 5.80861 13.4316 6.14551L14.2881 6.83105C14.9308 7.34508 15.7298 7.625 16.5527 7.625H20C21.3117 7.625 22.375 8.68832 22.375 10V20C22.375 21.3117 21.3117 22.375 20 22.375H8C6.68832 22.375 5.625 21.3117 5.625 20V8C5.625 6.68832 6.68832 5.625 8 5.625Z"/>
  </Canvas>
  <Canvas x:Name="Front">
    <Rectangle x:Name="FrontFill" Canvas.Left="5.625" Canvas.Top="9.625" Width="16.75" Height="12.75" RadiusX="2.375" RadiusY="2.375"/>
    <Rectangle x:Name="FrontShade" Canvas.Left="5.625" Canvas.Top="9.625" Width="16.75" Height="12.75" RadiusX="2.375" RadiusY="2.375"/>
    <Grid x:Name="Emblem" Canvas.Left="8.5" Canvas.Top="10.5">
      <TextBlock x:Name="Glyph" TextAlignment="Center"/>
    </Grid>
    <Canvas x:Name="Dots">
      <Ellipse Canvas.Left="8.75" Canvas.Top="14.75" Width="2.5" Height="2.5"/>
      <Ellipse Canvas.Left="12.75" Canvas.Top="14.75" Width="2.5" Height="2.5"/>
      <Ellipse Canvas.Left="16.75" Canvas.Top="14.75" Width="2.5" Height="2.5"/>
    </Canvas>
  </Canvas>
</Canvas>)";
}  // namespace

FolderIcon::FolderIcon() {
  const auto& t = kTokens.folder;
  canvas_ = xaml::Markup::XamlReader::Load(kFolder).as<controls::Canvas>();
  canvas_.Width(t.view_box);
  canvas_.Height(t.view_box);
  root_ = controls::Viewbox();
  root_.Width(t.size);
  root_.Height(t.size);
  root_.IsHitTestVisible(false);
  root_.Child(canvas_);
  back_ = canvas_.FindName(L"Back").as<controls::Canvas>();
  front_ = canvas_.FindName(L"Front").as<controls::Canvas>();
  emblem_host_ = canvas_.FindName(L"Emblem").as<controls::Grid>();
  emblem_host_.Width(t.glyph_size);
  emblem_host_.Height(t.glyph_size);
  emblem_ = canvas_.FindName(L"Glyph").as<controls::TextBlock>();
  emblem_.FontSize(t.glyph_size);
  emblem_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  emblem_.VerticalAlignment(xaml::VerticalAlignment::Center);
  emblem_.IsTextScaleFactorEnabled(false);
  dots_ = canvas_.FindName(L"Dots").as<xaml::UIElement>();
  back_visual_ =
      xaml::Hosting::ElementCompositionPreview::GetElementVisual(back_);
  front_visual_ =
      xaml::Hosting::ElementCompositionPreview::GetElementVisual(front_);
  emblem_visual_ =
      xaml::Hosting::ElementCompositionPreview::GetElementVisual(emblem_host_);
  dots_visual_ =
      xaml::Hosting::ElementCompositionPreview::GetElementVisual(dots_);
  const auto compositor = back_visual_.Compositor();
  progress_ = compositor.CreatePropertySet();
  progress_.InsertScalar(L"Open", 0);
  progress_.InsertScalar(L"Shrink", 1 - t.open_scale);
  progress_.InsertScalar(L"Skew",
                         t.open_skew * std::numbers::pi_v<float> / 180);
  progress_.InsertScalar(L"Y", t.open_y);
  // CSS applies scale, translation, then skew, around the SVG origin. The
  // expression preserves that order, including the skewed Y translation.
  const auto bind = [&](const composition::Visual& visual, bool back) {
    const auto transform = compositor.CreateExpressionAnimation(
        L"Matrix4x4(1-p.Open*p.Shrink,0,0,0,"
        L"side*Tan(p.Open*p.Skew)*(1-p.Open*p.Shrink),1-p.Open*p.Shrink,0,0,"
        L"0,0,1,0,p.Open*x+side*Tan(p.Open*p.Skew)*p.Open*p.Y,p.Open*p.Y,0,1)");
    transform.SetReferenceParameter(L"p", progress_);
    transform.SetScalarParameter(L"side", back ? 1.0f : -1.0f);
    transform.SetScalarParameter(L"x", back ? t.back_x : t.front_x);
    visual.StartAnimation(L"TransformMatrix", transform);
  };
  bind(back_visual_, true);
  bind(front_visual_, false);
  animation_ = compositor.CreateScalarKeyFrameAnimation();
  animation_.Duration(Ms(t.motion_ms));
  animation_.InsertExpressionKeyFrame(0, L"this.StartingValue");
  opacity_ = compositor.CreateScalarKeyFrameAnimation();
  opacity_.Duration(Ms(t.motion_ms));
  opacity_.InsertExpressionKeyFrame(0, L"this.StartingValue");
  easing_ = Bezier(compositor, t.easing);
}

FolderIcon::~FolderIcon() {
  Reset();
  try {
    back_visual_.StopAnimation(L"TransformMatrix");
    front_visual_.StopAnimation(L"TransformMatrix");
  } catch (...) {
    // The island can release its composition tree before retained rows.
  }
}
void FolderIcon::Reset() noexcept {
  try {
    progress_.StopAnimation(L"Open");
    emblem_visual_.StopAnimation(L"Opacity");
    dots_visual_.StopAnimation(L"Opacity");
  } catch (...) {
    // Recycling during native window teardown may follow tree disposal.
  }
  initialized_ = false;
}

void FolderIcon::Update(bool open,
                        bool active,
                        std::string_view glyph,
                        const ThemeVm& theme,
                        Brushes& brushes,
                        const NativeMotion& motion,
                        bool animate,
                        unsigned live_kind) {
  // Keep the animated folder layers; provider artwork is an 11px emblem
  // on the front, sharing the existing open/close and active-dots animations.
  const auto provider =
      !glyph.empty() || !live_kind                                ? 0u
      : live_kind == std::to_underlying(LiveFolderProvider::kRss) ? 1u
                                                                  : 2u;
  if (provider_kind_ != provider) {
    if (provider_icon_) {
      std::uint32_t index = 0;
      if (emblem_host_.Children().IndexOf(provider_icon_, index))
        emblem_host_.Children().RemoveAt(index);
      provider_icon_ = nullptr;
    }
    provider_kind_ = provider;
    if (provider) {
      provider_icon_ =
          SourceIcon(brushes.text, provider == 1u ? design::icons::kLogoRss
                                                  : design::icons::kLogoGithub);
      provider_icon_.Width(kTokens.folder.glyph_size);
      provider_icon_.Height(kTokens.folder.glyph_size);
      emblem_host_.Children().Append(provider_icon_);
    }
    emblem_.Visibility(provider ? xaml::Visibility::Collapsed
                                : xaml::Visibility::Visible);
  }
  const auto& t = kTokens.folder;
  const bool contrast = brushes.high_contrast();
  const bool live = live_kind != 0;
  const auto accent =
      (live || theme.accent.a()) ? theme.accent : brushes.system_accent();
  if (!theme_ready_ || live_ != live || dark_ != theme.dark ||
      contrast_ != contrast || accent_ != accent) {
    const auto rear =
        contrast
            ? brushes.pill
            : brushes.For(Mix(Color{theme.dark ? t.back_dark : t.back_light},
                              accent, t.back_accent));
    const auto front =
        contrast ? brushes.pill
                 : brushes.For(
                       Mix(accent, Color{theme.dark ? t.black : t.white},
                           theme.dark ? t.front_dark_mix : t.front_light_mix));
    const auto primary =
        theme.dark ? Mix(Color{t.branding_dark}, accent, t.primary_dark_weight)
                   : Mix(accent, Color{t.black}, t.stroke_light_mix);
    // Live Folders retain their existing accent-based outline.
    const auto stroke =
        contrast ? brushes.text
                 : brushes.For(theme.dark ? Mix(Color{t.stroke_dark},
                                                live ? accent : primary,
                                                t.stroke_dark_mix)
                                          : primary);
    const auto set_fill = [](const shapes::Shape& shape,
                             const xaml::Media::Brush& fill) {
      if (shape.Fill() != fill)
        shape.Fill(fill);
    };
    set_fill(canvas_.FindName(L"BackFill").as<shapes::Path>(), rear);
    const auto front_fill =
        canvas_.FindName(L"FrontFill").as<shapes::Rectangle>();
    set_fill(front_fill, front);
    for (const auto name : {L"BackShade", L"FrontShade"}) {
      const auto shape = canvas_.FindName(name).as<shapes::Shape>();
      if (shape.Stroke() != stroke)
        shape.Stroke(stroke);
      auto shade = shape.Fill().try_as<xaml::Media::LinearGradientBrush>();
      if (!shade) {
        shape.StrokeThickness(t.stroke_width);
        shade = xaml::Media::LinearGradientBrush();
        xaml::Media::GradientStop white, black;
        white.Color(NativeColor(Color{t.white}));
        white.Offset(0);
        black.Color(NativeColor(Color{t.black}));
        black.Offset(1);
        shade.GradientStops().Append(white);
        shade.GradientStops().Append(black);
        shape.Fill(shade);
      }
      if (!theme_ready_ || live_ != live) {
        const bool back = std::wstring_view(name) == L"BackShade";
        const auto inset = live ? 0.0f : t.stroke_width / 2;
        if (!back && (!live || theme_ready_)) {
          // Rectangle draws its stroke inside its layout bounds. Expand the
          // shade bounds so its outline is centered on the solid silhouette.
          controls::Canvas::SetLeft(
              shape, controls::Canvas::GetLeft(front_fill) - inset);
          controls::Canvas::SetTop(
              shape, controls::Canvas::GetTop(front_fill) - inset);
          shape.Width(front_fill.Width() + 2 * inset);
          shape.Height(front_fill.Height() + 2 * inset);
        }
        if (live) {
          shade.MappingMode(
              xaml::Media::BrushMappingMode::RelativeToBoundingBox);
          shade.StartPoint({0, 0});
          shade.EndPoint({0, 1});
        } else {
          shade.MappingMode(xaml::Media::BrushMappingMode::Absolute);
          shade.StartPoint({0, back ? t.back_shade_start : inset});
          shade.EndPoint(
              {0, back ? t.back_shade_end : t.front_shade_height + inset});
        }
      }
      const auto opacity =
          contrast ? 0.0 : static_cast<double>(t.shade_opacity);
      if (shade.Opacity() != opacity)
        shade.Opacity(opacity);
    }
    if (emblem_.Foreground() != stroke)
      emblem_.Foreground(stroke);
    for (const auto child : dots_.as<controls::Canvas>().Children())
      set_fill(child.as<shapes::Ellipse>(), stroke);
    dark_ = theme.dark;
    contrast_ = contrast;
    accent_ = accent;
    live_ = live;
    theme_ready_ = true;
  }
  if (glyph_ != glyph) {
    glyph_ = glyph;
    const auto text = winrt::to_hstring(glyph);
    emblem_.FontFamily(xaml::Media::FontFamily(winrt::to_hstring(
        IsFluentIcon(text) ? kTokens.type.icon_family
                           : kTokens.workspace_picker.emoji_family)));
    emblem_.Text(text);
  }
  const bool dots_visible = active && !open;
  const bool animated = motion.Enabled(contrast);
  if (!initialized_ || dots_visible_ != dots_visible || !animated) {
    const auto fade = [&](const composition::Visual& visual, bool visible) {
      if (initialized_ && animate && animated) {
        opacity_.Duration(Ms(motion.Duration(t.motion_ms)));
        opacity_.InsertKeyFrame(1, visible ? 1.0f : 0.0f, easing_);
        visual.StartAnimation(L"Opacity", opacity_);
      } else {
        visual.StopAnimation(L"Opacity");
        visual.Opacity(visible ? 1.0f : 0.0f);
      }
    };
    fade(emblem_visual_, !dots_visible);
    fade(dots_visual_, dots_visible);
    dots_visible_ = dots_visible;
  }
  if (!initialized_ || open_ != open || !animated) {
    if (initialized_ && animate && animated) {
      animation_.Duration(Ms(motion.Duration(t.motion_ms)));
      animation_.InsertKeyFrame(1, open ? 1.0f : 0.0f, easing_);
      progress_.StartAnimation(L"Open", animation_);
    } else {
      progress_.StopAnimation(L"Open");
      progress_.InsertScalar(L"Open", open ? 1.0f : 0.0f);
    }
    open_ = open;
    initialized_ = true;
  }
}
}  // namespace kr::win
