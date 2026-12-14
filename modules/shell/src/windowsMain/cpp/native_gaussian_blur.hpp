#pragma once

#include <d2d1.h>
#include <d2d1effects.h>
#include <windows.graphics.effects.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Effects.h>

#include <string_view>
#include <utility>

namespace kr::win {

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

}  // namespace kr::win
