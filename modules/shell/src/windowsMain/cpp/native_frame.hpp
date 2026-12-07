#pragma once

// clang-format off
#include <windows.h>
#include <commctrl.h>
// clang-format on

#include <array>
#include <span>
#include <vector>

#include "input_trace.hpp"
#include "krypton/ui/core/result.hpp"
#include "krypton/ui/layout/drag_regions.hpp"
#include "krypton/ui/layout/frame_hit_test.hpp"

namespace kr::win {

class NativeFrame {
 public:
  using SettingsChanged = void (*)(void*);
  using ActivationChanged = void (*)(void*, bool);
  using FrameLoopChanged = void (*)(void*);
  NativeFrame() = default;
  ~NativeFrame();
  NativeFrame(const NativeFrame&) = delete;
  NativeFrame& operator=(const NativeFrame&) = delete;

  [[nodiscard]] Result<void> Initialize(HWND parent,
                                        void* context,
                                        SettingsChanged settings,
                                        ActivationChanged activation = nullptr);
  // A shell sharing a frame owned by another shell. Its islands pass drag
  // regions through to that frame; it never subclasses the parent. The owning
  // frame relays activation, metrics and settings changes.
  [[nodiscard]] Result<void> InitializeHosted(
      HWND parent,
      void* context,
      SettingsChanged settings,
      ActivationChanged activation = nullptr);
  [[nodiscard]] Result<void> AttachIsland(HWND island);
  void Reset() noexcept;
  void Update(std::span<const Rect> draggable,
              std::span<const Rect> controls,
              bool fullscreen,
              Rect caption_strip = {});
  void ObserveFrameLoop(FrameLoopChanged callback) noexcept {
    frame_loop_changed_ = callback;
  }
  void ObservePresentation(SettingsChanged callback) noexcept {
    presentation_changed_ = callback;
  }
  [[nodiscard]] bool SetDragHandles(const std::array<Rect, 2>& bands,
                                    std::span<const Rect> controls);
  void ClearDragHandles() noexcept;
  [[nodiscard]] std::span<const Rect> DragHandleRegions(
      std::size_t index) const noexcept {
    return drag_handles_[index];
  }
  void TraceCaptionInput(InputTrace& trace) noexcept { trace_ = &trace; }
  void SetCaptionMutation(bool active) noexcept {
    caption_mutating_ = active;
    frame_change_traced_ = false;
  }
  [[nodiscard]] std::span<const Rect> DraggableRegions() const noexcept {
    return draggable_;
  }
  [[nodiscard]] Rect InsideResizeBorder(Rect client) const noexcept {
    return geometry_.resizable
               ? client.Inset(geometry_.resize_x, TopResizeInset(),
                              geometry_.resize_x, geometry_.resize_y)
               : client;
  }
  void SetJoinedCaption(bool joined) noexcept { joined_caption_ = joined; }
  void SetCaptionButtons(std::array<Rect, 2> buttons) noexcept {
    caption_buttons_ = buttons;
  }
  [[nodiscard]] bool InFrameLoop() const noexcept {
    return moving_ || system_menu_;
  }

 private:
  [[nodiscard]] Result<void> AttachChild(HWND child);
  void RefreshMetrics() noexcept;
  [[nodiscard]] Point ClientPoint(LPARAM point) const noexcept;
  [[nodiscard]] bool OverCaptionButtons(Point point) const noexcept;
  [[nodiscard]] float TopResizeInset() const noexcept;
  [[nodiscard]] FrameHit HitTest(LPARAM point) const noexcept;
  [[nodiscard]] LRESULT CaptionButtonHit(WPARAM wparam,
                                         LPARAM point) const noexcept;
  static LRESULT CALLBACK
      ParentProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR) noexcept;
  static LRESULT CALLBACK
      IslandProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR) noexcept;
  void OnFrameLoop(UINT message);
  HWND parent_ = nullptr;
  void* context_ = nullptr;
  SettingsChanged settings_ = nullptr;
  ActivationChanged activation_ = nullptr;
  POINT origin_{};
  float scale_ = 1;
  float visible_frame_border_ = 0;
  bool joined_caption_ = false;
  FrameGeometry geometry_;
  std::vector<Rect> drag_candidates_;
  DragRegions drag_regions_;
  std::span<const Rect> draggable_;
  struct IslandChild {
    HWND window;
    std::uint64_t last_hit = 0;
  };
  std::vector<IslandChild> children_;
  InputTrace* trace_ = nullptr;
  bool caption_mutating_ = false, frame_change_traced_ = false;
  std::array<Rect, 2> caption_buttons_{};
  DragRegions drag_handle_partition_;
  std::array<std::vector<Rect>, 2> drag_handles_;
  FrameLoopChanged frame_loop_changed_ = nullptr;
  SettingsChanged presentation_changed_ = nullptr;
  bool moving_ = false, system_menu_ = false;
  bool hosted_ = false;
};

}  // namespace kr::win
