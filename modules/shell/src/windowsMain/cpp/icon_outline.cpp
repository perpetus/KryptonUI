#include "icon_outline.hpp"

#include <d2d1.h>
#include <windows.graphics.effects.interop.h>
#include <windows.graphics.interop.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/base.h>

#include <charconv>
#include <format>
#include <iterator>
#include <system_error>
#include <utility>

namespace kr::win {
namespace {
#if defined(____x_ABI_CWindows_CFoundation_CIClosable_FWD_DEFINED__) || \
    defined(MIDL_NS_PREFIX)
using GeometryInterop = ABI::Windows::Graphics::IGeometrySource2DInterop;
#else
using GeometryInterop = ::Windows::Graphics::IGeometrySource2DInterop;
#endif

struct IconGeometrySource
    : winrt::implements<IconGeometrySource,
                        winrt::Windows::Graphics::IGeometrySource2D,
                        GeometryInterop> {
  explicit IconGeometrySource(winrt::com_ptr<ID2D1Geometry> geometry)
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

class PathReader {
 public:
  explicit PathReader(std::string_view input) : input_(input) {}

  void Write(ID2D1GeometrySink& sink) {
    if (input_.size() < 3 || input_.front() != 'F')
      winrt::throw_hresult(E_INVALIDARG);
    sink.SetFillMode(input_[1] == '0' ? D2D1_FILL_MODE_ALTERNATE
                                      : D2D1_FILL_MODE_WINDING);
    input_.remove_prefix(2);
    while (SkipSpaces()) {
      const char command = input_.front();
      input_.remove_prefix(1);
      switch (command) {
        case 'M':
          EndFigure(D2D1_FIGURE_END_OPEN, sink);
          point_ = Point();
          sink.BeginFigure(point_, D2D1_FIGURE_BEGIN_FILLED);
          open_ = true;
          break;
        case 'L':
          Line(Point(), sink);
          break;
        case 'H':
          Line({Number(), point_.y}, sink);
          break;
        case 'V':
          Line({point_.x, Number()}, sink);
          break;
        case 'C': {
          const auto first = Point();
          Cubic(first, sink);
          break;
        }
        case 'S':
          Cubic(previous_ == 'C' || previous_ == 'S' ? Reflect() : point_,
                sink);
          break;
        case 'Q': {
          const auto first = Point();
          Quadratic(first, sink);
          break;
        }
        case 'T':
          Quadratic(previous_ == 'Q' || previous_ == 'T' ? Reflect() : point_,
                    sink);
          break;
        case 'A': {
          const float width = Number(), height = Number(), rotation = Number();
          const auto arc =
              Number() == 0 ? D2D1_ARC_SIZE_SMALL : D2D1_ARC_SIZE_LARGE;
          const auto sweep = Number() == 0
                                 ? D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE
                                 : D2D1_SWEEP_DIRECTION_CLOCKWISE;
          point_ = Point();
          if (width == 0 || height == 0)
            sink.AddLine(point_);
          else
            sink.AddArc({point_, {width, height}, rotation, sweep, arc});
          break;
        }
        case 'Z':
          EndFigure(D2D1_FIGURE_END_CLOSED, sink);
          break;
        default:
          winrt::throw_hresult(E_INVALIDARG);
      }
      previous_ = command;
    }
    EndFigure(D2D1_FIGURE_END_OPEN, sink);
  }

 private:
  bool SkipSpaces() {
    const auto first = input_.find_first_not_of(' ');
    input_.remove_prefix(first == std::string_view::npos ? input_.size()
                                                         : first);
    return !input_.empty();
  }

  float Number() {
    if (!SkipSpaces())
      winrt::throw_hresult(E_INVALIDARG);
    float value;
    const auto result =
        std::from_chars(input_.data(), input_.data() + input_.size(), value);
    if (result.ec != std::errc{})
      winrt::throw_hresult(E_INVALIDARG);
    input_.remove_prefix(result.ptr - input_.data());
    return value;
  }

  D2D1_POINT_2F Point() { return {Number(), Number()}; }
  D2D1_POINT_2F Reflect() const {
    return {2 * point_.x - control_.x, 2 * point_.y - control_.y};
  }
  void Line(D2D1_POINT_2F endpoint, ID2D1GeometrySink& sink) {
    point_ = endpoint;
    sink.AddLine(point_);
  }
  void Cubic(D2D1_POINT_2F first, ID2D1GeometrySink& sink) {
    control_ = Point();
    point_ = Point();
    sink.AddBezier({first, control_, point_});
  }
  void Quadratic(D2D1_POINT_2F first, ID2D1GeometrySink& sink) {
    control_ = first;
    point_ = Point();
    sink.AddQuadraticBezier({control_, point_});
  }
  void EndFigure(D2D1_FIGURE_END type, ID2D1GeometrySink& sink) {
    if (open_)
      sink.EndFigure(type);
    open_ = false;
  }

  std::string_view input_;
  D2D1_POINT_2F point_{}, control_{};
  char previous_ = '\0';
  bool open_ = false;
};

// C++/WinRT implementation types can't be final.
struct PathWriter : winrt::implements<PathWriter, ID2D1SimplifiedGeometrySink> {
  void STDMETHODCALLTYPE SetFillMode(D2D1_FILL_MODE mode) noexcept final {
    output[1] = mode == D2D1_FILL_MODE_WINDING ? L'1' : L'0';
  }
  void STDMETHODCALLTYPE SetSegmentFlags(D2D1_PATH_SEGMENT) noexcept final {}
  void STDMETHODCALLTYPE BeginFigure(D2D1_POINT_2F start,
                                     D2D1_FIGURE_BEGIN) noexcept final {
    Write(L" M {:.5f} {:.5f}", start.x, start.y);
  }
  void STDMETHODCALLTYPE AddLines(const D2D1_POINT_2F* points,
                                  UINT32 count) noexcept final {
    for (UINT32 i = 0; i < count; ++i)
      Write(L" L {:.5f} {:.5f}", points[i].x, points[i].y);
  }
  void STDMETHODCALLTYPE AddBeziers(const D2D1_BEZIER_SEGMENT* curves,
                                    UINT32 count) noexcept final {
    for (UINT32 i = 0; i < count; ++i) {
      const auto& c = curves[i];
      Write(L" C {:.5f} {:.5f} {:.5f} {:.5f} {:.5f} {:.5f}", c.point1.x,
            c.point1.y, c.point2.x, c.point2.y, c.point3.x, c.point3.y);
    }
  }
  void STDMETHODCALLTYPE EndFigure(D2D1_FIGURE_END type) noexcept final {
    if (type == D2D1_FIGURE_END_CLOSED)
      Write(L" Z");
  }
  HRESULT STDMETHODCALLTYPE Close() noexcept final { return error; }

  std::wstring output = L"F1";
  HRESULT error = S_OK;

 private:
  template <class... Args>
  void Write(std::wformat_string<Args...> pattern, Args&&... args) noexcept {
    if (FAILED(error))
      return;
    try {
      std::format_to(std::back_inserter(output), pattern,
                     std::forward<Args>(args)...);
    } catch (...) {
      error = winrt::to_hresult();
    }
  }
};

winrt::com_ptr<ID2D1PathGeometry> ReadPath(ID2D1Factory& factory,
                                           std::wstring_view text) {
  winrt::com_ptr<ID2D1PathGeometry> path;
  winrt::check_hresult(factory.CreatePathGeometry(path.put()));
  winrt::com_ptr<ID2D1GeometrySink> sink;
  winrt::check_hresult(path->Open(sink.put()));
  const auto input = winrt::to_string(winrt::hstring(text));
  PathReader(input).Write(*sink);
  winrt::check_hresult(sink->Close());
  return path;
}
}  // namespace

std::wstring WidenIconOutline(std::wstring_view data,
                              std::wstring_view fill,
                              float stroke) {
  winrt::com_ptr<ID2D1Factory> factory;
  winrt::check_hresult(
      D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.put()));
  D2D1_STROKE_STYLE_PROPERTIES style{D2D1_CAP_STYLE_ROUND,
                                     D2D1_CAP_STYLE_ROUND,
                                     D2D1_CAP_STYLE_ROUND,
                                     D2D1_LINE_JOIN_ROUND,
                                     1,
                                     D2D1_DASH_STYLE_SOLID,
                                     0};
  winrt::com_ptr<ID2D1StrokeStyle> pen;
  winrt::check_hresult(
      factory->CreateStrokeStyle(style, nullptr, 0, pen.put()));
  const auto outline = ReadPath(*factory, data);
  const auto result = winrt::make_self<PathWriter>();
  constexpr float kFlattenTolerance = 0.04f;
  if (fill.empty()) {
    winrt::check_hresult(outline->Widen(stroke, pen.get(), nullptr,
                                        kFlattenTolerance, result.get()));
  } else {
    winrt::com_ptr<ID2D1PathGeometry> widened;
    winrt::check_hresult(factory->CreatePathGeometry(widened.put()));
    winrt::com_ptr<ID2D1GeometrySink> sink;
    winrt::check_hresult(widened->Open(sink.put()));
    winrt::check_hresult(outline->Widen(stroke, pen.get(), nullptr,
                                        kFlattenTolerance, sink.get()));
    winrt::check_hresult(sink->Close());
    const auto detail = ReadPath(*factory, fill);
    winrt::check_hresult(
        widened->CombineWithGeometry(detail.get(), D2D1_COMBINE_MODE_UNION,
                                     nullptr, kFlattenTolerance, result.get()));
  }
  winrt::check_hresult(result->Close());
  return std::move(result->output);
}

winrt::Microsoft::UI::Composition::CompositionPath MakeIconCompositionPath(
    std::wstring_view data,
    float stroke) {
  std::wstring widened;
  if (stroke > 0) {
    widened = WidenIconOutline(data, {}, stroke);
    data = widened;
  }
  winrt::com_ptr<ID2D1Factory> factory;
  winrt::check_hresult(
      D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.put()));
  const auto geometry = ReadPath(*factory, data);
  return winrt::Microsoft::UI::Composition::CompositionPath(
      winrt::make<IconGeometrySource>(geometry.as<ID2D1Geometry>()));
}
}  // namespace kr::win
