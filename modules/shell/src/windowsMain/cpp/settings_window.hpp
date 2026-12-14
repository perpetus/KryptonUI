#pragma once

#include <windows.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <optional>

#include "island_hide.hpp"
#include "native_input.hpp"
#include "settings_agent.hpp"
#include "settings_appearance.hpp"
#include "settings_browser.hpp"
#include "settings_browser_icons.hpp"
#include "settings_privacy.hpp"
#include "settings_shortcuts.hpp"
#include "settings_style.hpp"
#include "theme_backdrop.hpp"
#include "window_app_icon.hpp"

namespace kr::win {
class SettingsContainers;
class SettingsWindow {
 public:
  SettingsWindow(HWND owner, ViewContext& context);
  ~SettingsWindow();
  SettingsWindow(const SettingsWindow&) = delete;
  SettingsWindow& operator=(const SettingsWindow&) = delete;
  void Render(const ShellViewModel& vm);
  void OnPointerPress(HWND target);
  [[nodiscard]] bool Owns(HWND target) const noexcept {
    return input_target_.Owns(target);
  }
  [[nodiscard]] bool OwnsInput() const noexcept {
    return visible_ || hide_.IsPending();
  }

 private:
  void Build();
  void Dismiss();
  void Hide();
  void Search();
  void SelectNavigationItem(const foundation::IInspectable& item);
  void SavePosition();
  void Backdrop();
  void Position();
  [[nodiscard]] bool DialogOpen() const;
  SettingsStyle style_;
  ThemeBackdrop backdrop_;
  ThemeVm theme_;
  std::optional<WorkspaceTheme> workspace_theme_;
  controls::AutoSuggestBox search_{nullptr};
  controls::TextBlock description_{nullptr}, empty_{nullptr};
  controls::InfoBar error_{nullptr};
  media::SolidColorBrush content_background_{nullptr}, accent_{nullptr},
      accent_text_{nullptr};
  std::unique_ptr<BrowserSettingsPanel> browser_;
  std::unique_ptr<LocalModelsPanel> local_models_;
  struct SearchEntry {
    SettingsEntry entry;
    std::string label, description;
  };
  std::vector<SearchEntry> search_entries_, results_;
  foundation::Collections::IObservableVector<foundation::IInspectable>
      suggestions_{nullptr};
  winrt::hstring no_results_;
  std::optional<UiText> focus_target_;
  static constexpr auto kSectionSlots =
      std::to_underlying(SettingsSection::kContainers) + 1;
  std::array<double, kSectionSlots> offsets_{};
  std::array<winrt::weak_ref<xaml::UIElement>, kSectionSlots> focus_{};
  controls::AutoSuggestBox::TextChanged_revoker searched_;
  controls::AutoSuggestBox::QuerySubmitted_revoker submitted_;
  xaml::FrameworkElement::SizeChanged_revoker resized_;
  HWND owner_;
  HWND native_ = nullptr;
  NativeInputTarget input_target_;
  IslandHide hide_;
  ViewContext& context_;
  ContentFade fade_;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  xaml::Window window_{nullptr};
  winrt::Microsoft::UI::Windowing::AppWindow app_window_{nullptr};
  WindowAppIcon app_icon_;
  controls::NavigationView navigation_{nullptr};
  controls::Grid root_{nullptr}, title_bar_{nullptr};
  controls::ScrollViewer scroll_{nullptr};
  controls::StackPanel content_{nullptr};
  controls::HyperlinkButton appearance_motion_link_{nullptr};
  controls::Button::Click_revoker appearance_motion_link_clicked_;
  void RenderAppearanceMotionLink(const ShellViewModel::SettingsVm& vm,
                                  UiTextView text);
  controls::TextBlock title_{nullptr};
  void RenderLinks(const ShellViewModel::SettingsVm& vm,
                   const UiTextView& text,
                   bool refresh);
  struct LinkRow {
    controls::TextBlock label{nullptr};
    controls::ToggleSwitch toggle{nullptr};
    controls::ToggleSwitch::Toggled_revoker changed;
  };
  controls::StackPanel links_{nullptr};
  std::array<LinkRow, 4> link_rows_;
  std::array<controls::TextBlock, 2> link_headings_{nullptr, nullptr};
  controls::TextBlock link_note_{nullptr};
  std::unique_ptr<AppearanceSettings> appearance_;
  std::unique_ptr<SettingsContainers> containers_;
  std::unique_ptr<BrowserIconSettings> browser_icons_;
  std::unique_ptr<PrivacySettings> privacy_;
  std::unique_ptr<AgentSettings> agent_;
  std::unique_ptr<ShortcutSettings> shortcuts_;
  std::unique_ptr<NativeButton> permissions_;
  std::vector<controls::NavigationViewItem> items_;
  std::vector<xaml::UIElement::DoubleTapped_revoker> double_tapped_;
  bool visible_ = false, reconciling_ = false, closing_registered_ = false,
       text_ready_ = false, navigation_collapsed_ = false;
  std::uint32_t open_serial_ = 0;
  std::optional<SettingsSection> shown_section_;
  std::optional<winrt::Microsoft::UI::Windowing::TitleBarTheme> title_theme_;
  winrt::event_token closing_{};
  xaml::Window::Activated_revoker activated_;
  controls::NavigationView::SelectionChanged_revoker selected_;
  controls::NavigationView::ItemInvoked_revoker invoked_;
  controls::NavigationView::PaneOpening_revoker pane_opening_;
  controls::NavigationView::PaneOpened_revoker pane_opened_;
  controls::NavigationView::PaneClosed_revoker pane_closed_;
  controls::NavigationView::DisplayModeChanged_revoker display_changed_;
  xaml::UIElement::KeyDown_revoker key_;
  xaml::UIElement::PreviewKeyDown_revoker record_key_down_;
  xaml::UIElement::PreviewKeyUp_revoker record_key_up_;
  xaml::UIElement::ProcessKeyboardAccelerators_revoker fallback_key_;
};
}  // namespace kr::win
