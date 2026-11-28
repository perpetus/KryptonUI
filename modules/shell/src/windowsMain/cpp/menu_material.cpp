#include "menu_material.hpp"

#include <winrt/Microsoft.UI.Composition.SystemBackdrops.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <vector>

#include "krypton/ui/platform/platform.hpp"

namespace kr::win {
namespace {
namespace composition = winrt::Microsoft::UI::Composition;
namespace backdrops = composition::SystemBackdrops;
namespace xaml = winrt::Microsoft::UI::Xaml;
namespace media = winrt::Microsoft::UI::Xaml::Media;
using Target = composition::ICompositionSupportsSystemBackdrop;

// Transient islands can remain input-inactive while their browser is active.
// Follow workspace theme and WinUI's live accessibility policy in a separate
// configuration, so island activation cannot put the material into its inactive
// fallback. This never changes native or XAML keyboard focus. Opacities for an
// independent frosted surface, and optional light and dark tints (packed ARGB;
// zero keeps the system tint).
struct Frost {
  float tint = 0, luminosity = 0;
  std::uint32_t light = 0, dark = 0;
};

winrt::Windows::UI::Color Unpack(std::uint32_t argb) noexcept {
  return {static_cast<std::uint8_t>(argb >> 24),
          static_cast<std::uint8_t>(argb >> 16),
          static_cast<std::uint8_t>(argb >> 8),
          static_cast<std::uint8_t>(argb)};
}

struct MenuBackdrop : media::SystemBackdropT<MenuBackdrop> {
  explicit MenuBackdrop(MenuMaterialKind selected,
                        bool dark,
                        std::optional<Frost> frost = std::nullopt)
      : selected(selected), dark(dark), frost(frost) {}

  struct Entry {
    Entry(const Target& target,
          const backdrops::SystemBackdropConfiguration& defaults,
          bool dark)
        : target(target),
          defaults(defaults),
          theme(dark ? backdrops::SystemBackdropTheme::Dark
                     : backdrops::SystemBackdropTheme::Light) {
      configuration.IsInputActive(true);
      Refresh();
    }
    ~Entry() { Close(); }
    Entry(const Entry&) = delete;
    Entry& operator=(const Entry&) = delete;

    void Connect(MenuMaterialKind selected, const std::optional<Frost>& value) {
      if (selected == MenuMaterialKind::kMica) {
        mica = backdrops::MicaController();
        mica.SetSystemBackdropConfiguration(configuration);
        mica.AddSystemBackdropTarget(target);
      } else {
        acrylic = backdrops::DesktopAcrylicController();
        acrylic.Kind(selected == MenuMaterialKind::kAcrylicThin
                         ? backdrops::DesktopAcrylicKind::Thin
                         : backdrops::DesktopAcrylicKind::Base);
        acrylic.SetSystemBackdropConfiguration(configuration);
        acrylic.AddSystemBackdropTarget(target);
        if (value) {
          acrylic.TintOpacity(value->tint);
          acrylic.LuminosityOpacity(value->luminosity);
        }
      }
      frost = value;
      Tint();
    }

    void Refresh() {
      configuration.Theme(theme);
      configuration.HighContrastBackgroundColor(
          defaults.HighContrastBackgroundColor());
      configuration.IsHighContrast(defaults.IsHighContrast());
      Tint();
    }

    void Tint() {
      if (!acrylic || !frost || !frost->light || !frost->dark)
        return;
      const auto color =
          Unpack(configuration.Theme() == backdrops::SystemBackdropTheme::Dark
                     ? frost->dark
                     : frost->light);
      acrylic.TintColor(color);
      acrylic.FallbackColor(color);
    }

    void Close() noexcept {
      if (mica) {
        try {
          mica.RemoveSystemBackdropTarget(target);
        } catch (...) {
          platform::WriteDefaultLog(LogLevel::kWarning,
                                    "Menu mica target could not detach");
        }
        try {
          mica.Close();
        } catch (...) {
          platform::WriteDefaultLog(LogLevel::kWarning,
                                    "Menu mica controller could not close");
        }
      }
      if (acrylic) {
        try {
          acrylic.RemoveSystemBackdropTarget(target);
        } catch (...) {
          platform::WriteDefaultLog(LogLevel::kWarning,
                                    "Menu acrylic target could not detach");
        }
        try {
          acrylic.Close();
        } catch (...) {
          platform::WriteDefaultLog(LogLevel::kWarning,
                                    "Menu acrylic controller could not close");
        }
      }
    }

    Target target{nullptr};
    backdrops::SystemBackdropConfiguration defaults{nullptr};
    backdrops::SystemBackdropConfiguration configuration;
    backdrops::SystemBackdropTheme theme;
    backdrops::MicaController mica{nullptr};
    backdrops::DesktopAcrylicController acrylic{nullptr};
    std::optional<Frost> frost;
  };

  void OnTargetConnected(const Target& target, const xaml::XamlRoot& root) {
    SystemBackdropT::OnTargetConnected(target, root);
    auto entry = std::make_unique<Entry>(
        target, GetDefaultSystemBackdropConfiguration(target, root), dark);
    entry->Connect(selected, frost);
    entries.push_back(std::move(entry));
  }

  void OnDefaultSystemBackdropConfigurationChanged(const Target& target,
                                                   const xaml::XamlRoot& root) {
    SystemBackdropT::OnDefaultSystemBackdropConfigurationChanged(target, root);
    // Copy theme/accessibility changes without forwarding the transient
    // island's inactive state to a visible menu's controller.
    for (const auto& entry : entries)
      if (entry->target == target) {
        entry->Refresh();
        break;
      }
  }

  void OnTargetDisconnected(const Target& target) {
    std::erase_if(entries,
                  [&](const auto& entry) { return entry->target == target; });
    SystemBackdropT::OnTargetDisconnected(target);
  }

  MenuMaterialKind selected;
  bool dark;
  std::optional<Frost> frost;
  std::vector<std::unique_ptr<Entry>> entries;
};
}  // namespace

winrt::Microsoft::UI::Xaml::Media::SystemBackdrop MakeMenuBackdrop(
    MenuMaterialKind selected,
    bool dark) {
  return winrt::make<MenuBackdrop>(selected, dark)
      .as<winrt::Microsoft::UI::Xaml::Media::SystemBackdrop>();
}
winrt::Microsoft::UI::Xaml::Media::SystemBackdrop MakeTabSwitcherBackdrop(
    bool dark) {
  if (!backdrops::DesktopAcrylicController::IsSupported())
    return nullptr;
  return winrt::make<MenuBackdrop>(
             MenuMaterialKind::kAcrylic, dark,
             Frost{design::kTokens.tab_switcher.tint_opacity,
                   design::kTokens.tab_switcher.luminosity_opacity})
      .as<winrt::Microsoft::UI::Xaml::Media::SystemBackdrop>();
}
winrt::Microsoft::UI::Xaml::Media::SystemBackdrop MakeAgentBackdrop(bool dark) {
  if (!backdrops::DesktopAcrylicController::IsSupported())
    return nullptr;
  const auto& agent = design::kTokens.agent;
  return winrt::make<MenuBackdrop>(
             MenuMaterialKind::kAcrylic, dark,
             Frost{agent.tint_opacity, agent.luminosity_opacity,
                   agent.light.tint, agent.dark.tint})
      .as<winrt::Microsoft::UI::Xaml::Media::SystemBackdrop>();
}
}  // namespace kr::win
