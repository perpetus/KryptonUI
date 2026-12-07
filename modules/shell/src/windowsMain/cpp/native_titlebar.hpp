#pragma once

#include <windows.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Windows.Graphics.h>

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "krypton/ui/core/color.hpp"
#include "krypton/ui/core/result.hpp"
#include "krypton/ui/layout/drag_regions.hpp"
#include "krypton/ui/platform/shell_view.hpp"

namespace kr::win {

// AppWindow is not weak-referenceable. Its generated auto-revoker would
// dereference a missing IWeakReferenceSource; retain the source and its token.
class AppWindowChangedRevoker {
 public:
  AppWindowChangedRevoker() = default;
  ~AppWindowChangedRevoker() { Reset(); }
  AppWindowChangedRevoker(const AppWindowChangedRevoker&) = delete;
  AppWindowChangedRevoker& operator=(const AppWindowChangedRevoker&) = delete;
  AppWindowChangedRevoker(AppWindowChangedRevoker&&) = delete;
  AppWindowChangedRevoker& operator=(AppWindowChangedRevoker&&) = delete;

  void Subscribe(
      const winrt::Microsoft::UI::Windowing::AppWindow& source,
      const winrt::Windows::Foundation::TypedEventHandler<
          winrt::Microsoft::UI::Windowing::AppWindow,
          winrt::Microsoft::UI::Windowing::AppWindowChangedEventArgs>& handler);
  void Reset() noexcept;

 private:
  winrt::Microsoft::UI::Windowing::AppWindow source_{nullptr};
  winrt::event_token token_{};
};

class NativeTitleBar {
 public:
  NativeTitleBar() = default;
  NativeTitleBar(const NativeTitleBar&) = delete;
  NativeTitleBar& operator=(const NativeTitleBar&) = delete;
  NativeTitleBar(NativeTitleBar&&) = delete;
  NativeTitleBar& operator=(NativeTitleBar&&) = delete;
  ~NativeTitleBar();
  void Reset() noexcept;
  [[nodiscard]] Result<void> Initialize(HWND parent,
                                        ShellViewDelegate& delegate) noexcept;
  void SetScale(float scale);
  void RefreshMetrics();
  using PointerChanged = void (*)(void*);
  using MoveSizeChanged = void (*)(void*, bool);
  void ObserveCaptionInput(void* context,
                           PointerChanged pointer_changed,
                           MoveSizeChanged move_size_changed);
  enum class RegionUpdate { kUnchanged, kSet, kCleared };
  using CaptionTargets = std::array<std::array<Rect, 2>, 3>;
  RegionUpdate SetCaptionRegions(std::span<const Rect> caption,
                                 std::span<const Rect> passthrough,
                                 const CaptionTargets& buttons = {}) noexcept;
  [[nodiscard]] static NativeTitleBar* ForWindow(HWND parent) noexcept;
  void SetJoinedOwner(void* context, PointerChanged refresh) noexcept;
  void ClearJoinedOwner(void* context) noexcept;
  [[nodiscard]] bool HasJoinedOwner() const noexcept { return joined_owner_; }
  // `floor` is the opaque chrome painted under the caption buttons. Without
  // one, they stay transparent over the frame's own paint.
  void ApplyTheme(bool dark,
                  bool high_contrast,
                  winrt::Windows::UI::Color chrome_text,
                  std::optional<Color> floor = std::nullopt);
  [[nodiscard]] Result<void> SetCaptionVisible(bool visible) noexcept;
  [[nodiscard]] bool CaptionVisible() const noexcept {
    return bar_ && caption_visible_;
  }
  [[nodiscard]] bool Enabled() const noexcept { return bar_ != nullptr; }

  // Shells sharing a frame never bind its caption. They follow the metrics the
  // owning shell's title bar publishes for that frame.
  using MetricsListener = void (*)(void* context,
                                   const NativeTitleBarMetrics& metrics);
  static void Listen(HWND parent, void* context, MetricsListener listener);
  static void Unlisten(void* context) noexcept;
  [[nodiscard]] static std::optional<NativeTitleBarMetrics> Current(
      HWND parent) noexcept;

 private:
  void AllowHostFullscreen() noexcept;
  void PublishMetrics();
  void PassInputThrough() noexcept;
  RegionUpdate ApplyInputRegions(bool verify = false) noexcept;
  void RevokeCaptionInput() noexcept;
  HWND parent_ = nullptr;
  HANDLE non_rude_marker_ = nullptr;
  ShellViewDelegate* delegate_ = nullptr;
  winrt::Microsoft::UI::Windowing::AppWindow window_{nullptr};
  winrt::Microsoft::UI::Windowing::AppWindowTitleBar bar_{nullptr};
  winrt::Microsoft::UI::Input::InputNonClientPointerSource input_{nullptr};
  AppWindowChangedRevoker metrics_changed_;
  // Like AppWindow, the non-client input source is not weak-referenceable, so
  // its generated auto-revokers would dereference a missing
  // IWeakReferenceSource. Retain the source and revoke its tokens here.
  winrt::Microsoft::UI::Input::InputNonClientPointerSource caption_input_{
      nullptr};
  winrt::event_token pointer_entered_{}, pointer_exited_{}, pointer_moved_{},
      pointer_pressed_{}, pointer_released_{}, entered_move_size_{},
      exited_move_size_{};
  void* joined_owner_ = nullptr;
  PointerChanged joined_refresh_ = nullptr;
  std::vector<Rect> caption_regions_, passthrough_regions_, passthrough_bounds_;
  CaptionTargets button_regions_{};
  DragRegions passthrough_partition_;
  using NativeRect = winrt::Windows::Graphics::RectInt32;
  std::vector<NativeRect> applied_caption_, applied_passthrough_,
      region_pixels_;
  std::array<std::vector<NativeRect>, 3> applied_buttons_;
  std::shared_ptr<int> lifetime_;
  bool previous_extended_ = false;
  winrt::Microsoft::UI::Windowing::TitleBarHeightOption previous_height_{};
  NativeTitleBarMetrics standard_metrics_;
  bool measured_ = false;
  bool caption_visible_ = true;
  float scale_ = 1;
  std::optional<BOOL> previous_dark_;
  std::optional<COLORREF> previous_border_;
  std::optional<BOOL> applied_dark_;
  std::optional<COLORREF> applied_border_;
  struct Palette {
    winrt::Windows::UI::Color ink{};
    std::uint32_t hover = 0, pressed = 0;
    bool high_contrast = false;
    std::optional<Color> floor;
    bool operator==(const Palette&) const = default;
  };
  std::optional<Palette> applied_palette_;
  bool profile_ = false;
};

}  // namespace kr::win
