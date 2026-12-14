#pragma once

#include <windows.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "xaml_factory.hpp"

namespace winrt::Microsoft::UI::Xaml::Data {
struct Binding;
}

namespace kr::win {
class NativeInput;

struct FontChoice {
  std::string family;
  std::string label;
  std::wstring source;
  bool bundled = false;
};

[[nodiscard]] xaml::Media::FontFamily CachedInterfaceFont(
    std::wstring_view source);
[[nodiscard]] const xaml::Data::Binding& InterfaceFontBinding(
    InterfaceFontDefault defaults);
[[nodiscard]] const xaml::Data::Binding& InterfaceFontBinding(
    const xaml::FrameworkElement& element,
    InterfaceFontDefault defaults);
void PreparePopupTypography(const xaml::FrameworkElement& owner,
                            const xaml::FrameworkElement& content);
void ShowChromeFlyout(const controls::Primitives::FlyoutBase& flyout,
                      const xaml::FrameworkElement& owner);
void ShowChromeFlyout(const controls::Primitives::FlyoutBase& flyout,
                      const xaml::FrameworkElement& owner,
                      const controls::Primitives::FlyoutShowOptions& options);
void ClearInterfaceFontCache() noexcept;

// The catalog and file verification use the thread pool. The callback runs on
// the requesting dispatcher and its caller guards the lifetime of its panel.
void RequestFontChoices(
    winrt::Microsoft::UI::Dispatching::DispatcherQueue dispatcher,
    std::move_only_function<void(std::vector<FontChoice>)> ready);

class NativeTypography {
 public:
  explicit NativeTypography(const NativeInput& input) : input_(input) {}
  ~NativeTypography();
  void Update(std::optional<std::string_view> family);
  void Retry(std::string_view family);
  [[nodiscard]] const xaml::Data::Binding& Binding(
      InterfaceFontDefault defaults);
  void ApplyRoot(const xaml::FrameworkElement& root);

 private:
  void Request(bool retry);
  void Apply(const xaml::Media::FontFamily& font);
  void BindTree(const xaml::DependencyObject& node);
  void BindFamily(const xaml::FrameworkElement& element,
                  const xaml::DependencyProperty& property,
                  const xaml::Media::FontFamily& effective);
  static void OnRoot(HWND window, const xaml::FrameworkElement& root) noexcept;

  const NativeInput& input_;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>();
  std::string requested_;
  std::string retry_;
  xaml::Media::FontFamily font_{nullptr};
  controls::ContentControl binding_source_{nullptr};
  std::array<xaml::Data::Binding, 3> bindings_{nullptr, nullptr, nullptr};
  std::uint64_t generation_ = 0;
  bool pending_ = false;
};
}  // namespace kr::win
