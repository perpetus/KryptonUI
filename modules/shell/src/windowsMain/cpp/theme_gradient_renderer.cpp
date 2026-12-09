#include "theme_gradient_renderer.hpp"

#include <robuffer.h>
#include <windows.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "krypton/ui/platform/platform.hpp"

namespace kr::win {
namespace {
namespace comp = winrt::Microsoft::UI::Composition;
namespace media = xaml::Media;
namespace streams = winrt::Windows::Storage::Streams;

struct Request {
  ThemeGradient gradient;
  Rect client, region;
  Point pixel_origin;
  float scale;
  std::uint64_t revision;
};

using Rgb = std::array<float, 3>;

Rgb Channels(Color color) noexcept {
  return {color.r() / 255.0f, color.g() / 255.0f, color.b() / 255.0f};
}

struct Layer {
  Rgb color;
  Point origin, axis;
  float start, fade;
  bool radial;
};

float Fraction(float value) noexcept {
  return value - std::floor(value);
}

std::uint32_t Bgra(Rgb color, float noise) noexcept {
  const auto quantize = [noise](float value) {
    return static_cast<std::uint32_t>(
        std::clamp(value + noise, 0.0f, 1.0f) * 255.0f + 0.5f);
  };
  // The gradient is opaque, so the premultiplied channels equal the RGB.
  return 0xff000000u | (quantize(color[0]) << 16) | (quantize(color[1]) << 8) |
         quantize(color[2]);
}

template <std::size_t Layers>
void DrawRow(BYTE* row,
             int width,
             int y,
             Point origin,
             const Request& request,
             Rgb base,
             const std::array<Layer, 3>& layers) noexcept {
  const auto pixel_y = static_cast<float>(y) + origin.y;
  const float dip_y = request.client.y + (pixel_y + 0.5f) / request.scale;
  const float noise_y = pixel_y * 0.00583715f;
  constexpr float amplitude =
      static_cast<float>(kTokens.workspace_gradient.dither_amplitude) / 255.0f;

  for (int x = 0; x < width; ++x) {
    const auto pixel_x = static_cast<float>(x) + origin.x;
    const float dip_x = request.client.x + (pixel_x + 0.5f) / request.scale;
    auto color = base;
    for (std::size_t i = 0; i < Layers; ++i) {
      const auto& layer = layers[i];
      const float dx = dip_x - layer.origin.x;
      const float dy = dip_y - layer.origin.y;
      const float at = layer.radial
                           ? std::sqrt(dx * dx + dy * dy) / layer.axis.x
                           : dx * layer.axis.x + dy * layer.axis.y;
      const float opacity =
          1 - std::clamp((at - layer.start) / layer.fade, 0.0f, 1.0f);
      for (std::size_t channel = 0; channel < color.size(); ++channel)
        color[channel] += (layer.color[channel] - color[channel]) * opacity;
    }

    // Interleaved gradient noise in shared window-relative physical pixels.
    const float dot = pixel_x * 0.06711056f + noise_y;
    const float dither =
        (Fraction(52.9829189f * Fraction(dot)) - 0.5f) * amplitude;
    const auto pixel = Bgra(color, dither);
    std::memcpy(row + x * sizeof(pixel), &pixel, sizeof(pixel));
  }
}

struct Frame {
  Request request;
  streams::IRandomAccessStream pixels{nullptr};
  Point origin{};
  int width = 0, height = 0;
};

// The physical pixels a frame covers. A pixel's colour depends only on the
// gradient, client and scale, so a request inside them can reuse the frame.
struct Coverage {
  ThemeGradient gradient;
  Rect client;
  float scale = 1;
  Point origin{};
  int width = 0, height = 0;

  [[nodiscard]] bool Contains(const Request& request) const noexcept {
    return request.scale == scale && request.client == client &&
           request.gradient == gradient && request.pixel_origin.x >= origin.x &&
           request.pixel_origin.y >= origin.y &&
           request.pixel_origin.x +
                   std::ceil(request.region.width * request.scale) <=
               origin.x + static_cast<float>(width) &&
           request.pixel_origin.y +
                   std::ceil(request.region.height * request.scale) <=
               origin.y + static_cast<float>(height);
  }
};

// The visible region plus overscan. Small resizes stay inside it without
// stretching the old bitmap. On thin bars the padding is proportional to the
// region, capped at 16 physical pixels.
Coverage FrameCoverage(const Request& request) noexcept {
  constexpr float kMaxDimension = 16384;
  const auto visible_width =
      static_cast<int>(std::ceil(request.region.width * request.scale));
  const auto visible_height =
      static_cast<int>(std::ceil(request.region.height * request.scale));
  const auto margin = [](int extent) {
    constexpr int kOverscan = 16;
    return std::max(0,
                    std::min({kOverscan, extent / 16,
                              (static_cast<int>(kMaxDimension) - extent) / 2}));
  };
  const int pad_x = margin(visible_width), pad_y = margin(visible_height);
  return {request.gradient,
          request.client,
          request.scale,
          {request.pixel_origin.x - static_cast<float>(pad_x),
           request.pixel_origin.y - static_cast<float>(pad_y)},
          visible_width + 2 * pad_x,
          visible_height + 2 * pad_y};
}

void CloseSurface(const media::LoadedImageSurface& surface) noexcept {
  try {
    if (surface)
      surface.Close();
  } catch (...) {
    // XAML may already be tearing down.
  }
}

winrt::fire_and_forget RetireSurface(comp::Compositor compositor,
                                     media::LoadedImageSurface surface) {
  try {
    // Wait for Composition to sever its reference to the previous pixels.
    co_await compositor.RequestCommitAsync();
  } catch (...) {
  }
  CloseSurface(surface);
}

struct UiState : std::enable_shared_from_this<UiState> {
  winrt::com_ptr<struct ThemeBrush> brush;
  std::move_only_function<void(const ThemeGradient*)> fallback;
  std::uint64_t revision = 0;
  Point displayed_origin{}, requested_origin{};
  float displayed_scale = 1, scale = 1;
  std::optional<Frame> queued;
  // What the displayed frame covers, and the newest raster still to arrive.
  std::optional<Coverage> shown, requested;
  media::LoadedImageSurface loading{nullptr};
  winrt::event_token loaded{};
  bool reported = false;

  ~UiState();
  void Queue(Frame frame) noexcept;
  void Start() noexcept;
  void Ready(const media::LoadedImageSurface& sender,
             const media::LoadedImageSourceLoadCompletedEventArgs& args,
             Frame frame) noexcept;
  void Fail(const ThemeGradient& gradient) noexcept;
};

struct ThemeBrush : media::XamlCompositionBrushBaseT<ThemeBrush> {
  explicit ThemeBrush(comp::Compositor value) : compositor(std::move(value)) {
    FallbackColor({0, 0, 0, 0});
  }
  ~ThemeBrush() { CloseSurface(current); }
  void OnConnected() noexcept {}
  void OnDisconnected() noexcept {}
  void Map(Point displayed,
           float displayed_scale,
           Point requested,
           float scale) {
    if (!surface)
      return;
    surface.Scale({1 / displayed_scale, 1 / displayed_scale});
    surface.Offset(
        displayed_scale == scale
            ? winrt::Windows::Foundation::Numerics::float2{(displayed.x -
                                                            requested.x) /
                                                               scale,
                                                           (displayed.y -
                                                            requested.y) /
                                                               scale}
            : winrt::Windows::Foundation::Numerics::float2{
                  displayed.x / displayed_scale - requested.x / scale,
                  displayed.y / displayed_scale - requested.y / scale});
  }
  void Set(const media::LoadedImageSurface& value,
           Point displayed,
           float displayed_scale,
           Point requested,
           float scale) {
    if (!surface && value) {
      surface = compositor.CreateSurfaceBrush();
      surface.Stretch(comp::CompositionStretch::None);
      surface.HorizontalAlignmentRatio(0);
      surface.VerticalAlignmentRatio(0);
      surface.BitmapInterpolationMode(
          comp::CompositionBitmapInterpolationMode::NearestNeighbor);
    }
    if (surface) {
      Map(displayed, displayed_scale, requested, scale);
      surface.Surface(value ? value.as<comp::ICompositionSurface>() : nullptr);
      CompositionBrush(value ? surface : nullptr);
      if (auto previous = std::exchange(current, value))
        RetireSurface(compositor, std::move(previous));
    }
  }

  comp::Compositor compositor{nullptr};
  comp::CompositionSurfaceBrush surface{nullptr};
  media::LoadedImageSurface current{nullptr};
};

UiState::~UiState() {
  try {
    if (loading && loaded)
      loading.LoadCompleted(loaded);
  } catch (...) {
    // XAML can already be shutting down.
  }
  CloseSurface(loading);
}

void UiState::Fail(const ThemeGradient& gradient) noexcept {
  shown.reset();
  requested.reset();
  try {
    if (!reported) {
      platform::WriteDefaultLog(LogLevel::kWarning,
                                "Smooth theme gradient could not be loaded");
      reported = true;
    }
    brush->Set(nullptr, {}, scale, {}, scale);
    fallback(&gradient);
  } catch (...) {
    // The underlying solid colour is still visible.
  }
}

void UiState::Queue(Frame frame) noexcept {
  if (frame.request.revision != revision)
    return;
  queued = std::move(frame);
  Start();
}

void UiState::Start() noexcept {
  if (loading || !queued)
    return;
  auto frame = std::exchange(queued, std::nullopt).value();
  if (frame.request.revision != revision)
    return;
  try {
    if (!frame.pixels) {
      Fail(frame.request.gradient);
      return;
    }
    // Without a desired maximum size, WinUI decodes the bitmap at its
    // original physical resolution. It owns the surface and device recovery.
    loading = media::LoadedImageSurface::StartLoadFromStream(frame.pixels);
    frame.pixels = nullptr;
    loaded = loading.LoadCompleted(
        [weak = weak_from_this(), frame = std::move(frame)](const auto& sender,
                                                            const auto& args) {
          if (const auto ui = weak.lock())
            ui->Ready(sender, args, frame);
        });
  } catch (...) {
    CloseSurface(std::exchange(loading, nullptr));
    Fail(frame.request.gradient);
  }
}

void UiState::Ready(const media::LoadedImageSurface& sender,
                    const media::LoadedImageSourceLoadCompletedEventArgs& args,
                    Frame frame) noexcept {
  if (loading != sender) {
    CloseSurface(sender);
    return;
  }
  loading = nullptr;
  bool displayed = false;
  try {
    sender.LoadCompleted(std::exchange(loaded, {}));
    if (frame.request.revision == revision) {
      const auto size = sender.DecodedPhysicalSize();
      if (args.Status() == media::LoadedImageSourceLoadStatus::Success &&
          size.Width == static_cast<float>(frame.width) &&
          size.Height == static_cast<float>(frame.height)) {
        displayed_origin = frame.origin;
        displayed_scale = frame.request.scale;
        brush->Set(sender, displayed_origin, displayed_scale, requested_origin,
                   scale);
        shown = FrameCoverage(frame.request);
        requested.reset();
        displayed = true;
        fallback(nullptr);
      } else {
        Fail(frame.request.gradient);
      }
    }
  } catch (...) {
    if (frame.request.revision == revision)
      Fail(frame.request.gradient);
  }
  if (!displayed)
    CloseSurface(sender);
  Start();
}

struct Scene {
  std::mutex mutex;
  std::optional<Request> pending;
  std::atomic<std::uint64_t> revision{0};
  std::atomic<bool> closed{false};
  std::weak_ptr<UiState> ui;
  winrt::Microsoft::UI::Dispatching::DispatcherQueue dispatcher{nullptr};
};

Frame Rasterize(const Scene& scene, const Request& request) {
  const float width = std::ceil(request.region.width * request.scale);
  const float height = std::ceil(request.region.height * request.scale);
  constexpr float kMaxDimension = 16384;
  if (!(width > 0 && height > 0 && width <= kMaxDimension &&
        height <= kMaxDimension && request.gradient.layer_count &&
        request.gradient.layer_count <= request.gradient.layers.size()))
    winrt::throw_hresult(E_INVALIDARG);
  const auto coverage = FrameCoverage(request);
  Frame frame{request, nullptr, coverage.origin, coverage.width,
              coverage.height};

  std::array<Layer, 3> layers{};
  for (std::size_t i = 0; i < request.gradient.layer_count; ++i) {
    const auto& layer = request.gradient.layers[i];
    auto& out = layers[i];
    out.color = Channels(layer.color);
    out.start = layer.start;
    out.fade = layer.end - layer.start;
    out.radial = layer.kind == ThemeGradientKind::kRadial;
    if (out.radial) {
      const auto circle = GradientCircle(layer, request.client);
      out.origin = circle.center;
      out.axis.x = circle.radius;
    } else {
      const auto line = GradientLine(layer, request.client);
      const float dx = line.end.x - line.start.x;
      const float dy = line.end.y - line.start.y;
      const float length_squared = dx * dx + dy * dy;
      out.origin = line.start;
      out.axis = {dx / length_squared, dy / length_squared};
    }
  }

  // Uncompressed, top-down BGRA. Rasterize directly into the memory stream's
  // staging buffer. WinUI opens it using its standard asynchronous decoder.
  constexpr UINT32 headers =
      sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
  const auto stride = static_cast<UINT32>(frame.width) * sizeof(std::uint32_t);
  const auto size = static_cast<UINT32>(headers + stride * frame.height);
  const streams::Buffer buffer(size);
  BYTE* data = nullptr;
  winrt::check_hresult(
      buffer.as<::Windows::Storage::Streams::IBufferByteAccess>()->Buffer(
          &data));
  const BITMAPFILEHEADER file{0x4d42, size, 0, 0, headers};
  BITMAPINFOHEADER info{};
  info.biSize = sizeof(info);
  info.biWidth = frame.width;
  info.biHeight = -frame.height;
  info.biPlanes = 1;
  info.biBitCount = 32;
  info.biCompression = BI_RGB;
  std::memcpy(data, &file, sizeof(file));
  std::memcpy(data + sizeof(file), &info, sizeof(info));

  using RasterRow = decltype(&DrawRow<1>);
  constexpr std::array<RasterRow, 3> draw{DrawRow<1>, DrawRow<2>, DrawRow<3>};
  const auto raster = draw[request.gradient.layer_count - 1];
  const auto base = Channels(request.gradient.base);
  for (int y = 0; y < frame.height; ++y) {
    if (scene.closed || scene.revision != request.revision)
      return frame;
    raster(data + headers + stride * y, frame.width, y, frame.origin, request,
           base, layers);
  }
  buffer.Length(size);
  const streams::InMemoryRandomAccessStream stream;
  winrt::check_bool(stream.WriteAsync(buffer).get() == size);
  stream.Seek(0);
  frame.pixels = stream;
  return frame;
}

class Worker {
 public:
  Worker() {
    work_ = CreateThreadpoolWork(
        [](PTP_CALLBACK_INSTANCE, void* context, PTP_WORK) noexcept {
          static_cast<Worker*>(context)->Run();
        },
        this, nullptr);
    winrt::check_pointer(work_);
  }

  ~Worker() {
    {
      std::lock_guard lock(mutex_);
      stopping_ = true;
    }
    WaitForThreadpoolWorkCallbacks(work_, TRUE);
    CloseThreadpoolWork(work_);
  }

  void Add(const std::shared_ptr<Scene>& scene) {
    std::lock_guard lock(mutex_);
    scenes_.push_back(scene);
  }

  void Wake() noexcept {
    std::lock_guard lock(mutex_);
    if (stopping_)
      return;
    ++serial_;
    if (!scheduled_) {
      scheduled_ = true;
      SubmitThreadpoolWork(work_);
    }
  }

 private:
  static void Process(const Scene& scene, const Request& request) noexcept {
    Frame frame{request};
    try {
      frame = Rasterize(scene, request);
    } catch (...) {
      // Report the failure on the owning dispatcher if still current.
    }
    try {
      if (!scene.closed && scene.revision == request.revision)
        (void)scene.dispatcher.TryEnqueue(
            [weak = scene.ui, frame = std::move(frame)]() mutable {
              if (const auto ui = weak.lock())
                ui->Queue(std::move(frame));
            });
    } catch (...) {
      // Dispatcher shutdown can race an in-flight draw.
    }
  }

  void Run() noexcept {
    bool apartment = false;
    try {
      winrt::init_apartment(winrt::apartment_type::multi_threaded);
      apartment = true;
    } catch (...) {
      // WinRT activation failures are handled by Process.
    }

    std::unique_lock lock(mutex_);
    while (!stopping_) {
      const auto serial = serial_;
      const auto count = scenes_.size();
      for (std::size_t i = 0; i < count && !stopping_; ++i) {
        const auto scene = scenes_[i];
        lock.unlock();
        std::optional<Request> request;
        {
          std::lock_guard scene_lock(scene->mutex);
          request = std::exchange(scene->pending, std::nullopt);
        }
        if (!scene->closed && request)
          Process(*scene, *request);
        lock.lock();
      }
      std::erase_if(scenes_,
                    [](const auto& scene) { return scene->closed.load(); });
      if (serial == serial_)
        break;
    }
    scheduled_ = false;
    lock.unlock();
    if (apartment)
      winrt::uninit_apartment();
  }

  std::mutex mutex_;
  std::vector<std::shared_ptr<Scene>> scenes_;
  std::uint64_t serial_ = 0;
  bool scheduled_ = false, stopping_ = false;
  PTP_WORK work_ = nullptr;
};

Worker*& GradientWorker() noexcept {
  // Terminal runtime shutdown owns the wait and dispatcher release.
  static Worker* worker = nullptr;
  return worker;
}

Worker& GetWorker() {
  auto& worker = GradientWorker();
  if (!worker)
    worker = new Worker;
  return *worker;
}
}  // namespace

struct ThemeGradientRenderer::Impl {
  std::shared_ptr<UiState> ui = std::make_shared<UiState>();
  std::shared_ptr<Scene> scene = std::make_shared<Scene>();
};

ThemeGradientRenderer::ThemeGradientRenderer(
    const xaml::FrameworkElement& element,
    std::move_only_function<void(const ThemeGradient*)> fallback)
    : impl_(std::make_unique<Impl>()) {
  const auto compositor =
      xaml::Hosting::ElementCompositionPreview::GetElementVisual(element)
          .Compositor();
  auto& scene = *impl_->scene;
  scene.dispatcher =
      winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
  winrt::check_bool(static_cast<bool>(scene.dispatcher));
  impl_->ui->brush = winrt::make_self<ThemeBrush>(compositor);
  impl_->ui->fallback = std::move(fallback);
  scene.ui = impl_->ui;
  GetWorker().Add(impl_->scene);
}

ThemeGradientRenderer::~ThemeGradientRenderer() {
  impl_->scene->closed = true;
  impl_->ui.reset();
  if (const auto& worker = GradientWorker())
    worker->Wake();
}

xaml::Media::Brush ThemeGradientRenderer::Brush() const {
  return impl_->ui->brush.as<xaml::Media::Brush>();
}

void ThemeGradientRenderer::Render(const ThemeGradient& gradient,
                                   Rect client,
                                   Rect region,
                                   Point pixel_origin,
                                   float scale) {
  auto& ui = *impl_->ui;
  auto& scene = *impl_->scene;
  Request request{gradient, client, region, pixel_origin, scale, ui.revision};
  ui.requested_origin = pixel_origin;
  ui.scale = request.scale;
  ui.brush->Map(ui.displayed_origin, ui.displayed_scale, ui.requested_origin,
                scale);
  if (ui.shown && ui.shown->Contains(request)) {
    // The displayed pixels already cover the region. Drop any raster in
    // flight: it was requested for other pixels and could be another
    // gradient.
    if (ui.requested) {
      ui.requested.reset();
      ui.queued.reset();
      std::lock_guard lock(scene.mutex);
      scene.revision = ++ui.revision;
      scene.pending.reset();
    }
    return;
  }
  // The raster in flight covers it; superseding it would starve the brush.
  if (ui.requested && ui.requested->Contains(request))
    return;
  // A region that changes inside an unchanged client is being dragged, as by
  // the sidebar splitter. Rasterize ahead of it horizontally, so the drag
  // reuses one frame instead of restarting a raster on every pointer move.
  // Not a visual metric: the brush clips the frame to the region.
  if (const auto& last = ui.requested ? ui.requested : ui.shown;
      last && last->scale == scale && last->client == client &&
      last->gradient == gradient) {
    constexpr float kDragLookahead = 128;
    const float reach = std::round(kDragLookahead * scale);
    const float right_edge =
        pixel_origin.x + std::ceil(region.width * request.scale);
    const float left = std::clamp(pixel_origin.x, 0.0f, reach);
    const float right =
        std::clamp(std::round(client.width * scale) - right_edge, 0.0f, reach);
    request.pixel_origin.x -= left;
    request.region.x -= left / scale;
    request.region.width += (left + right) / scale;
  }
  request.revision = ++ui.revision;
  ui.requested = FrameCoverage(request);
  {
    std::lock_guard lock(scene.mutex);
    scene.revision = request.revision;
    scene.pending = request;
  }
  GetWorker().Wake();
}

void ShutdownThemeGradientWorker() noexcept {
  delete std::exchange(GradientWorker(), nullptr);
}
}  // namespace kr::win
