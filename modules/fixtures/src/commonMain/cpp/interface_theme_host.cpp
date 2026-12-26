#include <cstdint>

#include "krypton/fixtures/mock_browser.hpp"

namespace kr::fixtures {
KrResult MockBrowser::StoreInterfaceTheme(const KrInterfaceTheme* theme) {
  if (!theme || !KR_HAS_FIELD(theme, KrInterfaceTheme, themes) ||
      (theme->themes.size && !theme->themes.data) ||
      theme->themes.size > KR_INTERFACE_THEMES_MAX_BYTES)
    return KR_ERR_INVALID_ARGUMENT;
  interface_look_ = theme->look;
  interface_themes_.assign(theme->themes.data ? theme->themes.data : "",
                           theme->themes.size);
  PushInterfaceTheme();
  return KR_OK;
}
void MockBrowser::PushInterfaceTheme() const {
  if (!attached_ || !KR_HAS_SLOT(&ui_, KrShellUI, set_interface_theme) ||
      !ui_.set_interface_theme)
    return;
  const KrInterfaceTheme value{
      sizeof(KrInterfaceTheme),
      interface_look_,
      0,
      {interface_themes_.data(), interface_themes_.size()}};
  (void)ui_.set_interface_theme(ui_.self, &value);
}
}  // namespace kr::fixtures
