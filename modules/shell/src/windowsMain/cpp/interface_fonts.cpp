#include "krypton/ui/platform/interface_fonts.hpp"

#include <dwrite.h>
#include <windows.h>
#include <winrt/base.h>

#include <algorithm>
#include <string_view>

namespace kr::platform {
namespace {
std::wstring Name(IDWriteLocalizedStrings& names, const wchar_t* locale) {
  BOOL found = FALSE;
  UINT32 index = 0;
  if (FAILED(names.FindLocaleName(locale, &index, &found)) || !found)
    index = 0;
  UINT32 length = 0;
  winrt::check_hresult(names.GetStringLength(index, &length));
  std::wstring name(length + 1, L'\0');
  winrt::check_hresult(names.GetString(index, name.data(), length + 1));
  name.resize(length);
  return name;
}

std::vector<InterfaceFont> Enumerate() {
  winrt::com_ptr<IDWriteFactory> factory;
  winrt::check_hresult(
      DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                          reinterpret_cast<IUnknown**>(factory.put())));
  winrt::com_ptr<IDWriteFontCollection> collection;
  winrt::check_hresult(
      factory->GetSystemFontCollection(collection.put(), TRUE));
  wchar_t locale[LOCALE_NAME_MAX_LENGTH]{};
  GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH);
  const auto count = collection->GetFontFamilyCount();
  std::vector<std::pair<std::wstring, std::wstring>> names;
  names.reserve(count);
  for (UINT32 index = 0; index < count; ++index) {
    winrt::com_ptr<IDWriteFontFamily> family;
    winrt::com_ptr<IDWriteFont> normal;
    winrt::com_ptr<IDWriteLocalizedStrings> localized;
    if (FAILED(collection->GetFontFamily(index, family.put())) ||
        FAILED(family->GetFirstMatchingFont(
            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, normal.put())) ||
        normal->IsSymbolFont() ||
        FAILED(family->GetFamilyNames(localized.put())))
      continue;
    names.emplace_back(Name(*localized.get(), L"en-us"),
                       Name(*localized.get(), locale));
  }
  std::ranges::sort(names, [&](const auto& a, const auto& b) {
    const int order =
        CompareStringEx(locale, NORM_IGNORECASE, a.second.c_str(), -1,
                        b.second.c_str(), -1, nullptr, nullptr, 0);
    return order == CSTR_LESS_THAN ||
           ((order == 0 || order == CSTR_EQUAL) && a.first < b.first);
  });
  std::vector<InterfaceFont> fonts;
  fonts.reserve(names.size());
  for (const auto& [family, label] : names)
    fonts.push_back({winrt::to_string(family), winrt::to_string(label)});
  return fonts;
}
}  // namespace

const std::vector<InterfaceFont>& InstalledInterfaceFonts() {
  static const auto fonts = [] {
    try {
      return Enumerate();
    } catch (const winrt::hresult_error&) {
      return std::vector<InterfaceFont>{};
    }
  }();
  return fonts;
}
}  // namespace kr::platform
