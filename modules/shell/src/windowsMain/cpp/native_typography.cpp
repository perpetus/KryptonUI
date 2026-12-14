#include "native_typography.hpp"

#include <bcrypt.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <mutex>
#include <unordered_map>

#include "krypton/ui/design/interface_fonts.generated.hpp"
#include "krypton/ui/platform/interface_fonts.hpp"
#include "native_appearance.hpp"
#include "native_input.hpp"
#include "winui_runtime.hpp"

namespace kr::win {
namespace {
namespace dispatching = winrt::Microsoft::UI::Dispatching;
using design::kBundledFonts;

struct InterfaceFontCache {
  xaml::Data::Binding chrome{nullptr}, settings{nullptr}, system{nullptr};
  std::unordered_map<std::wstring, xaml::Media::FontFamily> fonts;
};
constinit InterfaceFontCache* font_cache = nullptr;

InterfaceFontCache& FontCache() {
  // Only the runtime's UI thread uses this cache. Its references are released
  // before XAML shutdown, never by the CRT during DLL detach.
  if (!font_cache)
    font_cache = new InterfaceFontCache;
  return *font_cache;
}

struct BundledSource {
  bool attempted = false;
  std::wstring value;
};

std::wstring FontUri(const std::filesystem::path& path,
                     std::string_view family) {
  // The desktop XAML resource provider resolves the Files subtree against
  // the executable. Derive a resource URI from the absolute DLL-relative
  // path that was verified, never from the working directory.
  std::wstring executable(32768, L'\0');
  const auto size = GetModuleFileNameW(nullptr, executable.data(),
                                       static_cast<DWORD>(executable.size()));
  if (!size || size >= executable.size())
    return {};
  executable.resize(size);
  const auto relative =
      path.lexically_relative(std::filesystem::path(executable).parent_path());
  if (relative.empty() || relative.is_absolute() || *relative.begin() == L"..")
    return {};
  constexpr std::string_view digits = "0123456789ABCDEF";
  const auto path_utf8 = relative.generic_u8string();
  std::string uri = "ms-appx:///";
  for (const auto byte : path_utf8) {
    const auto c = static_cast<unsigned char>(byte);
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
        c == '~' || c == '/') {
      uri += static_cast<char>(c);
    } else {
      uri += '%';
      uri += digits[c >> 4];
      uri += digits[c & 15];
    }
  }
  uri += '#';
  uri += family;
  return std::wstring(winrt::to_hstring(uri));
}

std::wstring CheckBundle(const design::BundledFont& font) {
  const auto path = windows::RuntimeDirectory() / font.path;
  auto uri = FontUri(path, font.family);
  if (uri.empty())
    return {};
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if (!file || file.tellg() != static_cast<std::streamoff>(font.bytes))
    return {};
  std::vector<unsigned char> data(font.bytes);
  file.seekg(0);
  if (!file.read(reinterpret_cast<char*>(data.data()),
                 static_cast<std::streamsize>(data.size())))
    return {};
  std::array<unsigned char, 32> digest{};
  if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, data.data(),
                 static_cast<ULONG>(data.size()), digest.data(),
                 static_cast<ULONG>(digest.size())) < 0)
    return {};
  constexpr std::string_view digits = "0123456789abcdef";
  for (std::size_t index = 0; index < digest.size(); ++index) {
    if (font.sha256[index * 2] != digits[digest[index] >> 4] ||
        font.sha256[index * 2 + 1] != digits[digest[index] & 15])
      return {};
  }
  return uri;
}

std::wstring PreparedBundle(std::size_t index, bool retry = false) {
  static std::mutex mutex;
  static std::array<BundledSource, std::size(kBundledFonts)> sources;
  const std::scoped_lock lock(mutex);
  auto& cached = sources[index];
  if (!cached.attempted || (retry && cached.value.empty())) {
    cached.attempted = true;
    cached.value = CheckBundle(kBundledFonts[index]);
  }
  return cached.value;
}

bool SameFamily(std::string_view left, std::string_view right) {
  const auto a = winrt::to_hstring(left);
  const auto b = winrt::to_hstring(right);
  return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(),
                              static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

std::optional<std::size_t> Bundle(std::string_view family) {
  for (std::size_t index = 0; index < std::size(kBundledFonts); ++index) {
    const auto& font = kBundledFonts[index];
    if (SameFamily(font.name, family) || SameFamily(font.family, family))
      return index;
  }
  return std::nullopt;
}

std::wstring FontSource(std::string_view family, bool retry) {
  if (const auto index = Bundle(family))
    return PreparedBundle(*index, retry);
  const auto& installed = platform::InstalledInterfaceFonts();
  const auto found =
      std::ranges::find(installed, family, &platform::InterfaceFont::family);
  if (found == installed.end())
    return {};
  return std::wstring(winrt::to_hstring(found->family));
}

winrt::fire_and_forget RequestSource(
    dispatching::DispatcherQueue dispatcher,
    std::string family,
    bool retry,
    std::move_only_function<void(std::wstring)> ready) {
  co_await winrt::resume_background();
  std::wstring source;
  try {
    source = FontSource(family, retry);
  } catch (...) {
    // A missing or inaccessible font leaves the profile on its default fonts.
  }
  dispatcher.TryEnqueue(
      [ready = std::move(ready), source = std::move(source)]() mutable {
        ready(std::move(source));
      });
}

// XAML roots can be created while a menu or tool window opens. Only shells
// using a custom font participate in the root registration callback.
thread_local std::vector<NativeTypography*> active;

// Boxed per use: a WinRT key must not have static storage duration.
winrt::Windows::Foundation::IInspectable ThemeFontKey() {
  return winrt::box_value(L"ContentControlThemeFontFamily");
}

// Families that carry glyphs rather than interface text keep their own font.
bool KeepsOwnFamily(const xaml::Media::FontFamily& family) {
  if (!family)
    return false;
  const std::wstring_view source = family.Source();
  const auto has = [source](std::wstring_view name) {
    return source.find(name) != std::wstring_view::npos;
  };
  return has(L"Segoe Fluent Icons") || has(L"Segoe MDL2 Assets") ||
         has(L"Symbol") || has(L"Emoji") || has(L"Consolas") ||
         has(L"Cascadia");
}

// Framework controls resolve ContentControlThemeFontFamily once, when their
// style applies. Popups and tooltips that are not under a registered root
// fall back to the application dictionary, so it carries the newest font.
void UpdateApplicationFont(const xaml::Media::FontFamily& font) {
  const auto application = xaml::Application::Current();
  if (!application)
    return;
  const auto resources = application.Resources();
  const auto key = ThemeFontKey();
  if (font) {
    if (!resources.HasKey(key) || resources.Lookup(key) != font)
      resources.Insert(key, font);
  } else if (resources.HasKey(key)) {
    resources.Remove(key);
  }
}
}  // namespace

xaml::Media::FontFamily CachedInterfaceFont(std::wstring_view source) {
  if (source.empty())
    return nullptr;
  auto& fonts = FontCache().fonts;
  std::wstring key(source);
  if (const auto found = fonts.find(key); found != fonts.end())
    return found->second;
  auto font = xaml::Media::FontFamily(winrt::hstring(source));
  return fonts.emplace(std::move(key), font).first->second;
}

const xaml::Data::Binding& InterfaceFontBinding(InterfaceFontDefault defaults) {
  auto& cache = FontCache();
  const auto binding = [](winrt::hstring family) {
    xaml::Data::Binding value;
    const xaml::Media::FontFamily fallback(family);
    value.FallbackValue(fallback);
    value.TargetNullValue(fallback);
    return value;
  };
  switch (defaults) {
    case InterfaceFontDefault::kSettings:
      if (!cache.settings)
        cache.settings =
            binding(winrt::to_hstring(kTokens.settings.font_family));
      return cache.settings;
    case InterfaceFontDefault::kSystem:
      if (!cache.system)
        cache.system = binding(L"XamlAutoFontFamily");
      return cache.system;
    case InterfaceFontDefault::kChrome:
      break;
  }
  if (!cache.chrome)
    cache.chrome = binding(winrt::to_hstring(kTokens.type.family));
  return cache.chrome;
}

const xaml::Data::Binding& InterfaceFontBinding(
    const xaml::FrameworkElement& element,
    InterfaceFontDefault defaults) {
  if (auto* appearance = NativeAppearance::For(element))
    return appearance->Typography().Binding(defaults);
  return InterfaceFontBinding(defaults);
}

const xaml::Data::Binding& NativeTypography::Binding(
    InterfaceFontDefault defaults) {
  const std::size_t index = defaults == InterfaceFontDefault::kChrome     ? 0
                            : defaults == InterfaceFontDefault::kSettings ? 1
                                                                          : 2;
  auto& binding = bindings_[index];
  if (!binding) {
    if (!binding_source_) {
      binding_source_ = controls::ContentControl();
      binding_source_.Content(font_);
    }
    binding = xaml::Data::Binding();
    binding.Source(binding_source_);
    binding.Path(xaml::PropertyPath(L"Content"));
    const auto& initial = InterfaceFontBinding(defaults);
    binding.FallbackValue(initial.FallbackValue());
    binding.TargetNullValue(initial.TargetNullValue());
  }
  return binding;
}

void PreparePopupTypography(const xaml::FrameworkElement& owner,
                            const xaml::FrameworkElement& content) {
  if (content)
    if (auto* appearance = NativeAppearance::For(owner))
      appearance->Typography().ApplyRoot(content);
}

namespace {
void PrepareMenuItems(const winrt::Windows::Foundation::Collections::IVector<
                      controls::MenuFlyoutItemBase>& items) {
  for (const auto& item : items) {
    BindInterfaceFont(item, InterfaceFontDefault::kSystem);
    if (const auto submenu = item.try_as<controls::MenuFlyoutSubItem>())
      PrepareMenuItems(submenu.Items());
  }
}

void PrepareFlyout(const controls::Primitives::FlyoutBase& flyout,
                   const xaml::FrameworkElement& owner) {
  const NativeAppearance::Scope scope(NativeAppearance::For(owner));
  if (const auto content = flyout.try_as<controls::Flyout>()) {
    PreparePopupTypography(owner,
                           content.Content().try_as<xaml::FrameworkElement>());
  } else if (const auto menu = flyout.try_as<controls::MenuFlyout>()) {
    PrepareMenuItems(menu.Items());
  }
}
}  // namespace

void ShowChromeFlyout(const controls::Primitives::FlyoutBase& flyout,
                      const xaml::FrameworkElement& owner) {
  PrepareFlyout(flyout, owner);
  flyout.ShowAt(owner);
}

void ShowChromeFlyout(const controls::Primitives::FlyoutBase& flyout,
                      const xaml::FrameworkElement& owner,
                      const controls::Primitives::FlyoutShowOptions& options) {
  PrepareFlyout(flyout, owner);
  flyout.ShowAt(owner, options);
}

void ClearInterfaceFontCache() noexcept {
  if (!font_cache)
    return;
  font_cache->chrome = nullptr;
  font_cache->settings = nullptr;
  font_cache->system = nullptr;
  font_cache->fonts.clear();
}

winrt::fire_and_forget LoadFontChoices(
    dispatching::DispatcherQueue dispatcher,
    std::move_only_function<void(std::vector<FontChoice>)> ready) {
  co_await winrt::resume_background();
  std::vector<FontChoice> choices;
  try {
    for (std::size_t index = 0; index < std::size(kBundledFonts); ++index) {
      const auto& entry = kBundledFonts[index];
      choices.push_back({std::string(entry.name), std::string(entry.name),
                         PreparedBundle(index), true});
    }
    for (const auto& font : platform::InstalledInterfaceFonts()) {
      if (!Bundle(font.family))
        choices.push_back({font.family, font.label,
                           std::wstring(winrt::to_hstring(font.family))});
    }
  } catch (...) {
    // The panel can still offer Default if the catalog is unavailable.
  }
  dispatcher.TryEnqueue(
      [ready = std::move(ready), choices = std::move(choices)]() mutable {
        ready(std::move(choices));
      });
}

void RequestFontChoices(
    dispatching::DispatcherQueue dispatcher,
    std::move_only_function<void(std::vector<FontChoice>)> ready) {
  LoadFontChoices(std::move(dispatcher), std::move(ready));
}

NativeTypography::~NativeTypography() {
  lifetime_.reset();
  std::erase(active, this);
  if (active.empty())
    NativeInputTarget::SetRootTypography(nullptr);
}

void NativeTypography::Update(std::optional<std::string_view> family) {
  const auto name = family.value_or(std::string_view{});
  if (requested_ == name)
    return;
  requested_ = name;
  const bool retry = !retry_.empty() && retry_ == requested_;
  retry_.clear();
  ++generation_;
  pending_ = false;
  if (requested_.empty()) {
    Apply(nullptr);
    return;
  }
  Request(retry);
}

void NativeTypography::Retry(std::string_view family) {
  if (requested_ != family) {
    retry_ = family;
  } else if (!font_ && !pending_ && !family.empty()) {
    Request(true);
  }
}

void NativeTypography::Request(bool retry) {
  pending_ = true;
  RequestSource(dispatching::DispatcherQueue::GetForCurrentThread(), requested_,
                retry,
                [this, weak = std::weak_ptr(lifetime_),
                 generation = generation_](std::wstring source) {
                  if (weak.expired() || generation_ != generation)
                    return;
                  pending_ = false;
                  try {
                    Apply(CachedInterfaceFont(source));
                  } catch (const winrt::hresult_error&) {
                    Apply(nullptr);
                  }
                });
}

void NativeTypography::Apply(const xaml::Media::FontFamily& font) {
  if (font_ == font)
    return;
  const bool was_active = static_cast<bool>(font_);
  font_ = font;
  if (binding_source_)
    binding_source_.Content(font_);
  if (font_ && !was_active) {
    active.push_back(this);
    NativeInputTarget::SetRootTypography(&OnRoot);
  } else if (!font_) {
    std::erase(active, this);
    if (active.empty())
      NativeInputTarget::SetRootTypography(nullptr);
  }
  NativeTypography* newest = nullptr;
  for (auto* state : active)
    if (state->font_)
      newest = state;
  UpdateApplicationFont(newest ? newest->font_ : nullptr);
  for (const auto& target : NativeInputTarget::Roots()) {
    if (input_.Owns(target.window))
      ApplyRoot(target.element);
  }
}

void NativeTypography::ApplyRoot(const xaml::FrameworkElement& root) {
  const auto key = ThemeFontKey();
  if (font_) {
    if (!root.Resources().HasKey(key) || root.Resources().Lookup(key) != font_)
      root.Resources().Insert(key, font_);
  } else if (root.Resources().HasKey(key))
    root.Resources().Remove(key);
  const auto local =
      root.ReadLocalValue(xaml::FrameworkElement::DataContextProperty());
  if ((font_ && local == xaml::DependencyProperty::UnsetValue()) ||
      local.try_as<xaml::Media::FontFamily>()) {
    if (root.DataContext() != font_)
      root.DataContext(font_);
  }
  // Text built before the font arrived, under another DataContext or by a
  // framework template keeps the family it resolved then. One walk per root
  // registration or font change points it at this shell's font source.
  // Open popups sit outside the root's visual tree.
  if (!font_)
    return;
  BindTree(root);
  if (const auto xaml_root = root.XamlRoot())
    for (const auto& popup :
         xaml::Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(xaml_root))
      BindTree(popup);
}

void NativeTypography::BindTree(const xaml::DependencyObject& node) {
  if (const auto element = node.try_as<xaml::FrameworkElement>()) {
    if (const auto control = element.try_as<controls::Control>())
      BindFamily(element, controls::Control::FontFamilyProperty(),
                 control.FontFamily());
    else if (const auto text = element.try_as<controls::TextBlock>())
      BindFamily(element, controls::TextBlock::FontFamilyProperty(),
                 text.FontFamily());
    else if (const auto rich = element.try_as<controls::RichTextBlock>())
      BindFamily(element, controls::RichTextBlock::FontFamilyProperty(),
                 rich.FontFamily());
  }
  // A retained popup's content stays out of the visual tree while it is
  // closed, and keeps the family it resolved when it was built.
  if (const auto popup = node.try_as<controls::Primitives::Popup>()) {
    if (const auto child = popup.Child())
      BindTree(child);
    return;
  }
  const auto count = xaml::Media::VisualTreeHelper::GetChildrenCount(node);
  for (int i = 0; i < count; ++i)
    BindTree(xaml::Media::VisualTreeHelper::GetChild(node, i));
}

void NativeTypography::BindFamily(const xaml::FrameworkElement& element,
                                  const xaml::DependencyProperty& property,
                                  const xaml::Media::FontFamily& effective) {
  auto defaults = InterfaceFontDefault::kSystem;
  if (const auto expression = element.GetBindingExpression(property)) {
    const auto binding = expression.ParentBinding();
    for (const auto& own : bindings_)
      if (own && binding == own)
        return;
    // Bindings made before this element joined a shell resolve through the
    // DataContext and lose the font under a nested DataContext.
    const auto& cache = FontCache();
    if (binding == cache.chrome)
      defaults = InterfaceFontDefault::kChrome;
    else if (binding == cache.settings)
      defaults = InterfaceFontDefault::kSettings;
    else if (binding != cache.system)
      return;  // A deliberate binding, such as a font preview.
  } else if (KeepsOwnFamily(effective)) {
    return;
  } else if (const auto local = element.ReadLocalValue(property)
                                    .try_as<xaml::Media::FontFamily>()) {
    const std::wstring_view source = local.Source();
    if (source == winrt::to_hstring(kTokens.type.family))
      defaults = InterfaceFontDefault::kChrome;
    else if (source == winrt::to_hstring(kTokens.settings.font_family))
      defaults = InterfaceFontDefault::kSettings;
  }
  element.SetBinding(property, Binding(defaults));
}

void NativeTypography::OnRoot(HWND window,
                              const xaml::FrameworkElement& root) noexcept {
  try {
    for (auto* state : active) {
      if (state->input_.Owns(window)) {
        state->ApplyRoot(root);
        return;
      }
    }
  } catch (const winrt::hresult_error&) {
    // Typography must never prevent a native root from registering.
  }
}
}  // namespace kr::win
