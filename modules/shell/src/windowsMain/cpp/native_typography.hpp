#pragma once

#include <windows.h>
#include <winrt/Microsoft.UI.Dispatching.h>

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

 private:
  void Request(bool retry);
  void Apply(const xaml::Media::FontFamily& font);
  void ApplyRoot(const xaml::FrameworkElement& root) const;
  static void OnRoot(HWND window, const xaml::FrameworkElement& root) noexcept;

  const NativeInput& input_;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>();
  std::string requested_;
  std::string retry_;
  xaml::Media::FontFamily font_{nullptr};
  std::uint64_t generation_ = 0;
  bool pending_ = false;
};
}  // namespace kr::win
