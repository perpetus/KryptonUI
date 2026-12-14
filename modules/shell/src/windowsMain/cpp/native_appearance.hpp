#pragma once

#include <memory>

#include "krypton/ui/model/appearance_controls.hpp"
#include "xaml_factory.hpp"

namespace kr::win {
class NativeInput;
class NativeTypography;

// Retained chrome properties are reapplied at a preference change. Root
// registration also supplies the policy to islands created after that change.
class NativeAppearance {
 public:
  class Scope {
   public:
    explicit Scope(NativeAppearance* appearance) noexcept;
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

   private:
    NativeAppearance* previous_;
  };

  NativeAppearance(const NativeInput& input,
                   NativeTypography& typography) noexcept;
  ~NativeAppearance();
  NativeAppearance(const NativeAppearance&) = delete;
  NativeAppearance& operator=(const NativeAppearance&) = delete;
  void Apply(CornerStyle corners, std::uint32_t font_size);
  [[nodiscard]] static NativeAppearance* For(
      const xaml::FrameworkElement& element);
  [[nodiscard]] xaml::CornerRadius Corners(
      const xaml::FrameworkElement& element,
      xaml::CornerRadius radius);
  [[nodiscard]] double FontSize(const xaml::DependencyObject& element,
                                double size);
  [[nodiscard]] double Radius(double radius) const noexcept;
  void Resolved(const xaml::FrameworkElement& element,
                xaml::CornerRadius radius);
  [[nodiscard]] NativeTypography& Typography() const noexcept {
    return typography_;
  }
  static void RootAdded(HWND window,
                        const xaml::FrameworkElement& root) noexcept;

 private:
  struct State;
  const NativeInput& input_;
  NativeTypography& typography_;
  NativeAppearance* next_ = nullptr;
  std::unique_ptr<State> state_;
};

[[nodiscard]] xaml::CornerRadius ChromeCorners(
    const xaml::FrameworkElement& element,
    xaml::CornerRadius radius);
[[nodiscard]] double ChromeFontSize(const xaml::DependencyObject& element,
                                    double size);
[[nodiscard]] double ChromeRadius(const xaml::FrameworkElement& element,
                                  double radius);

template <typename Element>
void SetChromeCorners(const Element& element, xaml::CornerRadius base) {
  const auto corners = ChromeCorners(element, base);
  if (element.CornerRadius() != corners)
    element.CornerRadius(corners);
}

// Records a radius that the layout already resolved for the corner style, so
// a preference walk doesn't scale it a second time.
void NoteResolvedCorners(const xaml::FrameworkElement& element,
                         xaml::CornerRadius radius);
template <typename Element>
void SetResolvedCorners(const Element& element, xaml::CornerRadius radius) {
  NoteResolvedCorners(element, radius);
  if (element.CornerRadius() != radius)
    element.CornerRadius(radius);
}
template <typename Element>
void SetChromeFontSize(const Element& element, double base) {
  const auto size = ChromeFontSize(element, base);
  if (element.FontSize() != size)
    element.FontSize(size);
}
}  // namespace kr::win
