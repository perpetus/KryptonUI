#pragma once

#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <functional>

#include "krypton/ui/design/tokens.hpp"
#include "krypton/ui/model/settings.hpp"

namespace kr::win {
[[nodiscard]] winrt::Microsoft::UI::Xaml::Media::SystemBackdrop
MakeMenuBackdrop(MenuMaterialKind selected, bool dark);
// Independent frosted surface: does not select or alter a menu material.
[[nodiscard]] winrt::Microsoft::UI::Xaml::Media::SystemBackdrop
MakeTabSwitcherBackdrop(bool dark);
// The docked Agent panel's acrylic, tinted from the agent tokens.
[[nodiscard]] winrt::Microsoft::UI::Xaml::Media::SystemBackdrop
MakeAgentBackdrop(bool dark);

struct RevealBackdrop {
  winrt::Microsoft::UI::Xaml::Media::SystemBackdrop surface{nullptr};
  std::move_only_function<void(bool, Color, Color)> update;
};

[[nodiscard]] RevealBackdrop MakeRevealBackdrop(WindowMaterialKind material,
                                                bool dark,
                                                Color tint,
                                                Color fallback) noexcept;

[[nodiscard]] inline MenuMaterialKind ResolveMenuMaterial(
    MenuMaterialKind selected) noexcept {
  if (selected != MenuMaterialKind::kDefault)
    return selected;
  const auto material = design::kTokens.menu.material;
  return material == "mica"           ? MenuMaterialKind::kMica
         : material == "acrylic"      ? MenuMaterialKind::kAcrylic
         : material == "acrylic-thin" ? MenuMaterialKind::kAcrylicThin
                                      : MenuMaterialKind::kSolid;
}

// Each popup retains its native backdrop. Its material stays active without
// activating the island; the workspace supplies the theme and WinUI owns
// accessibility and transparency policy.
class MenuMaterial {
 public:
  [[nodiscard]] winrt::Microsoft::UI::Xaml::Media::SystemBackdrop
  For(bool enabled, MenuMaterialKind selected, bool dark) {
    selected = ResolveMenuMaterial(selected);
    if (!enabled || selected == MenuMaterialKind::kSolid)
      return nullptr;
    if (selected_ != selected || dark_ != dark) {
      backdrop_ = nullptr;
      selected_ = selected;
      dark_ = dark;
    }
    if (!backdrop_)
      backdrop_ = MakeMenuBackdrop(selected, dark);
    return backdrop_;
  }

 private:
  bool dark_ = false;
  MenuMaterialKind selected_ = MenuMaterialKind::kDefault;
  winrt::Microsoft::UI::Xaml::Media::SystemBackdrop backdrop_{nullptr};
};
}  // namespace kr::win
