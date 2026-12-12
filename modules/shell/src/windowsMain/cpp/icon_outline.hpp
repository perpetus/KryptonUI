#pragma once

#include <winrt/Microsoft.UI.Composition.h>

#include <string>
#include <string_view>

namespace kr::win {
// PathIcon accepts filled geometry only. Expand a normalized SVG stroke
// into a fill using the same round joins and caps as the chrome icon view.
[[nodiscard]] std::wstring WidenIconOutline(std::wstring_view data,
                                            std::wstring_view fill,
                                            float stroke);
[[nodiscard]] winrt::Microsoft::UI::Composition::CompositionPath
MakeIconCompositionPath(std::wstring_view data, float stroke);
}  // namespace kr::win
