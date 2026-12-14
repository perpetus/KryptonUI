#pragma once

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "krypton/ui/design/icon_roles.generated.hpp"
#include "xaml_factory.hpp"

namespace kr::design::icon_packs {
struct PackIcon;
}
namespace kr {
struct ThemeVm;
struct SeamlessToolbarPalette;
}  // namespace kr

namespace kr::win {
namespace media = xaml::Media;
namespace icon_composition = winrt::Microsoft::UI::Composition;
using design::icon_packs::IconRole;

// The generated pack shares path data and dimensions. Each XAML icon owns
// the geometry made from them.
class NativeMotion;
class IconView;
enum class IconArtwork { kSelectedPack, kFixedFluent };
enum class IconSurface : std::size_t { kChrome, kMenu, kToolbar, kCount };

// The chrome's current icon pack. Every IconView registers here, so a new
// pack reaches each one directly; nothing is rebuilt.
class IconSet {
 public:
  IconSet(const NativeMotion& motion, const Brushes& brushes)
      : motion_(motion), brushes_(brushes) {}
  IconSet(const IconSet&) = delete;
  IconSet& operator=(const IconSet&) = delete;

  // Swaps every icon; `animate` is false for the first render.
  void SetPack(IconPack pack, bool animate);
  void SetThemeAccent(const ThemeVm& theme);
  void SetToolbarAccent(Color background,
                        const SeamlessToolbarPalette* palette);
  [[nodiscard]] IconPack pack() const noexcept { return pack_; }
  [[nodiscard]] bool Animates() const noexcept;
  [[nodiscard]] controls::PathIcon Path(
      IconRole role,
      double size,
      bool mirror = false,
      IconSurface surface = IconSurface::kChrome);
  [[nodiscard]] controls::PathIcon PreviewPath(IconPack pack,
                                               IconRole role,
                                               double size);
  void SetPathRole(const controls::PathIcon& icon,
                   IconRole role,
                   double size,
                   bool mirror = false,
                   IconSurface surface = IconSurface::kChrome);
  void SetPathEnabled(const controls::PathIcon& icon, bool enabled);

 private:
  friend class IconView;
  struct NativePath {
    winrt::weak_ref<controls::PathIcon> icon;
    void* identity;
    IconRole role;
    double size;
    bool mirror;
    IconSurface surface;
    bool enabled = true;
    bool accent_current = false;
    const design::icon_packs::PackIcon* painted = nullptr;
    icon_composition::ShapeVisual accent{nullptr};
    icon_composition::CompositionSpriteShape accent_shape{nullptr};
  };
  void QueueRefresh();
  void Refresh();
  void PrunePaths();
  void PaintPath(const controls::PathIcon& icon,
                 NativePath& path,
                 IconPack pack,
                 bool accent = true);
  void PaintNativeAccent(const controls::PathIcon& icon,
                         NativePath& path,
                         bool changed);
  void SetAccentColor(IconSurface surface, Color color);
  [[nodiscard]] media::SolidColorBrush AccentBrush(IconSurface surface);
  [[nodiscard]] icon_composition::CompositionColorBrush AccentBrush(
      IconSurface surface,
      const icon_composition::Compositor& compositor);

  const NativeMotion& motion_;
  const Brushes& brushes_;
  IconPack pack_ = IconPack::kFluent;
  std::vector<IconView*> icons_;
  std::vector<NativePath> paths_;
  std::unordered_map<void*, std::size_t> path_indices_;
  std::array<std::array<std::wstring, design::icon_packs::kRoleCount>,
             design::icon_packs::kPackCount>
      outlines_;
  std::array<std::array<std::optional<icon_composition::CompositionPath>,
                        design::icon_packs::kRoleCount>,
             design::icon_packs::kPackCount>
      accent_paths_;
  static constexpr auto kSurfaces =
      static_cast<std::size_t>(IconSurface::kCount);
  struct CompositionInks {
    icon_composition::Compositor compositor{nullptr};
    std::array<icon_composition::CompositionColorBrush, kSurfaces> brushes{
        nullptr, nullptr, nullptr};
  };
  std::array<Color, kSurfaces> accents_{};
  std::array<media::SolidColorBrush, kSurfaces> accent_brushes_{
      nullptr, nullptr, nullptr};
  std::vector<CompositionInks> composition_inks_;
  Color theme_accent_, joined_background_;
  std::array<std::uint32_t, 3> joined_states_{};
  bool two_tone_ = false;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  std::size_t next_icon_ = 0, next_path_ = 0, paths_added_ = 0;
  bool refresh_queued_ = false, animate_ = false;
};

// One pack icon: a path in a Viewbox, stroked for outline packs and filled
// otherwise. A pack or role change crossfades with a short scale, on the
// compositor; the second layer is created on the first animated swap.
class IconView {
 public:
  IconView(IconSet& set,
           IconRole role,
           double size,
           const media::Brush& brush,
           IconArtwork artwork = IconArtwork::kSelectedPack);
  ~IconView();
  IconView(const IconView&) = delete;
  IconView& operator=(const IconView&) = delete;

  void SetRole(IconRole role);
  void SetBrush(const media::Brush& brush);
  void SetAccentSurface(IconSurface surface);
  void ObserveEnabled(const controls::Control& control);
  [[nodiscard]] IconRole role() const noexcept { return role_; }
  [[nodiscard]] const controls::Grid& Root() const noexcept { return root_; }

 private:
  friend class IconSet;
  struct Layer {
    controls::Viewbox box{nullptr};
    controls::Canvas canvas{nullptr};
    xaml::Shapes::Path path{nullptr};
    xaml::Shapes::Path fill{nullptr};
    xaml::Shapes::Path accent{nullptr};
    winrt::Microsoft::UI::Composition::ScalarKeyFrameAnimation fade{nullptr};
    winrt::Microsoft::UI::Composition::Vector3KeyFrameAnimation scale{nullptr};
    const design::icon_packs::PackIcon* icon = nullptr;
    bool accent_failed = false;
  };
  void Apply(bool animate);
  void Paint(Layer& layer, const design::icon_packs::PackIcon& icon);
  void PaintBrush(Layer& layer) const;
  void PaintAccent(Layer& layer);
  void Settle();
  Layer MakeLayer() const;

  IconSet& set_;
  IconRole role_;
  double size_;
  media::Brush brush_;
  IconArtwork artwork_;
  IconSurface accent_surface_ = IconSurface::kChrome;
  bool enabled_ = true;
  xaml::Controls::Control::IsEnabledChanged_revoker enabled_changed_;
  controls::Grid root_;
  std::array<Layer, 2> layers_;
  std::size_t front_ = 0;
};

// An icon button whose glyph follows the icon pack.
[[nodiscard]] std::unique_ptr<NativeButton> PackButton(
    IconSet& icons,
    const Brushes& brushes,
    IconRole role,
    std::wstring_view name,
    Task action,
    double size = kTokens.spacing.icon_size,
    IconArtwork artwork = IconArtwork::kSelectedPack);
}  // namespace kr::win
