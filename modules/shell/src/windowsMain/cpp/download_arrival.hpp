#pragma once

#include "native_motion.hpp"
#include "transient_surface.hpp"

namespace kr::win {
class DownloadArrival {
 public:
  explicit DownloadArrival(HWND parent)
      : surface_(parent, TransientSurface::Input::kPassThrough) {}
  ~DownloadArrival();

  void Play(Rect client,
            Point from,
            Point to,
            float scale,
            xaml::ElementTheme theme,
            Brushes& brushes,
            const NativeMotion& motion,
            Color accent);
  void Stop() noexcept;

 private:
  void Ensure();

  TransientSurface surface_;
  MotionBatch batch_;
  controls::Border outer_{nullptr}, inner_{nullptr};
  controls::TextBlock arrow_{nullptr};
  winrt::Microsoft::UI::Composition::Visual visual_{nullptr};
};
}  // namespace kr::win
