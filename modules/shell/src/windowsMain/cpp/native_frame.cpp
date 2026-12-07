#include "native_frame.hpp"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>

namespace kr::win {
namespace {
LRESULT NativeHit(FrameHit hit) noexcept {
  switch (hit) {
    case FrameHit::kCaption:
      return HTCAPTION;
    case FrameHit::kLeft:
      return HTLEFT;
    case FrameHit::kRight:
      return HTRIGHT;
    case FrameHit::kTop:
      return HTTOP;
    case FrameHit::kBottom:
      return HTBOTTOM;
    case FrameHit::kTopLeft:
      return HTTOPLEFT;
    case FrameHit::kTopRight:
      return HTTOPRIGHT;
    case FrameHit::kBottomLeft:
      return HTBOTTOMLEFT;
    case FrameHit::kBottomRight:
      return HTBOTTOMRIGHT;
    case FrameHit::kClient:
      return HTCLIENT;
  }
  return HTCLIENT;
}
}  // namespace

namespace {
// Hosted frames share a parent subclassed by its owning NativeFrame.
thread_local std::vector<NativeFrame*> hosted_frames;
}  // namespace

NativeFrame::~NativeFrame() {
  Reset();
}

Result<void> NativeFrame::InitializeHosted(HWND parent,
                                           void* context,
                                           SettingsChanged settings,
                                           ActivationChanged activation) {
  if (parent_ || !IsWindow(parent) ||
      GetWindowThreadProcessId(parent, nullptr) != GetCurrentThreadId())
    return Fail(ErrorCode::kInvalidArgument,
                "Frame requires an owning UI thread");
  hosted_frames.push_back(this);
  hosted_ = true;
  parent_ = parent;
  context_ = context;
  settings_ = settings;
  activation_ = activation;
  RefreshMetrics();
  return {};
}

Result<void> NativeFrame::Initialize(HWND parent,
                                     void* context,
                                     SettingsChanged settings,
                                     ActivationChanged activation) {
  if (parent_ || !IsWindow(parent) ||
      GetWindowThreadProcessId(parent, nullptr) != GetCurrentThreadId())
    return Fail(ErrorCode::kInvalidArgument,
                "Frame requires an owning UI thread");
  if (!SetWindowSubclass(parent, ParentProcedure,
                         reinterpret_cast<UINT_PTR>(this),
                         reinterpret_cast<DWORD_PTR>(this)))
    return Fail(ErrorCode::kPlatform, "Could not subclass the host frame");
  parent_ = parent;
  context_ = context;
  settings_ = settings;
  activation_ = activation;
  RefreshMetrics();
  return {};
}

Result<void> NativeFrame::AttachChild(HWND child) {
  if (std::ranges::find(children_, child, &IslandChild::window) !=
      children_.end())
    return {};
  children_.push_back({child});
  if (!SetWindowSubclass(child, IslandProcedure,
                         reinterpret_cast<UINT_PTR>(this),
                         reinterpret_cast<DWORD_PTR>(this))) {
    children_.pop_back();
    return Fail(ErrorCode::kPlatform, "Could not subclass the chrome island");
  }
  return {};
}

Result<void> NativeFrame::AttachIsland(HWND island) {
  if (!parent_ || !IsChild(parent_, island))
    return Fail(ErrorCode::kInvalidArgument,
                "Island is not a child of this frame");
  auto result = AttachChild(island);
  if (!result)
    return result;
  struct Visit {
    NativeFrame& frame;
    bool ok = true;
  } visit{*this};
  EnumChildWindows(
      island,
      [](HWND child, LPARAM context) noexcept -> BOOL {
        auto& visit = *reinterpret_cast<Visit*>(context);
        try {
          visit.ok = visit.frame.AttachChild(child).has_value();
        } catch (...) {
          visit.ok = false;
        }
        return visit.ok;
      },
      reinterpret_cast<LPARAM>(&visit));
  return visit.ok ? Result<void>{}
                  : Fail(ErrorCode::kPlatform, "Could not attach island input");
}

void NativeFrame::Reset() noexcept {
  for (const auto& child : children_)
    if (IsWindow(child.window))
      RemoveWindowSubclass(child.window, IslandProcedure,
                           reinterpret_cast<UINT_PTR>(this));
  children_.clear();
  if (hosted_)
    std::erase(hosted_frames, this);
  else if (IsWindow(parent_))
    RemoveWindowSubclass(parent_, ParentProcedure,
                         reinterpret_cast<UINT_PTR>(this));
  hosted_ = false;
  parent_ = nullptr;
  context_ = nullptr;
  settings_ = nullptr;
  activation_ = nullptr;
  caption_buttons_ = {};
  ClearDragHandles();
  moving_ = system_menu_ = false;
  draggable_ = {};
  geometry_ = {};
  origin_ = {};
  scale_ = 1;
  visible_frame_border_ = 0;
  joined_caption_ = false;
}

void NativeFrame::RefreshMetrics() noexcept {
  if (!parent_)
    return;
  const auto dpi = GetDpiForWindow(parent_);
  scale_ = dpi ? static_cast<float>(dpi) / USER_DEFAULT_SCREEN_DPI : 1;
  RECT client{};
  GetClientRect(parent_, &client);
  origin_ = {};
  ClientToScreen(parent_, &origin_);
  geometry_.client = {0, 0, static_cast<float>(client.right) / scale_,
                      static_cast<float>(client.bottom) / scale_};
  const int padding = GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
  geometry_.resize_x =
      static_cast<float>(GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) +
                         padding) /
      scale_;
  geometry_.resize_y =
      static_cast<float>(GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) +
                         padding) /
      scale_;
  geometry_.resizable =
      (GetWindowLongPtrW(parent_, GWL_STYLE) & WS_THICKFRAME) &&
      !IsZoomed(parent_);
  UINT thickness = 0;
  DwmGetWindowAttribute(parent_, DWMWA_VISIBLE_FRAME_BORDER_THICKNESS,
                        &thickness, sizeof(thickness));
  visible_frame_border_ = static_cast<float>(std::max(1u, thickness)) / scale_;
}

void NativeFrame::Update(std::span<const Rect> draggable,
                         std::span<const Rect> controls,
                         bool fullscreen,
                         Rect caption_strip) {
  geometry_.fullscreen = fullscreen;
  if (caption_strip.empty()) {
    draggable_ = drag_regions_.Update(draggable, controls);
  } else {
    drag_candidates_.assign(draggable.begin(), draggable.end());
    drag_candidates_.push_back(caption_strip);
    draggable_ = drag_regions_.Update(drag_candidates_, controls);
  }
}

bool NativeFrame::SetDragHandles(const std::array<Rect, 2>& bands,
                                 std::span<const Rect> controls) {
  bool changed = false;
  for (std::size_t i = 0; i < bands.size(); ++i) {
    const auto regions =
        drag_handle_partition_.Update(std::span(&bands[i], 1), controls);
    auto& previous = drag_handles_[i];
    if (!std::ranges::equal(previous, regions)) {
      previous.assign(regions.begin(), regions.end());
      changed = true;
    }
  }
  return changed;
}

void NativeFrame::ClearDragHandles() noexcept {
  for (auto& regions : drag_handles_)
    regions.clear();
}

Point NativeFrame::ClientPoint(LPARAM point) const noexcept {
  return {static_cast<float>(GET_X_LPARAM(point) - origin_.x) / scale_,
          static_cast<float>(GET_Y_LPARAM(point) - origin_.y) / scale_};
}

FrameHit NativeFrame::HitTest(LPARAM point) const noexcept {
  const Point client = ClientPoint(point);
  auto geometry = geometry_;
  if (joined_caption_ &&
      client.y < geometry.client.y + geometry.client.height / 2)
    geometry.resize_y = TopResizeInset();
  for (const auto& regions : drag_handles_)
    if (std::ranges::any_of(
            regions, [client](Rect region) { return region.Contains(client); }))
      return HitTestFrame(geometry, client, regions);
  return HitTestFrame(geometry, client, draggable_);
}

float NativeFrame::TopResizeInset() const noexcept {
  return joined_caption_ ? std::min(visible_frame_border_, geometry_.resize_y)
                         : geometry_.resize_y;
}

bool NativeFrame::OverCaptionButtons(Point point) const noexcept {
  return caption_buttons_[0].Contains(point) ||
         caption_buttons_[1].Contains(point);
}

LRESULT NativeFrame::CaptionButtonHit(WPARAM wparam,
                                      LPARAM point) const noexcept {
  LRESULT hit = HTNOWHERE;
  if (!geometry_.fullscreen &&
      DwmDefWindowProc(parent_, WM_NCHITTEST, wparam, point, &hit) &&
      (hit == HTMINBUTTON || hit == HTMAXBUTTON || hit == HTCLOSE ||
       hit == HTSYSMENU || hit == HTHELP))
    return hit;
  return HTNOWHERE;
}

void NativeFrame::OnFrameLoop(UINT message) {
  const bool previous = InFrameLoop();
  if (message == WM_ENTERSIZEMOVE || message == WM_EXITSIZEMOVE)
    moving_ = message == WM_ENTERSIZEMOVE;
  else
    system_menu_ = message == WM_ENTERMENULOOP;
  if (frame_loop_changed_ && previous != InFrameLoop())
    frame_loop_changed_(context_);
}

LRESULT CALLBACK NativeFrame::ParentProcedure(HWND window,
                                              UINT message,
                                              WPARAM wparam,
                                              LPARAM lparam,
                                              UINT_PTR id,
                                              DWORD_PTR data) noexcept {
  auto* frame = reinterpret_cast<NativeFrame*>(data);
  if (frame->caption_mutating_ && !frame->frame_change_traced_ &&
      frame->trace_ &&
      (message == WM_NCCALCSIZE ||
       (message == WM_WINDOWPOSCHANGING && lparam &&
        (reinterpret_cast<const WINDOWPOS*>(lparam)->flags &
         SWP_FRAMECHANGED)))) {
    frame->frame_change_traced_ = true;
    frame->trace_->Record(
        InputTraceEvent::kCaption, window, 0,
        static_cast<std::uint64_t>(CaptionTrace::kFrameChanged));
  }
  // Callbacks may destroy a hosted shell; iterate a snapshot.
  const auto hosted = [window] {
    std::vector<NativeFrame*> result;
    for (auto* candidate : hosted_frames)
      if (candidate->parent_ == window)
        result.push_back(candidate);
    return result;
  };
  const auto alive = [](NativeFrame* candidate) {
    return std::ranges::find(hosted_frames, candidate) != hosted_frames.end();
  };
  if (message == WM_ACTIVATEAPP) {
    try {
      if (frame->activation_)
        frame->activation_(frame->context_, wparam != 0);
      for (auto* other : hosted())
        if (alive(other) && other->activation_)
          other->activation_(other->context_, wparam != 0);
    } catch (...) {
      OutputDebugStringW(L"KryptonUI activation notification failed\n");
    }
  }
  if (message == WM_ENTERSIZEMOVE || message == WM_EXITSIZEMOVE ||
      message == WM_ENTERMENULOOP || message == WM_EXITMENULOOP) {
    try {
      frame->OnFrameLoop(message);
      for (auto* other : hosted())
        if (alive(other))
          other->OnFrameLoop(message);
    } catch (...) {
      // Native move and menu dispatch must continue if a refresh fails.
    }
  }
  if (message == WM_NCHITTEST) {
    // Keep DWM caption hit targets, including HTMAXBUTTON for Snap Layouts.
    if (const auto native = frame->CaptionButtonHit(wparam, lparam);
        native != HTNOWHERE)
      return native;
    if (!frame->geometry_.fullscreen &&
        frame->OverCaptionButtons(frame->ClientPoint(lparam)))
      return DefSubclassProc(window, message, wparam, lparam);
    const auto hit = frame->HitTest(lparam);
    if (hit != FrameHit::kClient)
      return NativeHit(hit);
  }
  if (message == WM_NCLBUTTONDBLCLK && wparam == HTCAPTION &&
      !frame->OverCaptionButtons(frame->ClientPoint(lparam)) &&
      frame->HitTest(lparam) == FrameHit::kCaption) {
    // A blank title area uses the native maximize/restore default before
    // the host can consume the double-click as a client mouse event.
    return DefWindowProcW(window, message, wparam, lparam);
  }
  if (message == WM_NCDESTROY) {
    RemoveWindowSubclass(window, ParentProcedure, id);
    frame->parent_ = nullptr;
    for (auto* other : hosted())
      other->parent_ = nullptr;
    return DefSubclassProc(window, message, wparam, lparam);
  }
  // Do not touch the instance after forwarding: host dispatch may destroy it.
  if (message == WM_WINDOWPOSCHANGED || message == WM_DPICHANGED ||
      message == WM_STYLECHANGED || message == WM_SETTINGCHANGE ||
      message == WM_THEMECHANGED) {
    frame->RefreshMetrics();
    for (auto* other : hosted())
      other->RefreshMetrics();
  }
  if (message == WM_SETTINGCHANGE || message == WM_SYSCOLORCHANGE) {
    try {
      if (frame->settings_)
        frame->settings_(frame->context_);
      for (auto* other : hosted())
        if (alive(other) && other->settings_)
          other->settings_(other->context_);
    } catch (...) {
      OutputDebugStringW(L"KryptonUI native settings update failed\n");
    }
  }
  if (frame->presentation_changed_ &&
      ((message == WM_SHOWWINDOW && wparam) || message == WM_STYLECHANGED ||
       (message == WM_WINDOWPOSCHANGED && lparam &&
        (reinterpret_cast<const WINDOWPOS*>(lparam)->flags &
         SWP_SHOWWINDOW)))) {
    try {
      frame->presentation_changed_(frame->context_);
    } catch (...) {
      // Showing the parent must proceed if the queued refresh is unavailable.
    }
  }
  return DefSubclassProc(window, message, wparam, lparam);
}

LRESULT CALLBACK NativeFrame::IslandProcedure(HWND window,
                                              UINT message,
                                              WPARAM wparam,
                                              LPARAM lparam,
                                              UINT_PTR id,
                                              DWORD_PTR data) noexcept {
  auto* frame = reinterpret_cast<NativeFrame*>(data);
  if (message == WM_NCHITTEST) {
    const auto hit = frame->HitTest(lparam);
    const bool transparent = hit != FrameHit::kClient;
    if (!frame->trace_ || !frame->trace_->Enabled()) {
      if (transparent)
        return HTTRANSPARENT;
      return DefSubclassProc(window, message, wparam, lparam);
    }
    const auto result = transparent
                            ? HTTRANSPARENT
                            : DefSubclassProc(window, message, wparam, lparam);
    // Default dispatch can destroy the window or detach its subclass.
    DWORD_PTR current = 0;
    if (GetWindowSubclass(window, IslandProcedure, id, &current) &&
        current == data) {
      const auto child =
          std::ranges::find(frame->children_, window, &IslandChild::window);
      if (child != frame->children_.end()) {
        // Bits 16–31 contain the actual signed Win32 hit. Bits 8–15
        // contain FrameHit. Low byte: 1 = outside frame drag/resize,
        // 2 = native caption pass-through, 3 = native resize pass-through.
        const std::uint64_t reason = !transparent                ? 1u
                                     : hit == FrameHit::kCaption ? 2u
                                                                 : 3u;
        const auto detail =
            (static_cast<std::uint64_t>(static_cast<std::uint16_t>(result))
             << 16) |
            (static_cast<std::uint64_t>(hit) << 8) | reason;
        if (child->last_hit != detail) {
          child->last_hit = detail;
          frame->trace_->Record(InputTraceEvent::kCaptionHitTest, window, 0,
                                detail);
        }
      }
    }
    return result;
  }
  if (message == WM_PARENTNOTIFY && LOWORD(wparam) == WM_CREATE) {
    try {
      if (!frame->AttachChild(reinterpret_cast<HWND>(lparam)))
        OutputDebugStringW(L"KryptonUI could not attach a new island child\n");
    } catch (...) {
      OutputDebugStringW(L"KryptonUI island child registration failed\n");
    }
  }
  if (message == WM_NCDESTROY) {
    RemoveWindowSubclass(window, IslandProcedure, id);
    std::erase_if(frame->children_, [window](const auto& child) {
      return child.window == window;
    });
  }
  return DefSubclassProc(window, message, wparam, lparam);
}

}  // namespace kr::win
