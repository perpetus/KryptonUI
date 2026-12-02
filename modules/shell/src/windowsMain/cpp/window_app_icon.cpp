#include "window_app_icon.hpp"

#include <wincodec.h>
#include <winrt/Microsoft.UI.Interop.h>

#include <array>
#include <vector>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace kr::win {
namespace {
constexpr std::array<const wchar_t*, kBrowserIconCount> kResources{
    L"KR_BROWSER_ICON_DEFAULT",       L"KR_BROWSER_ICON_CLASSIC_BLUE",
    L"KR_BROWSER_ICON_BLACK_GOLD",    L"KR_BROWSER_ICON_IRIDESCENT_PEARL",
    L"KR_BROWSER_ICON_NEON_PURPLE",   L"KR_BROWSER_ICON_EMERALD_TEAL",
    L"KR_BROWSER_ICON_RUBY_RED",      L"KR_BROWSER_ICON_SUNSET_ORANGE",
    L"KR_BROWSER_ICON_ROSE_PINK",     L"KR_BROWSER_ICON_ICY_CHROME",
    L"KR_BROWSER_ICON_COSMIC_GALAXY",
};

struct DeleteBitmap {
  void operator()(HBITMAP bitmap) const noexcept { DeleteObject(bitmap); }
};
using Bitmap = std::unique_ptr<std::remove_pointer_t<HBITMAP>, DeleteBitmap>;

HICON DecodeIcon(BrowserIcon value, int width, int height) {
  const auto module = reinterpret_cast<HMODULE>(&__ImageBase);
  const auto resource =
      FindResourceW(module, BrowserIconResource(value), RT_RCDATA);
  if (!resource)
    return nullptr;
  const auto data = LoadResource(module, resource);
  const auto bytes = static_cast<BYTE*>(LockResource(data));
  const auto size = SizeofResource(module, resource);
  if (!bytes || !size)
    return nullptr;

  const auto factory =
      winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
  winrt::com_ptr<IWICStream> stream;
  winrt::check_hresult(factory->CreateStream(stream.put()));
  winrt::check_hresult(stream->InitializeFromMemory(bytes, size));
  winrt::com_ptr<IWICBitmapDecoder> decoder;
  winrt::check_hresult(factory->CreateDecoderFromStream(
      stream.get(), nullptr, WICDecodeMetadataCacheOnDemand, decoder.put()));
  winrt::com_ptr<IWICBitmapFrameDecode> frame;
  winrt::check_hresult(decoder->GetFrame(0, frame.put()));
  winrt::com_ptr<IWICFormatConverter> pixels;
  winrt::check_hresult(factory->CreateFormatConverter(pixels.put()));
  winrt::check_hresult(pixels->Initialize(
      frame.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
      nullptr, 0, WICBitmapPaletteTypeCustom));
  winrt::com_ptr<IWICBitmapScaler> scaler;
  winrt::check_hresult(factory->CreateBitmapScaler(scaler.put()));
  winrt::check_hresult(scaler->Initialize(
      pixels.get(), static_cast<UINT>(width), static_cast<UINT>(height),
      WICBitmapInterpolationModeFant));

  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(info.bmiHeader);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  void* bits = nullptr;
  const Bitmap color(
      CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0));
  const std::vector<BYTE> mask_bits(
      static_cast<std::size_t>((width + 15) / 16 * 2) *
      static_cast<std::size_t>(height));
  const Bitmap mask(CreateBitmap(width, height, 1, 1, mask_bits.data()));
  if (!color || !mask)
    return nullptr;
  const auto stride = static_cast<UINT>(width * 4);
  winrt::check_hresult(scaler->CopyPixels(nullptr, stride,
                                          stride * static_cast<UINT>(height),
                                          static_cast<BYTE*>(bits)));
  ICONINFO icon{TRUE, 0, 0, mask.get(), color.get()};
  return CreateIconIndirect(&icon);
}
}  // namespace

const wchar_t* BrowserIconResource(BrowserIcon icon) noexcept {
  const auto index = static_cast<std::size_t>(icon);
  return index < kResources.size() ? kResources[index] : kResources.front();
}

void WindowAppIcon::Update(
    const winrt::Microsoft::UI::Windowing::AppWindow& window,
    BrowserIcon value) noexcept try {
  if (value_ == value)
    return;
  const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(window.Id());
  const auto dpi = GetDpiForWindow(hwnd);
  if (!dpi)
    return;
  const auto width = GetSystemMetricsForDpi(SM_CXICON, dpi);
  const auto height = GetSystemMetricsForDpi(SM_CYICON, dpi);
  if (width <= 0 || height <= 0)
    return;
  decltype(icon_) icon{DecodeIcon(value, width, height)};
  if (!icon)
    return;
  window.SetIcon(winrt::Microsoft::UI::GetIconIdFromIcon(icon.get()));
  icon_ = std::move(icon);
  value_ = value;
} catch (...) {
  // Preserve the existing icon if optional artwork could not be decoded.
}
}  // namespace kr::win
