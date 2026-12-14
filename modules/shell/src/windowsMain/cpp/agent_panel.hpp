#pragma once

#include <windows.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Windows.Graphics.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "island_hide.hpp"
#include "menu_material.hpp"
#include "native_input.hpp"
#include "native_motion.hpp"
#include "view_context.hpp"
#include "voice_glow.hpp"

namespace kr::win {

// The Krypton Agent surface: docked beside the page card, or, from New Tab,
// covering the card as a full-page chat in a centered column. Retained
// islands hold every native control: the header (title, status and, without a
// transcript, the welcome card or session lists), the footer (the page
// heading, requests, activity and the prompt card) and, on the full-page
// chat, a column of recent sessions. The host's transcript fills the space
// between header and footer. One acrylic surface sits behind the browser's
// content, which leaves the panel's rounded area transparent; the islands are
// transparent above it, so header, transcript, footer and history share one
// backdrop, outlined in the workspace accent. Steady chrome: created on first
// open and hidden, not destroyed, when the panel closes.
//
// The prompt card follows the command bar's search surface: its input type,
// opening edge shimmer and dictation light, with a microphone beside the
// model picker. The model picker is one flyout like T3's: a provider rail, a
// searchable model list and the permissions section; the permissions chip at
// the card's start opens the same flyout.
class AgentPanel {
 public:
  static constexpr std::size_t kIslands = 3;

  AgentPanel(HWND parent, ViewContext& context);
  ~AgentPanel();
  AgentPanel(const AgentPanel&) = delete;
  AgentPanel& operator=(const AgentPanel&) = delete;

  void Render(const ShellViewModel& vm, xaml::ElementTheme theme);
  void Close() noexcept;
  void Raise() noexcept;
  [[nodiscard]] bool IsOpen() const noexcept { return open_; }

  // Islands, for the shell view's steady-chrome input and focus handling.
  [[nodiscard]] const controls::Grid& Root(std::size_t island) const noexcept {
    return islands_[island].root;
  }
  [[nodiscard]] const xaml::Hosting::DesktopWindowXamlSource& Source(
      std::size_t island) const noexcept {
    return islands_[island].source;
  }
  [[nodiscard]] HWND Window(std::size_t island) const noexcept;
  [[nodiscard]] bool Owns(HWND window) const noexcept;
  // Whether an island owns `focus` with its focused element (possibly none)
  // inside its root, as opposed to an open popup's content.
  [[nodiscard]] bool FocusInRoot(HWND focus,
                                 foundation::IInspectable& element) const;
  [[nodiscard]] bool ShowsFocus(HWND focus) const;
  [[nodiscard]] bool Contains(Point point) const noexcept;

 private:
  static constexpr std::size_t kHeader = 0, kFooter = 1, kHistory = 2;

  struct Island {
    xaml::Hosting::DesktopWindowXamlSource source{nullptr};
    controls::Grid root{nullptr};
    controls::SystemBackdropElement backdrop{nullptr};
    controls::Border frame{nullptr};
    NativeInputTarget input;
    IslandHide hide;
    Rect client;
    winrt::Windows::Graphics::RectInt32 bounds{};
    bool visible = false;
  };
  // The panel's backdrop: an island in a disabled, hit-test-transparent host
  // window kept at the bottom of the browser's child windows, beneath the
  // browser's compositor window. It never takes input or focus, so it is not
  // a NativeInputTarget, and hiding it needs no pointer handoff.
  struct Surface {
    HWND host = nullptr;
    xaml::Hosting::DesktopWindowXamlSource source{nullptr};
    controls::Grid root{nullptr};
    controls::SystemBackdropElement backdrop{nullptr};
    controls::Border frame{nullptr}, divider{nullptr};
    winrt::Windows::Graphics::RectInt32 bounds{};
    bool visible = false;
  };
  struct RequestCard {
    AgentRequestKind kind = AgentRequestKind::kAction;
    controls::Border card{nullptr};
    controls::StackPanel body{nullptr}, buttons{nullptr};
    controls::TextBlock title{nullptr}, detail{nullptr}, target{nullptr},
        highlighted{nullptr}, warning{nullptr}, preview_text{nullptr};
    controls::Expander preview{nullptr};
    std::vector<controls::Button> actions;
    std::vector<controls::Button::Click_revoker> clicks;
    bool decided = false;
  };
  struct ActivityRow {
    controls::Grid row{nullptr};
    controls::PathIcon glyph{nullptr};
    controls::TextBlock text{nullptr};
    controls::ProgressRing ring{nullptr};
  };
  struct SessionRow {
    controls::Grid row{nullptr};
    controls::Button open{nullptr};
    controls::TextBlock title{nullptr}, detail{nullptr};
    std::unique_ptr<NativeButton> resume, archive, remove;
    controls::Button::Click_revoker opened;
  };
  // One recent session in the full-page chat's column.
  struct HistoryRow {
    controls::Button button{nullptr};
    controls::TextBlock title{nullptr};
    controls::MenuFlyout menu{nullptr};
    controls::MenuFlyoutItem resume{nullptr}, archive{nullptr}, remove{nullptr};
    controls::Button::Click_revoker clicked;
    controls::MenuFlyoutItem::Click_revoker resumed, archived, removed;
    controls::Primitives::FlyoutBase::Opening_revoker menu_opening;
    std::optional<MenuDensity> menu_density;
  };
  struct PickerRow {
    controls::Button button{nullptr};
    controls::Button::Click_revoker clicked;
  };
  // One delete confirmation per island that lists sessions: a flyout keeps
  // the XamlRoot of the island it first opened in.
  struct Confirm {
    controls::Flyout flyout{nullptr};
    controls::TextBlock text{nullptr};
    controls::Button button{nullptr};
    controls::Button::Click_revoker clicked;
  };
  // Hosts for provider marks, rebuilt only when the mark or theme changes.
  struct MarkHost {
    controls::Border host{nullptr};
    std::string key;
    bool dark = false;
  };

  void Build();
  void BuildHeader();
  void BuildBody();
  void BuildFooter();
  void BuildComposer();
  void PopulateContextTabMenu();
  void BuildPicker();
  void BuildHistory();
  void ApplyText(UiTextView text);
  void RenderHeader(const AgentVm& vm, UiTextView text);
  void RenderBody(const AgentVm& vm, UiTextView text);
  void RenderFooter(const AgentVm& vm, UiTextView text);
  void RenderComposer(const AgentVm& vm, UiTextView text);
  void RenderHistory(const AgentVm& vm, UiTextView text);
  void ReconcileRequests(const AgentState& state, UiTextView text);
  void ReconcileActivity(const AgentState& state);
  void ReconcileSessions(const AgentState& state, UiTextView text);
  void Relayout();
  void Place(Island& island,
             Rect client,
             const xaml::CornerRadius& corners,
             const xaml::Thickness& border);
  void HideIsland(Island& island) noexcept;
  void BuildSurface();
  void PlaceSurface();
  void HideSurface() noexcept;
  void Submit();
  void UpdateSend();
  void FocusComposer();
  void BuildConfirm(Confirm& confirm);
  void ConfirmDelete(std::size_t list,
                     AgentSessionId id,
                     const winrt::hstring& title,
                     const xaml::FrameworkElement& anchor);
  void ShowPicker(const xaml::FrameworkElement& anchor);
  void RenderPickerProviders();
  void RenderPickerModels();
  // The selected model's reasoning levels, under the model list.
  void RenderPickerReasoning();
  [[nodiscard]] const AgentModel* SelectedModel() const noexcept;
  void PickModel(AgentProviderId provider, std::string_view model);
  void PreviewPermission(std::optional<std::size_t> index);
  void ToggleDictation();
  // A provider's mark from T3, in its own colors for the current theme.
  [[nodiscard]] xaml::UIElement Mark(std::string_view key, double size);
  void SetMark(MarkHost& host, std::string_view key, double size);
  [[nodiscard]] const AgentProvider* PickerProvider() const noexcept;
  [[nodiscard]] const design::AgentPalette& Palette() const noexcept {
    return dark_ ? kTokens.agent.dark : kTokens.agent.light;
  }
  void Act(AgentActionKind kind,
           std::uint64_t id = 0,
           std::uint32_t value = 0,
           std::string_view text = {});
  [[nodiscard]] controls::Button TextButton(bool accent) const;

  HWND parent_;
  ViewContext& context_;
  std::array<Island, kIslands> islands_;
  Surface surface_;
  xaml::Media::SystemBackdrop backdrop_{nullptr};
  xaml::Style accent_{nullptr};
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);

  // Header.
  controls::StackPanel header_{nullptr}, status_row_{nullptr},
      provider_row_{nullptr};
  controls::Grid bar_{nullptr}, saved_{nullptr};
  controls::TextBlock title_{nullptr}, provider_status_{nullptr},
      status_{nullptr}, saved_label_{nullptr};
  controls::ProgressRing busy_{nullptr};
  controls::Button sign_in_{nullptr}, resume_{nullptr};
  controls::InfoBar notice_{nullptr};
  std::unique_ptr<NativeButton> history_, new_session_, close_;
  // Body: shown without a transcript or while the session lists are open.
  controls::Grid body_{nullptr}, lists_{nullptr};
  controls::StackPanel off_{nullptr}, welcome_{nullptr};
  controls::TextBlock off_title_{nullptr}, off_body_{nullptr},
      message_{nullptr}, empty_{nullptr};
  controls::Button settings_{nullptr}, refresh_{nullptr};
  controls::ProgressBar install_progress_{nullptr};
  controls::SelectorBar filter_{nullptr};
  controls::SelectorBarItem recent_{nullptr}, archived_{nullptr};
  controls::ScrollViewer sessions_scroll_{nullptr};
  controls::StackPanel sessions_{nullptr};
  std::array<Confirm, 2> confirms_;
  AgentSessionId confirm_session_, resume_session_;
  // Footer. The heading shows only on the full-page chat before a transcript.
  controls::StackPanel hero_{nullptr};
  controls::TextBlock hero_title_{nullptr};
  controls::HyperlinkButton hero_history_{nullptr};
  controls::ScrollViewer footer_scroll_{nullptr};
  controls::StackPanel footer_{nullptr}, requests_{nullptr},
      activity_list_{nullptr};
  controls::Border consent_{nullptr};
  controls::TextBlock consent_title_{nullptr}, consent_detail_{nullptr},
      error_{nullptr};
  controls::Button consent_allow_{nullptr}, consent_cancel_{nullptr};
  controls::Expander activity_{nullptr};
  controls::ScrollViewer activity_scroll_{nullptr};
  // The prompt card.
  controls::Border composer_{nullptr}, shimmer_host_{nullptr},
      voice_host_{nullptr};
  controls::Grid composer_tools_{nullptr};
  controls::TextBox prompt_{nullptr};
  controls::TextBlock prompt_source_{nullptr};
  controls::Button access_{nullptr}, picker_button_{nullptr};
  controls::Button context_tab_button_{nullptr};
  controls::TextBlock context_tab_label_{nullptr};
  controls::MenuFlyout context_tab_menu_{nullptr};
  MenuMaterial context_tab_material_;
  std::vector<std::pair<TabId, std::string>> context_tabs_;
  std::vector<controls::MenuFlyoutItem::Click_revoker> context_tab_clicks_;
  TabId context_tab_;
  bool context_tab_supported_ = false;
  winrt::hstring context_tab_name_, context_tab_remove_, context_tab_empty_;
  controls::Primitives::FlyoutBase::Opening_revoker context_tab_opening_;
  controls::PathIcon access_glyph_{nullptr};
  controls::TextBlock access_label_{nullptr}, picker_label_{nullptr};
  MarkHost picker_mark_, status_mark_;
  ContentFade status_pulse_;
  std::unique_ptr<NativeButton> microphone_, send_, stop_;
  EdgeShimmer shimmer_;
  ContentFade fade_;
  VoiceGlow voice_;
  // The picker flyout: provider rail, model search and list, permissions.
  controls::Flyout picker_{nullptr};
  MenuMaterial picker_material_;
  xaml::Style picker_style_{nullptr};
  xaml::ElementTheme picker_theme_ = xaml::ElementTheme::Default;
  bool picker_shadows_ = false;
  controls::StackPanel picker_providers_{nullptr}, picker_models_{nullptr};
  controls::TextBox picker_search_{nullptr};
  controls::TextBlock picker_empty_{nullptr}, picker_status_{nullptr},
      permission_title_{nullptr}, permission_detail_{nullptr},
      permissions_heading_{nullptr};
  controls::StackPanel permissions_section_{nullptr};
  media::SolidColorBrush selection_{nullptr};
  std::array<controls::Primitives::ToggleButton, 5> permissions_{
      nullptr, nullptr, nullptr, nullptr, nullptr};
  std::vector<PickerRow> provider_rows_, model_rows_, reasoning_rows_;
  controls::StackPanel reasoning_section_{nullptr}, reasoning_levels_{nullptr};
  controls::TextBlock reasoning_heading_{nullptr};
  AgentProviderId picker_provider_;
  // The full-page chat's recent sessions.
  controls::Grid history_column_{nullptr};
  std::unique_ptr<NativeButton> new_chat_;
  controls::TextBlock recents_label_{nullptr};
  controls::ScrollViewer history_scroll_{nullptr};
  controls::StackPanel history_list_{nullptr};
  std::unordered_map<AgentSessionId, std::unique_ptr<HistoryRow>> history_rows_;
  std::vector<AgentSessionId> history_order_;

  std::unordered_map<AgentRequestId, std::unique_ptr<RequestCard>> cards_;
  std::vector<AgentRequestId> card_order_;
  std::unordered_map<AgentActivityId, ActivityRow> activity_rows_;
  std::vector<AgentActivityId> activity_order_;
  std::unordered_map<AgentSessionId, std::unique_ptr<SessionRow>> session_rows_;
  std::vector<AgentSessionId> session_order_;

  // Rendered state used between renders (composer, picker and relayout).
  std::vector<AgentProvider> providers_;
  AgentProviderId provider_;
  std::string model_, reasoning_;
  Flags<AgentPermission> permission_bits_;
  std::array<winrt::hstring, 5> permission_names_, permission_details_;
  winrt::hstring read_only_name_, read_only_detail_, no_models_text_;
  // The panel and, on the full-page chat, its recent-sessions column.
  Rect panel_, column_;
  float scale_ = 1, radius_ = 0;
  bool open_ = false, page_ = false, transcript_ = false, body_visible_ = false,
       history_open_ = false, dark_ = false;
  bool live_ = false, turn_busy_ = false, can_submit_ = false,
       reconciling_ = false, text_ready_ = false, listening_ = false,
       applying_draft_ = false;
  std::uint32_t focus_serial_ = 0, draft_serial_ = 0;
  bool focus_pending_ = false;
  float reported_header_ = -1, reported_footer_ = -1;
  winrt::hstring activity_text_;
  std::wstring user_content_;

  std::array<controls::Primitives::ButtonBase::Click_revoker, 5>
      permission_clicks_;
  std::array<xaml::UIElement::PointerEntered_revoker, 5> permission_entered_;
  std::array<xaml::UIElement::PointerExited_revoker, 5> permission_exited_;
  std::array<xaml::UIElement::GotFocus_revoker, 5> permission_focused_;
  controls::Button::Click_revoker signed_in_, resumed_, settings_click_,
      refreshed_, consent_allowed_, consent_cancelled_, access_clicked_,
      picker_clicked_;
  controls::Primitives::ButtonBase::Click_revoker hero_clicked_;
  controls::SelectorBar::SelectionChanged_revoker filtered_;
  controls::TextBox::TextChanged_revoker prompt_changed_, search_changed_;
  xaml::UIElement::PreviewKeyDown_revoker prompt_key_;
  xaml::FrameworkElement::Loaded_revoker prompt_loaded_;
  controls::Expander::Expanding_revoker activity_expanding_;
  controls::Expander::Collapsed_revoker activity_collapsed_;
  controls::Primitives::FlyoutBase::Opening_revoker picker_opening_;
};

}  // namespace kr::win
