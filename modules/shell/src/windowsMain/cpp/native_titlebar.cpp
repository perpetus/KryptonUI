#include "native_titlebar.hpp"

#include <dwmapi.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Windows.Foundation.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <utility>

#include "krypton/ui/core/env.hpp"
#include "krypton/ui/platform/platform.hpp"
#include "krypton/ui/shell/render_stats.hpp"
#include "native_input.hpp"
#include "xaml_factory.hpp"

namespace kr::win {
namespace {
constexpr wchar_t kNonRudeWindowProperty[] = L"NonRudeHWND";
thread_local std::vector<std::pair<HWND, NativeTitleBar*>> title_bars;
using winrt::Microsoft::UI::Input::NonClientRegionKind;
constexpr std::array kButtonRegions{NonClientRegionKind::Minimize,
                                    NonClientRegionKind::Maximize,
                                    NonClientRegionKind::Close};
}  // namespace

namespace windowing = winrt::Microsoft::UI::Windowing;
using winrt::Microsoft::UI::Input::InputNonClientPointerSource;
using winrt::Microsoft::UI::Input::NonClientRegionKind;
void AppWindowChangedRevoker::Subscribe(
    const windowing::AppWindow& source,
    const winrt::Windows::Foundation::TypedEventHandler<
        windowing::AppWindow,
        windowing::AppWindowChangedEventArgs>& handler) {
  Reset();
  token_ = source.Changed(handler);
  source_ = source;
}

void AppWindowChangedRevoker::Reset() noexcept {
  if (source_) {
    source_.Changed(token_);
    source_ = nullptr;
    token_ = {};
  }
}

Result<void> NativeTitleBar::Initialize(HWND parent,
                                        ShellViewDelegate& delegate) noexcept {
  try {
    profile_ = EnvFlag("KR_UI_STATS");
    if (!windowing::AppWindowTitleBar::IsCustomizationSupported())
      return Fail(ErrorCode::kUnsupported,
                  "Native title bar customization is unavailable");
    parent_ = parent;
    delegate_ = &delegate;
    scale_ =
        static_cast<float>(GetDpiForWindow(parent_)) / USER_DEFAULT_SCREEN_DPI;
    window_ = windowing::AppWindow::GetFromWindowId(
        winrt::Microsoft::UI::GetWindowIdFromWindow(parent_));
    bar_ = window_.TitleBar();
    BOOL dark = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(parent_, DWMWA_USE_IMMERSIVE_DARK_MODE,
                                        &dark, sizeof(dark))))
      previous_dark_ = dark;
    COLORREF border = DWMWA_COLOR_DEFAULT;
    if (SUCCEEDED(DwmGetWindowAttribute(parent_, DWMWA_BORDER_COLOR, &border,
                                        sizeof(border))))
      previous_border_ = border;
    previous_extended_ = bar_.ExtendsContentIntoTitleBar();
    applied_dark_ = previous_dark_;
    applied_border_ = previous_border_;
    previous_height_ = bar_.PreferredHeightOption();
    bar_.ExtendsContentIntoTitleBar(true);
    bar_.PreferredHeightOption(windowing::TitleBarHeightOption::Standard);
    bar_.IconShowOptions(windowing::IconShowOptions::HideIconAndSystemMenu);
    input_ = InputNonClientPointerSource::GetForWindowId(window_.Id());
    lifetime_ = std::make_shared<int>(0);
    const std::weak_ptr<int> weak = lifetime_;
    metrics_changed_.Subscribe(
        window_,
        [this, weak](auto&&, const windowing::AppWindowChangedEventArgs& args) {
          if (weak.expired())
            return;
          if (args.DidPresenterChange())
            AllowHostFullscreen();
          PublishMetrics();
          if (args.DidSizeChange() || args.DidPresenterChange() ||
              args.DidVisibilityChange())
            PassInputThrough();
        });
    AllowHostFullscreen();
    PublishMetrics();
    PassInputThrough();
    title_bars.emplace_back(parent_, this);
    return {};
  } catch (const winrt::hresult_error&) {
    Reset();
    return Fail(ErrorCode::kPlatform,
                "Could not configure the native title bar");
  } catch (...) {
    Reset();
    return Fail(ErrorCode::kPlatform,
                "Could not initialize the native title bar");
  }
}

namespace {
struct MetricsEntry {
  HWND parent;
  void* context;
  NativeTitleBar::MetricsListener listener;
};
thread_local std::vector<MetricsEntry> metrics_listeners;
thread_local std::vector<std::pair<HWND, NativeTitleBarMetrics>>
    current_metrics;
}  // namespace

void NativeTitleBar::Listen(HWND parent,
                            void* context,
                            MetricsListener listener) {
  Unlisten(context);
  metrics_listeners.push_back({parent, context, listener});
}

void NativeTitleBar::Unlisten(void* context) noexcept {
  std::erase_if(metrics_listeners, [context](const auto& entry) {
    return entry.context == context;
  });
}

std::optional<NativeTitleBarMetrics> NativeTitleBar::Current(
    HWND parent) noexcept {
  for (const auto& [window, metrics] : current_metrics)
    if (window == parent)
      return metrics;
  return std::nullopt;
}

NativeTitleBar::~NativeTitleBar() {
  Reset();
}

NativeTitleBar* NativeTitleBar::ForWindow(HWND parent) noexcept {
  for (const auto& [window, title_bar] : title_bars)
    if (window == parent)
      return title_bar;
  return nullptr;
}

void NativeTitleBar::SetJoinedOwner(void* context,
                                    PointerChanged refresh) noexcept {
  joined_owner_ = context;
  joined_refresh_ = refresh;
}

void NativeTitleBar::ClearJoinedOwner(void* context) noexcept {
  if (joined_owner_ != context)
    return;
  joined_owner_ = nullptr;
  joined_refresh_ = nullptr;
  SetCaptionRegions({}, {});
}

void NativeTitleBar::Reset() noexcept {
  std::erase_if(title_bars,
                [this](const auto& item) { return item.second == this; });
  std::erase_if(current_metrics,
                [this](const auto& entry) { return entry.first == parent_; });
  lifetime_.reset();
  metrics_changed_.Reset();
  RevokeCaptionInput();
  delegate_ = nullptr;
  try {
    if (input_ && IsWindow(parent_)) {
      input_.ClearRegionRects(NonClientRegionKind::Passthrough);
      if (!applied_caption_.empty())
        input_.ClearRegionRects(NonClientRegionKind::Caption);
      for (std::size_t i = 0; i < kButtonRegions.size(); ++i)
        if (!applied_buttons_[i].empty())
          input_.ClearRegionRects(kButtonRegions[i]);
    }
    if (bar_ && IsWindow(parent_)) {
      bar_.PreferredHeightOption(previous_height_);
      bar_.ExtendsContentIntoTitleBar(previous_extended_);
      if (previous_dark_)
        DwmSetWindowAttribute(parent_, DWMWA_USE_IMMERSIVE_DARK_MODE,
                              &*previous_dark_, sizeof(BOOL));
      if (previous_border_)
        DwmSetWindowAttribute(parent_, DWMWA_BORDER_COLOR, &*previous_border_,
                              sizeof(COLORREF));
    }
  } catch (...) {
    // The host can already be destroying its non-client area.
  }
  if (non_rude_marker_ && IsWindow(parent_) &&
      !GetPropW(parent_, kNonRudeWindowProperty))
    SetPropW(parent_, kNonRudeWindowProperty, non_rude_marker_);
  non_rude_marker_ = nullptr;
  parent_ = nullptr;
  bar_ = nullptr;
  input_ = nullptr;
  standard_metrics_ = {};
  measured_ = false;
  caption_regions_.clear();
  button_regions_ = {};
  for (auto& region : applied_buttons_)
    region.clear();
  joined_owner_ = nullptr;
  joined_refresh_ = nullptr;
  passthrough_regions_.clear();
  applied_caption_.clear();
  applied_passthrough_.clear();
  caption_visible_ = true;
  window_ = nullptr;
  previous_dark_.reset();
  previous_border_.reset();
  applied_dark_.reset();
  applied_border_.reset();
  applied_palette_.reset();
}

void NativeTitleBar::AllowHostFullscreen() noexcept {
  // AppWindow's overlapped presenter marks its HWND NonRudeHWND, keeping the
  // taskbar above even a correctly sized fullscreen browser window. We borrow
  // AppWindow only for caption controls; the host owns presentation and taskbar
  // policy. Preserve the SDK's marker for detach without changing presenters,
  // window styles, bounds, activation, or the host's background-fullscreen
  // hack.
  if (const auto marker = RemovePropW(parent_, kNonRudeWindowProperty);
      marker && !non_rude_marker_)
    non_rude_marker_ = marker;
}

void NativeTitleBar::SetScale(float scale) {
  if (scale_ != scale) {
    scale_ = scale;
    PublishMetrics();
    PassInputThrough();
  }
}

Result<void> NativeTitleBar::SetCaptionVisible(bool visible) noexcept {
  if (!bar_)
    return {};
  try {
    const auto height = visible ? windowing::TitleBarHeightOption::Standard
                                : windowing::TitleBarHeightOption::Collapsed;
    if (bar_.PreferredHeightOption() == height && caption_visible_ == visible &&
        bar_.ExtendsContentIntoTitleBar())
      return {};
    if (!bar_.ExtendsContentIntoTitleBar())
      bar_.ExtendsContentIntoTitleBar(true);
    if (bar_.PreferredHeightOption() != height)
      bar_.PreferredHeightOption(height);
    AllowHostFullscreen();
    caption_visible_ = visible;
    PublishMetrics();
    PassInputThrough();
    return {};
  } catch (...) {
    return Fail(ErrorCode::kPlatform,
                "Could not update native caption visibility");
  }
}

void NativeTitleBar::RefreshMetrics() {
  PublishMetrics();
  PassInputThrough();
}

void NativeTitleBar::PublishMetrics() {
  if (!bar_ || !delegate_)
    return;
  // Collapsed captions report zero extents. Retain their measured standard
  // bounds so the shared reveal region does not shrink while they are hidden.
  const auto previous = standard_metrics_;
  if (bar_.PreferredHeightOption() !=
      windowing::TitleBarHeightOption::Collapsed) {
    const auto height = bar_.Height();
    const auto left = bar_.LeftInset(), right = bar_.RightInset();
    if (height > 0 && (left > 0 || right > 0)) {
      standard_metrics_ = {.enabled = true,
                           .height = static_cast<float>(height) / scale_,
                           .left_inset = static_cast<float>(left) / scale_,
                           .right_inset = static_cast<float>(right) / scale_};
      measured_ = true;
    } else if (!measured_) {
      const auto style = GetWindowLongPtrW(parent_, GWL_STYLE);
      const bool can_show = (style & WS_SYSMENU) != 0;
      const int button_count =
          can_show ? (style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX) ? 3 : 1) : 0;
      const bool reversed =
          (GetWindowLongPtrW(parent_, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
      const auto controls = FindSdkCaptionControls(parent_);
      RECT bounds{};
      const bool have_bounds = controls && GetWindowRect(controls, &bounds) &&
                               bounds.right > bounds.left &&
                               bounds.bottom > bounds.top;
      const float width = have_bounds
                              ? (bounds.right - bounds.left) / scale_
                              : button_count * kTokens.caption.button_width;
      standard_metrics_ = {.enabled = true,
                           .height = height > 0
                                         ? height / scale_
                                         : kTokens.spacing.toolbar_height,
                           .left_inset = reversed ? width : 0,
                           .right_inset = reversed ? 0 : width};
    }
  }
  standard_metrics_.enabled = true;
  if (previous == standard_metrics_)
    return;
  delegate_->OnNativeTitleBarChanged(standard_metrics_);
  const auto parent = parent_;
  const auto metrics = standard_metrics_;
  bool stored = false;
  for (auto& [window, value] : current_metrics) {
    if (window == parent) {
      value = metrics;
      stored = true;
    }
  }
  if (!stored)
    current_metrics.emplace_back(parent, metrics);
  // A listener may unregister; notify a snapshot.
  const auto listeners = metrics_listeners;
  for (const auto& entry : listeners)
    if (entry.parent == parent && entry.listener)
      entry.listener(entry.context, metrics);
}

void NativeTitleBar::ObserveCaptionInput(
    void* context,
    PointerChanged pointer_changed,
    MoveSizeChanged move_size_changed) try {
  RevokeCaptionInput();
  if (!input_)
    return;
  const std::weak_ptr<int> weak = lifetime_;
  const auto pointer = [this, weak, context, pointer_changed](auto&&, auto&&) {
    if (weak.expired())
      return;
    if (joined_refresh_)
      joined_refresh_(joined_owner_);
    else
      pointer_changed(context);
  };
  caption_input_ = input_;
  pointer_entered_ = caption_input_.PointerEntered(pointer);
  pointer_exited_ = caption_input_.PointerExited(pointer);
  pointer_moved_ = caption_input_.PointerMoved(pointer);
  const auto button = [this, weak](auto&&, auto&&) {
    if (!weak.expired() && joined_refresh_)
      joined_refresh_(joined_owner_);
  };
  pointer_pressed_ = caption_input_.PointerPressed(button);
  pointer_released_ = caption_input_.PointerReleased(button);
  if (caption_input_.try_as<
          winrt::Microsoft::UI::Input::IInputNonClientPointerSource2>()) {
    entered_move_size_ = caption_input_.EnteredMoveSize(
        [weak, context, move_size_changed](auto&&, auto&&) {
          if (!weak.expired())
            move_size_changed(context, true);
        });
    exited_move_size_ = caption_input_.ExitedMoveSize(
        [weak, context, move_size_changed](auto&&, auto&&) {
          if (!weak.expired())
            move_size_changed(context, false);
        });
  }
} catch (const winrt::hresult_error&) {
  // The frame's native move and mouse messages still drive hover if the
  // runtime cannot provide a revocable notification.
  RevokeCaptionInput();
}

void NativeTitleBar::RevokeCaptionInput() noexcept {
  if (!caption_input_)
    return;
  const auto source = std::exchange(caption_input_, nullptr);
  try {
    if (pointer_entered_)
      source.PointerEntered(pointer_entered_);
    if (pointer_exited_)
      source.PointerExited(pointer_exited_);
    if (pointer_moved_)
      source.PointerMoved(pointer_moved_);
    if (pointer_pressed_)
      source.PointerPressed(pointer_pressed_);
    if (pointer_released_)
      source.PointerReleased(pointer_released_);
    if (entered_move_size_)
      source.EnteredMoveSize(entered_move_size_);
    if (exited_move_size_)
      source.ExitedMoveSize(exited_move_size_);
  } catch (...) {
    // A destroyed frame has already released its non-client input source.
  }
  pointer_entered_ = pointer_exited_ = pointer_moved_ = pointer_pressed_ =
      pointer_released_ = entered_move_size_ = exited_move_size_ = {};
}

NativeTitleBar::RegionUpdate NativeTitleBar::SetCaptionRegions(
    std::span<const Rect> caption,
    std::span<const Rect> passthrough,
    const CaptionTargets& buttons) noexcept try {
  if (!input_)
    return RegionUpdate::kUnchanged;
  if (!std::ranges::equal(caption, caption_regions_))
    caption_regions_.assign(caption.begin(), caption.end());
  if (!std::ranges::equal(passthrough, passthrough_regions_))
    passthrough_regions_.assign(passthrough.begin(), passthrough.end());
  button_regions_ = buttons;
  return ApplyInputRegions();
} catch (...) {
  return RegionUpdate::kUnchanged;
}

void NativeTitleBar::PassInputThrough() noexcept {
  // AppWindow can reset regions when its caption state or size changes.
  ApplyInputRegions(true);
}

NativeTitleBar::RegionUpdate NativeTitleBar::ApplyInputRegions(
    bool verify) noexcept try {
  if (!input_ || !bar_)
    return RegionUpdate::kUnchanged;
  const auto px = [this](float dip) {
    return static_cast<int>(std::lround(dip * scale_));
  };
  const auto apply = [&](NonClientRegionKind kind, std::span<const Rect> dips,
                         std::vector<NativeRect>& applied) {
    region_pixels_.clear();
    for (const auto& rect : dips) {
      const int left = px(rect.x), top = px(rect.y);
      const int width = px(rect.right()) - left;
      const int height = px(rect.bottom()) - top;
      if (width > 0 && height > 0)
        region_pixels_.push_back({left, top, width, height});
    }
    if (applied == region_pixels_) {
      if (!verify || applied.empty() ||
          std::ranges::equal(input_.GetRegionRects(kind), applied))
        return false;
    }
    if (region_pixels_.empty())
      input_.ClearRegionRects(kind);
    else
      input_.SetRegionRects(kind, region_pixels_);
    applied.swap(region_pixels_);
    return true;
  };
  passthrough_bounds_ = passthrough_regions_;
  if (const auto height = bar_.Height(); caption_visible_ && height > 0) {
    const auto left = bar_.LeftInset();
    const auto right = window_.ClientSize().Width - bar_.RightInset();
    if (right > left)
      passthrough_bounds_.push_back(
          {left / scale_, 0, (right - left) / scale_, height / scale_});
  }
  // Use disjoint regions so the SDK never interprets an interactive control
  // as a caption because of overlap precedence.
  const auto pass =
      passthrough_partition_.Update(passthrough_bounds_, caption_regions_);
  apply(NonClientRegionKind::Passthrough, pass, applied_passthrough_);
  for (std::size_t i = 0; i < kButtonRegions.size(); ++i)
    apply(kButtonRegions[i], button_regions_[i], applied_buttons_[i]);
  if (!apply(NonClientRegionKind::Caption, caption_regions_, applied_caption_))
    return RegionUpdate::kUnchanged;
  return applied_caption_.empty() ? RegionUpdate::kCleared : RegionUpdate::kSet;
} catch (...) {
  return RegionUpdate::kUnchanged;
}

void NativeTitleBar::ApplyTheme(bool dark_scheme,
                                bool contrast,
                                winrt::Windows::UI::Color chrome_text,
                                std::optional<Color> floor) {
  if (!bar_)
    return;
  const BOOL dark = dark_scheme && !contrast;
  const auto started = profile_ ? std::chrono::steady_clock::now()
                                : std::chrono::steady_clock::time_point{};
  if (!applied_dark_ || *applied_dark_ != dark) {
    if (SUCCEEDED(DwmSetWindowAttribute(parent_, DWMWA_USE_IMMERSIVE_DARK_MODE,
                                        &dark, sizeof(dark))))
      applied_dark_ = dark;
  }
  const COLORREF border = contrast ? DWMWA_COLOR_DEFAULT : DWMWA_COLOR_NONE;
  const auto after_dark = profile_ ? std::chrono::steady_clock::now() : started;
  if (!applied_border_ || *applied_border_ != border) {
    if (SUCCEEDED(DwmSetWindowAttribute(parent_, DWMWA_BORDER_COLOR, &border,
                                        sizeof(border))))
      applied_border_ = border;
  }
  const auto& theme = dark_scheme ? kTokens.dark : kTokens.light;
  if (floor)
    floor = floor->WithAlpha(255);
  const auto palette = contrast ? Palette{.high_contrast = true}
                                : Palette{.ink = chrome_text,
                                          .hover = theme.button_hover,
                                          .pressed = theme.button_pressed,
                                          .floor = floor};
  const auto after_border =
      profile_ ? std::chrono::steady_clock::now() : started;
  if (applied_palette_ && *applied_palette_ == palette)
    return;
  if (contrast) {
    if (applied_palette_) {
      bar_.ButtonBackgroundColor(nullptr);
      bar_.ButtonInactiveBackgroundColor(nullptr);
      bar_.ButtonForegroundColor(nullptr);
      bar_.ButtonInactiveForegroundColor(nullptr);
      bar_.ButtonHoverBackgroundColor(nullptr);
      bar_.ButtonHoverForegroundColor(nullptr);
      bar_.ButtonPressedBackgroundColor(nullptr);
      bar_.ButtonPressedForegroundColor(nullptr);
    }
    applied_palette_ = palette;
    return;
  }
  const auto* previous = applied_palette_ && !applied_palette_->high_contrast
                             ? &*applied_palette_
                             : nullptr;
  const auto color = [](winrt::Windows::UI::Color value) {
    return winrt::box_value(value)
        .as<winrt::Windows::Foundation::IReference<
            winrt::Windows::UI::Color>>();
  };
  const bool floor_changed = !previous || previous->floor != palette.floor;
  if (floor_changed) {
    const auto background = color(NativeColor(palette.floor.value_or(Color{})));
    bar_.ButtonBackgroundColor(background);
    bar_.ButtonInactiveBackgroundColor(background);
  }
  // Translucent states blend with whatever lies under the buttons: through the
  // chrome's caption cutout that is the page. Over a floor, blend them here.
  const auto state = [&palette](std::uint32_t value) {
    const Color top{value};
    return NativeColor(palette.floor ? Mix(*palette.floor, top.WithAlpha(255),
                                           top.a() / 255.0f)
                                     : top);
  };
  if (!previous || previous->ink != palette.ink) {
    const auto foreground = color(palette.ink);
    bar_.ButtonForegroundColor(foreground);
    bar_.ButtonInactiveForegroundColor(foreground);
    bar_.ButtonHoverForegroundColor(foreground);
    bar_.ButtonPressedForegroundColor(foreground);
  }
  if (floor_changed || previous->hover != palette.hover)
    bar_.ButtonHoverBackgroundColor(color(state(palette.hover)));
  if (floor_changed || previous->pressed != palette.pressed)
    bar_.ButtonPressedBackgroundColor(color(state(palette.pressed)));
  applied_palette_ = palette;
  if (profile_) {
    const auto ended = std::chrono::steady_clock::now();
    if (ended - started > RenderStats::kBudget) {
      const auto ms = [](auto value) {
        return std::chrono::duration<double, std::milli>(value).count();
      };
      platform::WriteDefaultLog(
          LogLevel::kWarning,
          std::format("native caption update: dark {:.3f}, border {:.3f}, "
                      "button colors {:.3f} ms",
                      ms(after_dark - started), ms(after_border - after_dark),
                      ms(ended - after_border)));
    }
  }
}

}  // namespace kr::win
