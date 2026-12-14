#include "agent_panel.hpp"

#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Windows.UI.Xaml.Interop.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <format>
#include <limits>
#include <span>
#include <utility>

#include "icon_view.hpp"
#include "krypton/ui/design/provider_icons.generated.hpp"
#include "krypton/ui/platform/platform.hpp"
#include "menu_item_style.hpp"
#include "menu_material.hpp"
#include "native_appearance.hpp"
#include "native_typography.hpp"

namespace kr::win {
namespace {
using controls::Grid;
using controls::StackPanel;
using controls::TextBlock;
using winrt::Windows::System::VirtualKey;

constexpr auto& kAgent = kTokens.agent;

// Segoe Fluent Icons code points.

constexpr std::array kPermissions{
    AgentPermission::kActions, AgentPermission::kResearch,
    AgentPermission::kTabList, AgentPermission::kOrganize,
    AgentPermission::kHistory};
constexpr std::array kPermissionIcons{
    IconRole::kOptions, IconRole::kGlobe, IconRole::kTabDesktopMultiple,
    IconRole::kLayoutRows, IconRole::kHistory};

TextBlock Text(double size, bool wrap = true) {
  auto label = Label(L"", size);
  if (wrap) {
    label.TextWrapping(xaml::TextWrapping::Wrap);
    label.TextTrimming(xaml::TextTrimming::None);
  }
  return label;
}

void Show(const xaml::UIElement& element, bool visible) {
  const auto value =
      visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
  if (element.Visibility() != value)
    element.Visibility(value);
}

void SetText(const TextBlock& block, const winrt::hstring& text) {
  if (block.Text() != text)
    block.Text(text);
}

void SetText(const TextBlock& block, std::string_view text) {
  SetText(block, winrt::to_hstring(text));
}

bool Checked(const controls::Primitives::ToggleButton& toggle) {
  return winrt::unbox_value_or<bool>(toggle.IsChecked(), false);
}

template <typename Value>
void SetBrush(const Value& element, const media::Brush& brush) {
  if (element.Background() != brush)
    element.Background(brush);
}

std::wstring Lower(std::wstring_view text) {
  std::wstring folded(text);
  for (auto& c : folded)
    c = static_cast<wchar_t>(std::towlower(c));
  return folded;
}

// A provider's initial in the picker rail and on the model button.
winrt::hstring Initial(std::string_view name) {
  const auto wide = winrt::to_hstring(name);
  return wide.empty() ? winrt::hstring(L"?")
                      : winrt::hstring(std::wstring(1, std::towupper(wide[0])));
}

const AgentSession* FindSession(const AgentState& state, AgentSessionId id) {
  const auto found = std::ranges::find(state.sessions, id, &AgentSession::id);
  return found == state.sessions.end() ? nullptr : &*found;
}

UiText StatusText(AgentStatus status) noexcept {
  switch (status) {
    case AgentStatus::kStarting:
      return UiText::kAgentStarting;
    case AgentStatus::kRunning:
      return UiText::kAgentRunning;
    case AgentStatus::kWaiting:
      return UiText::kAgentWaiting;
    case AgentStatus::kStopped:
      return UiText::kAgentStopped;
    case AgentStatus::kFailed:
    case AgentStatus::kIdle:
      break;
  }
  return UiText::kAgentFailed;
}

// The chosen reasoning level, else the model's default, else its first.
const AgentChoice* Level(const AgentModel& model, std::string_view chosen) {
  if (model.reasoning.empty())
    return nullptr;
  const auto found =
      std::ranges::find(model.reasoning, chosen, &AgentChoice::id);
  if (found != model.reasoning.end())
    return &*found;
  const auto preferred =
      std::ranges::find_if(model.reasoning, &AgentChoice::is_default);
  return preferred != model.reasoning.end() ? &*preferred
                                            : &model.reasoning.front();
}

// The surface's outline and history divider follow the workspace accent.
Color Outline(const ThemeVm& theme, const design::AgentPalette& palette) {
  if (theme.accent.a() == 0)
    return Color{palette.border};
  return theme.accent.WithAlpha(
      static_cast<std::uint8_t>(std::lround(kAgent.theme_border_alpha * 255)));
}

constexpr wchar_t kSurfaceClass[] = L"KryptonUI.AgentSurfaceHost";

// The surface host never takes input: clicks over it reach the browser.
LRESULT CALLBACK SurfaceProc(HWND window,
                             UINT message,
                             WPARAM wparam,
                             LPARAM lparam) noexcept {
  if (message == WM_NCHITTEST)
    return HTTRANSPARENT;
  return DefWindowProcW(window, message, wparam, lparam);
}

// A borderless, transparent button for rows and chips in the panel.
controls::Button QuietButton(const Brushes& brushes) {
  controls::Button button;
  button.Background(brushes.transparent);
  button.BorderThickness(UniformThickness(0));
  button.MinWidth(0);
  button.MinHeight(0);
  SetChromeCorners(button, UniformCorners(kTokens.radius.button));
  return button;
}
}  // namespace

AgentPanel::AgentPanel(HWND parent, ViewContext& context)
    : parent_(parent), context_(context) {
  const auto accent_key =
      winrt::box_value(winrt::hstring(L"AccentButtonStyle"));
  const auto resources = xaml::Application::Current().Resources();
  if (resources.HasKey(accent_key))
    accent_ = resources.Lookup(accent_key).as<xaml::Style>();
  for (auto& island : islands_) {
    island.root = Grid();
    island.root.FlowDirection(xaml::FlowDirection::LeftToRight);
    island.backdrop = controls::SystemBackdropElement();
    island.frame = controls::Border();
    island.root.Children().Append(island.backdrop);
    island.root.Children().Append(island.frame);
    context_.brushes.Install(island.root);
    xaml::Hosting::DesktopWindowXamlSource source;
    const auto island_parent = island.input.IslandParent(parent_);
    winrt::check_bool(island_parent.has_value());
    source.Initialize(
        winrt::Microsoft::UI::GetWindowIdFromWindow(*island_parent));
    source.ShouldConstrainPopupsToWorkArea(true);
    source.Content(island.root);
    island.source = source;
    winrt::check_bool(
        island.input
            .Initialize(winrt::Microsoft::UI::GetWindowFromWindowId(
                            source.SiteBridge().WindowId()),
                        island.root)
            .has_value());
    // DesktopWindowXamlSource::Initialize shows its bridge over the parent's
    // whole client area. Hide it until Place gives it bounds: an island that
    // is never placed, such as the footer before the agent is ready, would
    // otherwise cover the browser and take every click.
    island.visible = true;
    HideIsland(island);
  }
  BuildSurface();
  Build();
}

AgentPanel::~AgentPanel() {
  lifetime_.reset();
  shimmer_.Stop();
  fade_.Stop();
  voice_.Stop();
  for (auto& island : islands_)
    island.input.Reset();
  try {
    for (auto& confirm : confirms_)
      if (confirm.flyout)
        confirm.flyout.Hide();
    if (picker_)
      picker_.Hide();
    if (context_tab_menu_)
      context_tab_menu_.Hide();
  } catch (...) {
  }
  for (auto& island : islands_) {
    try {
      HideIsland(island);
      if (island.source) {
        island.source.Content(nullptr);
        island.source.Close();
      }
    } catch (...) {
      platform::WriteDefaultLog(LogLevel::kError,
                                "Agent panel island could not close");
    }
  }
  try {
    if (surface_.source) {
      surface_.source.Content(nullptr);
      surface_.source.Close();
    }
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kError,
                              "Agent panel surface could not close");
  }
  if (surface_.host)
    DestroyWindow(surface_.host);
}

HWND AgentPanel::Window(std::size_t island) const noexcept try {
  const auto& source = islands_[island].source;
  return source ? winrt::Microsoft::UI::GetWindowFromWindowId(
                      source.SiteBridge().WindowId())
                : nullptr;
} catch (...) {
  return nullptr;
}

bool AgentPanel::Owns(HWND window) const noexcept {
  return std::ranges::any_of(islands_, [window](const auto& island) {
    return island.input.Owns(window);
  });
}

bool AgentPanel::FocusInRoot(HWND focus,
                             foundation::IInspectable& element) const {
  for (const auto& island : islands_) {
    if (!island.input.Owns(focus))
      continue;
    const auto root = island.root.XamlRoot();
    element =
        root ? xaml::Input::FocusManager::GetFocusedElement(root) : nullptr;
    if (!element)
      return true;
    for (auto node = element.try_as<xaml::DependencyObject>(); node;
         node = media::VisualTreeHelper::GetParent(node))
      if (node == island.root)
        return true;
    return false;
  }
  return false;
}

bool AgentPanel::ShowsFocus(HWND focus) const {
  return std::ranges::any_of(islands_, [focus](const auto& island) {
    return island.visible && !island.hide.IsParked() &&
           island.input.Owns(focus);
  });
}

bool AgentPanel::Contains(Point point) const noexcept {
  return open_ && (panel_.Contains(point) || column_.Contains(point));
}

controls::Button AgentPanel::TextButton(bool accent) const {
  controls::Button button;
  if (accent && accent_)
    button.Style(accent_);
  button.MinHeight(kAgent.button_size);
  SetChromeCorners(button, UniformCorners(kAgent.inner_radius));
  return button;
}

void AgentPanel::Act(AgentActionKind kind,
                     std::uint64_t id,
                     std::uint32_t value,
                     std::string_view text) {
  context_.delegate.OnAgentAction(
      {.kind = kind, .id = id, .value = value, .text = text});
}

// --------------------------------------------------------------- building

void AgentPanel::Build() {
  BuildHeader();
  BuildBody();
  BuildFooter();
  BuildHistory();
  auto top = Grid();
  AddRow(top, 0, xaml::GridUnitType::Auto);
  AddRow(top, 1, xaml::GridUnitType::Star);
  top.Children().Append(header_);
  Grid::SetRow(body_, 1);
  top.Children().Append(body_);
  islands_[kHeader].frame.Child(top);
  islands_[kFooter].frame.Child(footer_scroll_);
  islands_[kHistory].frame.Child(history_column_);
}

void AgentPanel::BuildConfirm(Confirm& confirm) {
  confirm.flyout = controls::Flyout();
  confirm.flyout.AreOpenCloseAnimationsEnabled(false);
  auto content = StackPanel();
  content.Spacing(kAgent.row_gap);
  content.MaxWidth(kAgent.panel_width - 2 * kAgent.padding);
  confirm.text = Text(kAgent.body_size);
  confirm.button = TextButton(true);
  content.Children().Append(confirm.text);
  content.Children().Append(confirm.button);
  confirm.flyout.Content(content);
  confirm.clicked = confirm.button.Click(
      winrt::auto_revoke, [this, flyout = confirm.flyout](auto&&, auto&&) {
        flyout.Hide();
        if (confirm_session_)
          Act(AgentActionKind::kDeleteSession, confirm_session_.value);
      });
}

void AgentPanel::BuildHeader() {
  header_ = StackPanel();
  header_.Padding(UniformThickness(kAgent.padding));
  header_.Spacing(kAgent.row_gap);
  header_.VerticalAlignment(xaml::VerticalAlignment::Top);

  bar_ = Grid();
  AddColumn(bar_, 1, xaml::GridUnitType::Star);
  for (int column = 0; column < 3; ++column)
    AddColumn(bar_, 0, xaml::GridUnitType::Auto);
  title_ = Text(kAgent.title_size, false);
  title_.FontWeight(kSemiBold);
  bar_.Children().Append(title_);
  history_ = PackButton(
      context_.icons, context_.brushes, IconRole::kHistory, L"",
      [this] { Act(AgentActionKind::kShowHistory, 0, history_open_ ? 0 : 1); });
  new_session_ = PackButton(context_.icons, context_.brushes, IconRole::kAdd,
                            L"", [this] { Act(AgentActionKind::kNewSession); });
  close_ = PackButton(context_.icons, context_.brushes, IconRole::kClose, L"",
                      [this] { Act(AgentActionKind::kClosePanel); });
  int column = 1;
  for (const auto* button :
       {history_.get(), new_session_.get(), close_.get()}) {
    Grid::SetColumn(button->control, column++);
    bar_.Children().Append(button->control);
  }
  header_.Children().Append(bar_);

  // Only a provider that is not ready yet says why here; its sandbox and
  // web-access notes live in Settings and in the one-time consent.
  provider_row_ = StackPanel();
  provider_row_.Spacing(kAgent.row_gap);
  provider_status_ = Text(kAgent.detail_size);
  provider_status_.Foreground(context_.brushes.muted);
  sign_in_ = TextButton(false);
  signed_in_ = sign_in_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
    if (provider_)
      Act(AgentActionKind::kSignIn, provider_.value);
  });
  provider_row_.Children().Append(provider_status_);
  provider_row_.Children().Append(sign_in_);
  header_.Children().Append(provider_row_);

  status_row_ = StackPanel();
  status_row_.Orientation(controls::Orientation::Horizontal);
  status_row_.Spacing(kAgent.row_gap);
  busy_ = controls::ProgressRing();
  busy_.Width(kAgent.icon_size);
  busy_.Height(kAgent.icon_size);
  busy_.MinWidth(0);
  busy_.MinHeight(0);
  status_ = Text(kAgent.detail_size, false);
  status_.Foreground(context_.brushes.muted);
  // While a provider starts, its mark stands in for the progress ring.
  status_mark_.host = controls::Border();
  status_mark_.host.VerticalAlignment(xaml::VerticalAlignment::Center);
  status_row_.Children().Append(status_mark_.host);
  status_row_.Children().Append(busy_);
  status_row_.Children().Append(status_);
  header_.Children().Append(status_row_);

  notice_ = controls::InfoBar();
  notice_.IsClosable(false);
  notice_.Severity(controls::InfoBarSeverity::Warning);
  header_.Children().Append(notice_);

  saved_ = Grid();
  saved_.ColumnSpacing(kAgent.row_gap);
  AddColumn(saved_, 1, xaml::GridUnitType::Star);
  AddColumn(saved_, 0, xaml::GridUnitType::Auto);
  saved_label_ = Text(kAgent.detail_size);
  saved_label_.Foreground(context_.brushes.muted);
  resume_ = TextButton(true);
  Grid::SetColumn(resume_, 1);
  saved_.Children().Append(saved_label_);
  saved_.Children().Append(resume_);
  header_.Children().Append(saved_);
  resumed_ = resume_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
    if (resume_session_)
      Act(AgentActionKind::kResumeSession, resume_session_.value);
  });
}

void AgentPanel::BuildBody() {
  body_ = Grid();
  body_.Padding({kAgent.padding, 0, kAgent.padding, kAgent.padding});
  AddRow(body_, 0, xaml::GridUnitType::Auto);
  AddRow(body_, 0, xaml::GridUnitType::Auto);
  AddRow(body_, 1, xaml::GridUnitType::Star);
  body_.RowSpacing(kAgent.section_gap);

  off_ = StackPanel();
  off_.Spacing(kAgent.row_gap);
  off_title_ = Text(kAgent.title_size);
  off_title_.FontWeight(kSemiBold);
  off_body_ = Text(kAgent.body_size);
  off_body_.Foreground(context_.brushes.muted);
  settings_ = TextButton(true);
  settings_click_ = settings_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
    Act(AgentActionKind::kOpenSettings);
  });
  off_.Children().Append(off_title_);
  off_.Children().Append(off_body_);
  off_.Children().Append(settings_);
  body_.Children().Append(off_);

  welcome_ = StackPanel();
  welcome_.Spacing(kAgent.row_gap);
  message_ = Text(kAgent.body_size);
  install_progress_ = controls::ProgressBar();
  install_progress_.Minimum(0);
  install_progress_.Maximum(100);
  refresh_ = TextButton(false);
  refreshed_ = refresh_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
    Act(AgentActionKind::kRefreshProviders);
  });
  welcome_.Children().Append(message_);
  welcome_.Children().Append(install_progress_);
  welcome_.Children().Append(refresh_);
  Grid::SetRow(welcome_, 1);
  body_.Children().Append(welcome_);

  lists_ = Grid();
  auto& lists = lists_;
  AddRow(lists, 0, xaml::GridUnitType::Auto);
  AddRow(lists, 0, xaml::GridUnitType::Auto);
  AddRow(lists, 1, xaml::GridUnitType::Star);
  lists.RowSpacing(kAgent.row_gap);
  filter_ = controls::SelectorBar();
  recent_ = controls::SelectorBarItem();
  archived_ = controls::SelectorBarItem();
  filter_.Items().Append(recent_);
  filter_.Items().Append(archived_);
  filter_.SelectedItem(recent_);
  filtered_ =
      filter_.SelectionChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_)
          Act(AgentActionKind::kShowArchived, 0,
              filter_.SelectedItem() == archived_ ? 1 : 0);
      });
  lists.Children().Append(filter_);
  empty_ = Text(kAgent.detail_size);
  empty_.Foreground(context_.brushes.muted);
  Grid::SetRow(empty_, 1);
  lists.Children().Append(empty_);
  sessions_ = StackPanel();
  sessions_.Spacing(kAgent.row_gap / 2);
  sessions_scroll_ = controls::ScrollViewer();
  sessions_scroll_.Content(sessions_);
  sessions_scroll_.HorizontalScrollBarVisibility(
      controls::ScrollBarVisibility::Disabled);
  sessions_scroll_.VerticalScrollBarVisibility(
      controls::ScrollBarVisibility::Auto);
  Grid::SetRow(sessions_scroll_, 2);
  lists.Children().Append(sessions_scroll_);
  Grid::SetRow(lists, 2);
  body_.Children().Append(lists);

  for (auto& confirm : confirms_)
    BuildConfirm(confirm);
}

void AgentPanel::BuildFooter() {
  footer_ = StackPanel();
  footer_.Padding(UniformThickness(kAgent.padding));
  footer_.Spacing(kAgent.row_gap);
  footer_.VerticalAlignment(xaml::VerticalAlignment::Top);

  hero_ = StackPanel();
  hero_.Spacing(kAgent.row_gap / 2);
  hero_.Margin({0, 0, 0, kAgent.section_gap});
  hero_title_ = Text(kAgent.page_title_size);
  hero_title_.TextAlignment(xaml::TextAlignment::Center);
  hero_title_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  hero_history_ = controls::HyperlinkButton();
  hero_history_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  hero_history_.Foreground(context_.brushes.muted);
  hero_clicked_ = hero_history_.Click(
      winrt::auto_revoke,
      [this](auto&&, auto&&) { Act(AgentActionKind::kShowHistory, 0, 1); });
  hero_.Children().Append(hero_title_);
  hero_.Children().Append(hero_history_);
  footer_.Children().Append(hero_);

  requests_ = StackPanel();
  requests_.Spacing(kAgent.row_gap);
  footer_.Children().Append(requests_);

  auto consent = StackPanel();
  consent.Spacing(kAgent.row_gap);
  consent_title_ = Text(kAgent.body_size);
  consent_title_.FontWeight(kSemiBold);
  consent_detail_ = Text(kAgent.detail_size);
  auto buttons = StackPanel();
  buttons.Orientation(controls::Orientation::Horizontal);
  buttons.Spacing(kAgent.row_gap);
  buttons.HorizontalAlignment(xaml::HorizontalAlignment::Right);
  consent_cancel_ = TextButton(false);
  consent_allow_ = TextButton(true);
  buttons.Children().Append(consent_cancel_);
  buttons.Children().Append(consent_allow_);
  consent.Children().Append(consent_title_);
  consent.Children().Append(consent_detail_);
  consent.Children().Append(buttons);
  consent_ = controls::Border();
  consent_.Padding(UniformThickness(kAgent.padding));
  SetChromeCorners(consent_, UniformCorners(kAgent.inner_radius));
  consent_.BorderThickness(UniformThickness(kAgent.border_width));
  consent_.Child(consent);
  footer_.Children().Append(consent_);
  consent_allowed_ = consent_allow_.Click(
      winrt::auto_revoke,
      [this](auto&&, auto&&) { Act(AgentActionKind::kConsent, 0, 1); });
  consent_cancelled_ = consent_cancel_.Click(
      winrt::auto_revoke,
      [this](auto&&, auto&&) { Act(AgentActionKind::kConsent, 0, 0); });

  error_ = Text(kAgent.detail_size);
  footer_.Children().Append(error_);

  activity_ = controls::Expander();
  activity_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  activity_.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
  activity_list_ = StackPanel();
  activity_list_.Spacing(kAgent.row_gap / 2);
  activity_scroll_ = controls::ScrollViewer();
  activity_scroll_.MaxHeight(kAgent.activity_max_height);
  activity_scroll_.Content(activity_list_);
  activity_scroll_.HorizontalScrollBarVisibility(
      controls::ScrollBarVisibility::Disabled);
  activity_.Content(activity_scroll_);
  footer_.Children().Append(activity_);
  // The footer grows and shrinks with the expander; the transcript follows.
  activity_expanding_ =
      activity_.Expanding(winrt::auto_revoke, [this](auto&&, auto&&) {
        const std::weak_ptr<int> weak = lifetime_;
        islands_[kFooter].root.DispatcherQueue().TryEnqueue([this, weak] {
          if (!weak.expired())
            Relayout();
        });
      });
  activity_collapsed_ =
      activity_.Collapsed(winrt::auto_revoke, [this](auto&&, auto&&) {
        const std::weak_ptr<int> weak = lifetime_;
        islands_[kFooter].root.DispatcherQueue().TryEnqueue([this, weak] {
          if (!weak.expired())
            Relayout();
        });
      });

  BuildComposer();
  BuildPicker();
  footer_.Children().Append(composer_);

  footer_scroll_ = controls::ScrollViewer();
  footer_scroll_.Content(footer_);
  footer_scroll_.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
  footer_scroll_.HorizontalScrollBarVisibility(
      controls::ScrollBarVisibility::Disabled);
  footer_scroll_.VerticalScrollBarVisibility(
      controls::ScrollBarVisibility::Auto);
}

void AgentPanel::BuildComposer() {
  const auto& brushes = context_.brushes;
  auto content = Grid();
  AddRow(content, 0, xaml::GridUnitType::Auto);
  AddRow(content, 0, xaml::GridUnitType::Auto);
  content.RowSpacing(kAgent.row_gap / 2);
  content.Padding(UniformThickness(kAgent.composer_padding));
  // The dictation light sits under the text, as in the search box.
  voice_host_ = controls::Border();
  voice_host_.IsHitTestVisible(false);
  voice_host_.FlowDirection(xaml::FlowDirection::LeftToRight);
  voice_host_.Margin(UniformThickness(-kAgent.composer_padding));
  Grid::SetRowSpan(voice_host_, 2);
  content.Children().Append(voice_host_);
  voice_.Attach(voice_host_);

  prompt_ = controls::TextBox();
  prompt_.AcceptsReturn(true);
  prompt_.TextWrapping(xaml::TextWrapping::Wrap);
  prompt_.MinHeight(kAgent.composer_min_height);
  prompt_.MaxHeight(kAgent.composer_max_height);
  prompt_.MaxLength(static_cast<std::int32_t>(kAgentMaxPromptChars));
  BindInterfaceFont(prompt_);
  SetChromeFontSize(prompt_,
                    kTokens.type.size * kTokens.overlay.input_font_scale);
  prompt_.Padding({kAgent.composer_padding / 2, kAgent.composer_padding / 2,
                   kAgent.composer_padding / 2, 0});
  prompt_.Foreground(brushes.search_input);
  prompt_.PlaceholderForeground(brushes.search_description);
  // The card draws the field; the box itself is borderless in every state.
  prompt_.Background(brushes.transparent);
  prompt_.BorderThickness(UniformThickness(0));
  for (const auto key :
       {L"TextControlBackground", L"TextControlBackgroundPointerOver",
        L"TextControlBackgroundFocused", L"TextControlBackgroundDisabled",
        L"TextControlBorderBrush", L"TextControlBorderBrushPointerOver",
        L"TextControlBorderBrushFocused", L"TextControlBorderBrushDisabled"})
    prompt_.Resources().Insert(winrt::box_value(winrt::hstring(key)),
                               brushes.transparent);
  for (const auto key :
       {L"TextControlForeground", L"TextControlForegroundPointerOver",
        L"TextControlForegroundFocused", L"TextBoxForegroundThemeBrush"})
    prompt_.Resources().Insert(winrt::box_value(winrt::hstring(key)),
                               brushes.search_input);
  controls::ScrollViewer::SetVerticalScrollBarVisibility(
      prompt_, controls::ScrollBarVisibility::Auto);
  prompt_source_ = Label(L"", kAgent.detail_size);
  prompt_source_.Foreground(brushes.muted);
  Show(prompt_source_, false);
  auto input = StackPanel();
  input.Children().Append(prompt_source_);
  input.Children().Append(prompt_);
  content.Children().Append(input);

  composer_tools_ = Grid();
  composer_tools_.ColumnSpacing(kAgent.row_gap / 2);
  AddColumn(composer_tools_, 0, xaml::GridUnitType::Auto);
  AddColumn(composer_tools_, 0, xaml::GridUnitType::Auto);
  AddColumn(composer_tools_, 1, xaml::GridUnitType::Star);
  for (int column = 0; column < 4; ++column)
    AddColumn(composer_tools_, 0, xaml::GridUnitType::Auto);

  // The permissions chip, like T3's access mode at the card's start.
  access_ = QuietButton(brushes);
  access_.Padding({8, 4, 10, 4});
  access_.VerticalAlignment(xaml::VerticalAlignment::Center);
  auto access = StackPanel();
  access.Orientation(controls::Orientation::Horizontal);
  access.Spacing(6);
  access_glyph_ = context_.icons.Path(IconRole::kOptions, kAgent.icon_size - 2);
  access_glyph_.VerticalAlignment(xaml::VerticalAlignment::Center);
  access_label_ = Label(L"", kAgent.detail_size + 1);
  access_label_.MaxWidth(kAgent.picker_width);
  access_label_.VerticalAlignment(xaml::VerticalAlignment::Center);
  access.Children().Append(access_glyph_);
  access.Children().Append(access_label_);
  access_.Content(access);
  access_clicked_ = access_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
    // The chip opens the picker on its permissions, as T3's mode menu does.
    Show(permissions_section_, true);
    ShowPicker(access_);
  });

  context_tab_button_ = QuietButton(brushes);
  auto attachment = StackPanel();
  attachment.Orientation(controls::Orientation::Horizontal);
  attachment.Spacing(kAgent.row_gap / 2);
  attachment.Children().Append(
      context_.icons.Path(IconRole::kAdd, kAgent.icon_size - 2));
  context_tab_label_ = Label(L"", kAgent.detail_size + 1);
  context_tab_label_.MaxWidth(kAgent.picker_width);
  attachment.Children().Append(context_tab_label_);
  context_tab_button_.Content(attachment);
  context_tab_menu_ = controls::MenuFlyout();
  context_tab_menu_.AreOpenCloseAnimationsEnabled(false);
  context_tab_menu_.Placement(
      controls::Primitives::FlyoutPlacementMode::TopEdgeAlignedLeft);
  context_tab_opening_ = context_tab_menu_.Opening(
      winrt::auto_revoke, [this](auto&&, auto&&) { PopulateContextTabMenu(); });
  context_tab_button_.Flyout(context_tab_menu_);
  Grid::SetColumn(context_tab_button_, 1);
  composer_tools_.Children().Append(context_tab_button_);

  // The model button: the provider's initial, the model and a chevron.
  picker_button_ = QuietButton(brushes);
  picker_button_.Padding({8, 4, 8, 4});
  picker_button_.VerticalAlignment(xaml::VerticalAlignment::Center);
  auto picker = StackPanel();
  picker.Orientation(controls::Orientation::Horizontal);
  picker.Spacing(6);
  picker_mark_.host = controls::Border();
  picker_mark_.host.VerticalAlignment(xaml::VerticalAlignment::Center);
  picker_label_ = Label(L"", kAgent.detail_size + 1);
  picker_label_.MaxWidth(kAgent.picker_width);
  picker_label_.VerticalAlignment(xaml::VerticalAlignment::Center);
  auto chevron =
      context_.icons.Path(IconRole::kChevronDown, kAgent.detail_size - 2);
  chevron.Foreground(brushes.muted);
  chevron.VerticalAlignment(xaml::VerticalAlignment::Center);
  picker.Children().Append(picker_mark_.host);
  picker.Children().Append(picker_label_);
  picker.Children().Append(chevron);
  picker_button_.Content(picker);
  picker_clicked_ =
      picker_button_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
        Show(permissions_section_, false);
        ShowPicker(picker_button_);
      });

  microphone_ = PackButton(context_.icons, brushes, IconRole::kMicrophone, L"",
                           [this] { ToggleDictation(); });
  microphone_->control.AllowFocusOnInteraction(false);
  stop_ = PackButton(context_.icons, brushes, IconRole::kStopSquare, L"",
                     [this] { Act(AgentActionKind::kStop); });
  send_ = PackButton(context_.icons, brushes, IconRole::kSend, L"",
                     [this] { Submit(); });
  for (const auto* button : {microphone_.get(), stop_.get(), send_.get()}) {
    button->control.Width(kAgent.button_size);
    button->control.Height(kAgent.button_size);
    button->control.Margin(UniformThickness(0));
    SetChromeCorners(button->control, UniformCorners(kAgent.button_size / 2));
  }
  // A round accent send button; the style supplies its foreground.
  if (accent_) {
    send_->control.Style(accent_);
    send_->control.ClearValue(controls::Control::ForegroundProperty());
  }
  composer_tools_.Children().Append(access_);
  int tool = 3;
  for (const auto& element : {xaml::FrameworkElement(picker_button_),
                              xaml::FrameworkElement(microphone_->control),
                              xaml::FrameworkElement(stop_->control),
                              xaml::FrameworkElement(send_->control)}) {
    Grid::SetColumn(element, tool++);
    composer_tools_.Children().Append(element);
  }
  Grid::SetRow(composer_tools_, 1);
  content.Children().Append(composer_tools_);

  // The opening light sweeps over the inner edge above the content.
  shimmer_host_ = controls::Border();
  shimmer_host_.IsHitTestVisible(false);
  shimmer_host_.FlowDirection(xaml::FlowDirection::LeftToRight);
  shimmer_host_.Margin(UniformThickness(-kAgent.composer_padding));
  Grid::SetRowSpan(shimmer_host_, 2);
  content.Children().Append(shimmer_host_);
  shimmer_.Attach(shimmer_host_);

  composer_ = controls::Border();
  SetChromeCorners(composer_, UniformCorners(kTokens.radius.overlay));
  composer_.BorderThickness(UniformThickness(kTokens.overlay.border_width));
  composer_.Background(brushes.search_background);
  composer_.BorderBrush(brushes.search_border);
  composer_.Child(content);

  prompt_key_ = prompt_.PreviewKeyDown(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
        if (args.Key() != VirtualKey::Enter)
          return;
        using Keys = winrt::Windows::UI::Core::CoreVirtualKeyStates;
        const auto shift = winrt::Microsoft::UI::Input::InputKeyboardSource::
            GetKeyStateForCurrentThread(VirtualKey::Shift);
        if ((shift & Keys::Down) != Keys::None)
          return;  // Shift+Enter keeps a new line.
        args.Handled(true);
        Submit();
      });
  prompt_changed_ =
      prompt_.TextChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!applying_draft_)
          Show(prompt_source_, false);
        // Typing takes the prompt back from dictation.
        if (listening_ && !applying_draft_)
          Act(AgentActionKind::kDictate, 0, 0);
        UpdateSend();
        Relayout();
      });
  prompt_loaded_ = prompt_.Loaded(winrt::auto_revoke,
                                  [this](auto&&, auto&&) { FocusComposer(); });
}

void AgentPanel::PopulateContextTabMenu() {
  const auto& brushes = context_.brushes;
  context_tab_menu_.SystemBackdrop(
      context_tab_material_.For(brushes.menu_backdrop_enabled(),
                                brushes.menu_material(), brushes.dark()));
  context_tab_clicks_.clear();
  auto items = context_tab_menu_.Items();
  items.Clear();
  const auto add = [&](TabId id, const winrt::hstring& text, bool enabled) {
    controls::MenuFlyoutItem item;
    item.Text(text);
    item.IsEnabled(enabled);
    if (enabled) {
      context_tab_clicks_.push_back(item.Click(
          winrt::auto_revoke,
          [this, id, weak = std::weak_ptr{lifetime_}](auto&&, auto&&) {
            if (!weak.expired())
              Act(AgentActionKind::kSetContextTab, id.value);
          }));
    }
    items.Append(item);
  };
  if (context_tab_.value)
    add({}, context_tab_remove_, true);
  for (const auto& [id, title] : context_tabs_)
    add(id, winrt::to_hstring(title), true);
  if (items.Size() == 0)
    add({}, context_tab_empty_, false);
  SetNativeMenuDensity(context_tab_menu_, context_.menu_density);
}

void AgentPanel::BuildPicker() {
  const auto& brushes = context_.brushes;
  picker_ = controls::Flyout();
  picker_.AreOpenCloseAnimationsEnabled(false);
  picker_.ShouldConstrainToRootBounds(false);
  // The selection bar follows the Windows accent, like the system pickers.
  selection_ = media::SolidColorBrush(
      winrt::Windows::UI::ViewManagement::UISettings().GetColorValue(
          winrt::Windows::UI::ViewManagement::UIColorType::Accent));

  // A provider rail, searchable model list and optional permissions.
  auto root = Grid();
  AddColumn(root, kAgent.button_size + 2 * kAgent.row_gap,
            xaml::GridUnitType::Pixel);
  AddColumn(root, kTokens.spacing.separator_thickness,
            xaml::GridUnitType::Pixel);
  AddColumn(root, kAgent.picker_model_width, xaml::GridUnitType::Pixel);
  AddRow(root, 1, xaml::GridUnitType::Star);
  AddRow(root, 0, xaml::GridUnitType::Auto);
  AddRow(root, 0, xaml::GridUnitType::Auto);

  picker_providers_ = StackPanel();
  picker_providers_.Spacing(kAgent.row_gap / 2);
  picker_providers_.Padding({0, kAgent.row_gap / 2, 0, kAgent.row_gap / 2});
  controls::ScrollViewer rail;
  rail.Content(picker_providers_);
  rail.MaxHeight(kAgent.picker_max_height);
  rail.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
  rail.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Hidden);
  root.Children().Append(rail);

  controls::Border divider;
  divider.Background(brushes.separator);
  Grid::SetColumn(divider, 1);
  root.Children().Append(divider);

  // "Search models…" with a magnifier and an underline.
  auto models = Grid();
  AddRow(models, 0, xaml::GridUnitType::Auto);
  AddRow(models, 0, xaml::GridUnitType::Auto);
  AddRow(models, 1, xaml::GridUnitType::Star);
  models.Padding({kAgent.row_gap, 0, 0, 0});
  auto search = Grid();
  AddColumn(search, 0, xaml::GridUnitType::Auto);
  AddColumn(search, 1, xaml::GridUnitType::Star);
  search.ColumnSpacing(kAgent.row_gap / 2);
  search.BorderBrush(selection_);
  search.BorderThickness({0, 0, 0, kAgent.border_width});
  search.Margin({0, 0, kAgent.row_gap, kAgent.row_gap / 2});
  auto magnifier = context_.icons.Path(IconRole::kSearch, kAgent.icon_size - 2);
  magnifier.Foreground(brushes.muted);
  magnifier.VerticalAlignment(xaml::VerticalAlignment::Center);
  search.Children().Append(magnifier);
  picker_search_ = controls::TextBox();
  BindInterfaceFont(picker_search_, InterfaceFontDefault::kSystem);
  picker_search_.MinWidth(0);
  picker_search_.BorderThickness(UniformThickness(0));
  picker_search_.Background(brushes.transparent);
  picker_search_.Padding({2, 6, 2, 6});
  SetChromeFontSize(picker_search_, kTokens.type.size_large);
  for (const auto key :
       {L"TextControlBackground", L"TextControlBackgroundPointerOver",
        L"TextControlBackgroundFocused", L"TextControlBorderBrush",
        L"TextControlBorderBrushPointerOver", L"TextControlBorderBrushFocused"})
    picker_search_.Resources().Insert(winrt::box_value(winrt::hstring(key)),
                                      brushes.transparent);
  Grid::SetColumn(picker_search_, 1);
  search.Children().Append(picker_search_);
  search_changed_ = picker_search_.TextChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) { RenderPickerModels(); });
  models.Children().Append(search);
  picker_status_ = Text(kAgent.detail_size);
  picker_status_.Foreground(brushes.muted);
  picker_status_.Margin({4, 0, kAgent.row_gap, kAgent.row_gap / 2});
  Grid::SetRow(picker_status_, 1);
  models.Children().Append(picker_status_);
  auto list_content = StackPanel();
  picker_models_ = StackPanel();
  picker_models_.Spacing(2);
  picker_empty_ = Text(kAgent.detail_size);
  picker_empty_.Foreground(brushes.muted);
  picker_empty_.Margin({8, 4, 8, 4});
  list_content.Children().Append(picker_models_);
  list_content.Children().Append(picker_empty_);
  controls::ScrollViewer list;
  list.Content(list_content);
  list.MaxHeight(kAgent.picker_max_height);
  list.Padding({0, 0, kAgent.row_gap, 0});
  list.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
  list.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  Grid::SetRow(list, 2);
  models.Children().Append(list);
  // The selected model's reasoning levels, a segmented row like T3's traits.
  AddRow(models, 0, xaml::GridUnitType::Auto);
  reasoning_section_ = StackPanel();
  reasoning_section_.Spacing(kAgent.row_gap / 2);
  reasoning_section_.Margin({0, kAgent.row_gap, kAgent.row_gap, 0});
  reasoning_section_.Visibility(xaml::Visibility::Collapsed);
  reasoning_heading_ = Text(kAgent.detail_size, false);
  reasoning_heading_.Foreground(brushes.muted);
  reasoning_heading_.FontWeight(kSemiBold);
  reasoning_levels_ = StackPanel();
  reasoning_levels_.Orientation(controls::Orientation::Horizontal);
  reasoning_levels_.Spacing(2);
  controls::Border levels;
  levels.Padding(UniformThickness(2));
  SetChromeCorners(levels, UniformCorners(kAgent.inner_radius));
  levels.Background(brushes.hover);
  levels.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  levels.Child(reasoning_levels_);
  reasoning_section_.Children().Append(reasoning_heading_);
  reasoning_section_.Children().Append(levels);
  Grid::SetRow(reasoning_section_, 3);
  models.Children().Append(reasoning_section_);
  Grid::SetColumn(models, 2);
  root.Children().Append(models);

  // The permissions section: a segmented row, then the hovered or current
  // choice's name and what it allows. Hidden until the chip opens it.
  permissions_section_ = StackPanel();
  permissions_section_.Spacing(kAgent.row_gap / 2);
  permissions_section_.Padding(
      {kAgent.row_gap, kAgent.row_gap, kAgent.row_gap, 0});
  permissions_section_.Visibility(xaml::Visibility::Collapsed);
  permissions_heading_ = Text(kAgent.detail_size, false);
  permissions_heading_.Foreground(brushes.muted);
  permissions_heading_.FontWeight(kSemiBold);
  auto segments = StackPanel();
  segments.Orientation(controls::Orientation::Horizontal);
  segments.Spacing(2);
  controls::Border track;
  track.Padding(UniformThickness(2));
  SetChromeCorners(track, UniformCorners(kAgent.inner_radius));
  track.Background(brushes.hover);
  track.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  track.Child(segments);
  for (std::size_t index = 0; index < permissions_.size(); ++index) {
    auto& toggle = permissions_[index] = controls::Primitives::ToggleButton();
    toggle.Content(
        context_.icons.Path(kPermissionIcons[index], kAgent.icon_size - 2));
    toggle.Width(kAgent.button_size + 12);
    toggle.Height(kAgent.button_size - 6);
    toggle.MinWidth(0);
    toggle.MinHeight(0);
    toggle.Padding(UniformThickness(0));
    toggle.BorderThickness(UniformThickness(0));
    SetChromeCorners(toggle, UniformCorners(kAgent.inner_radius - 2));
    segments.Children().Append(toggle);
    permission_clicks_[index] =
        toggle.Click(winrt::auto_revoke, [this, index](auto&&, auto&&) {
          std::uint32_t bits = 0;
          for (std::size_t item = 0; item < permissions_.size(); ++item)
            if (Checked(permissions_[item]))
              bits |= std::to_underlying(kPermissions[item]);
          permission_bits_ = Flags<AgentPermission>::FromBits(bits);
          Act(AgentActionKind::kSetPermissions, 0, bits);
          PreviewPermission(index);
        });
    permission_entered_[index] = toggle.PointerEntered(
        winrt::auto_revoke,
        [this, index](auto&&, auto&&) { PreviewPermission(index); });
    permission_exited_[index] = toggle.PointerExited(
        winrt::auto_revoke,
        [this](auto&&, auto&&) { PreviewPermission(std::nullopt); });
    permission_focused_[index] = toggle.GotFocus(
        winrt::auto_revoke,
        [this, index](auto&&, auto&&) { PreviewPermission(index); });
  }
  permission_title_ = Text(kAgent.body_size, false);
  permission_detail_ = Text(kAgent.detail_size);
  permission_detail_.Foreground(brushes.muted);
  permissions_section_.Children().Append(permissions_heading_);
  permissions_section_.Children().Append(track);
  permissions_section_.Children().Append(permission_title_);
  permissions_section_.Children().Append(permission_detail_);
  Grid::SetRow(permissions_section_, 1);
  Grid::SetColumnSpan(permissions_section_, 3);
  root.Children().Append(permissions_section_);

  controls::Border rule;
  rule.Height(kTokens.spacing.separator_thickness);
  rule.Background(brushes.separator);
  rule.Margin({0, kAgent.row_gap, 0, 0});
  Grid::SetRow(rule, 2);
  Grid::SetColumnSpan(rule, 3);
  root.Children().Append(rule);

  picker_.Content(root);
  picker_opening_ = picker_.Opening(winrt::auto_revoke, [this](auto&&, auto&&) {
    picker_provider_ = provider_;
    if (!picker_search_.Text().empty())
      picker_search_.Text(L"");
    RenderPickerProviders();
    RenderPickerModels();
    PreviewPermission(std::nullopt);
  });
}

void AgentPanel::BuildHistory() {
  history_column_ = Grid();
  history_column_.Padding(UniformThickness(kAgent.padding));
  AddRow(history_column_, 0, xaml::GridUnitType::Auto);
  AddRow(history_column_, 0, xaml::GridUnitType::Auto);
  AddRow(history_column_, 1, xaml::GridUnitType::Star);
  new_chat_ =
      RowButton(context_.brushes,
                context_.icons.Path(IconRole::kChat, kTokens.spacing.icon_size),
                L"", L"", [this] { Act(AgentActionKind::kNewSession); });
  new_chat_->label.Foreground(context_.brushes.text);
  history_column_.Children().Append(new_chat_->control);
  recents_label_ = Text(kAgent.detail_size, false);
  recents_label_.Foreground(context_.brushes.muted);
  recents_label_.Margin(
      {kTokens.spacing.tab_padding, kAgent.section_gap, 0, kAgent.row_gap / 2});
  Grid::SetRow(recents_label_, 1);
  history_column_.Children().Append(recents_label_);
  history_list_ = StackPanel();
  history_list_.Spacing(2);
  history_scroll_ = controls::ScrollViewer();
  history_scroll_.Content(history_list_);
  history_scroll_.HorizontalScrollBarVisibility(
      controls::ScrollBarVisibility::Disabled);
  history_scroll_.VerticalScrollBarVisibility(
      controls::ScrollBarVisibility::Auto);
  Grid::SetRow(history_scroll_, 2);
  history_column_.Children().Append(history_scroll_);
}

void AgentPanel::ApplyText(UiTextView text) {
  SetButtonText(*history_, NativeText(UiText::kAgentHistory, text));
  SetButtonText(*new_session_, NativeText(UiText::kAgentNewSession, text));
  SetButtonText(*close_, NativeText(UiText::kAgentClose, text));
  SetButtonText(*send_, NativeText(UiText::kAgentSend, text));
  SetButtonText(*stop_, NativeText(UiText::kAgentStop, text));
  SetButtonText(*microphone_, NativeText(UiText::kAgentDictate, text));
  xaml::Automation::AutomationProperties::SetName(
      picker_button_, NativeText(UiText::kAgentModel, text));
  SetToolTip(picker_button_, NativeText(UiText::kAgentModel, text));
  xaml::Automation::AutomationProperties::SetName(
      access_, NativeText(UiText::kAgentPermissions, text));
  SetToolTip(access_, NativeText(UiText::kAgentPermissions, text));
  sign_in_.Content(winrt::box_value(NativeText(UiText::kAgentSignIn, text)));
  resume_.Content(winrt::box_value(NativeText(UiText::kAgentResume, text)));
  SetText(saved_label_, NativeText(UiText::kAgentSavedSession, text));
  SetText(off_title_, NativeText(UiText::kAgentOffTitle, text));
  SetText(off_body_, NativeText(UiText::kAgentOffBody, text));
  settings_.Content(
      winrt::box_value(NativeText(UiText::kAgentOpenSettings, text)));
  refresh_.Content(winrt::box_value(NativeText(UiText::kAgentRefresh, text)));
  recent_.Text(NativeText(UiText::kAgentRecent, text));
  archived_.Text(NativeText(UiText::kAgentArchived, text));
  SetText(empty_, NativeText(UiText::kAgentNoSessions, text));
  for (auto& confirm : confirms_)
    confirm.button.Content(
        winrt::box_value(NativeText(UiText::kAgentDelete, text)));
  SetText(consent_title_, NativeText(UiText::kAgentConsentTitle, text));
  consent_allow_.Content(
      winrt::box_value(NativeText(UiText::kAgentAllow, text)));
  consent_cancel_.Content(
      winrt::box_value(NativeText(UiText::kAgentCancel, text)));
  activity_text_ = NativeText(UiText::kAgentActivity, text);
  SetText(hero_title_, NativeText(UiText::kAgentPageTitle, text));
  hero_history_.Content(
      winrt::box_value(NativeText(UiText::kAgentPageHistory, text)));
  prompt_.PlaceholderText(NativeText(UiText::kAgentPrompt, text));
  prompt_source_.Text(NativeText(UiText::kAgentRenderSuggestion, text));
  xaml::Automation::AutomationProperties::SetName(
      prompt_, NativeText(UiText::kAgentPrompt, text));
  picker_search_.PlaceholderText(NativeText(UiText::kAgentSearchModels, text));
  xaml::Automation::AutomationProperties::SetName(
      picker_search_, NativeText(UiText::kAgentSearchModels, text));
  no_models_text_ = NativeText(UiText::kAgentNoModels, text);
  SetText(permissions_heading_, NativeText(UiText::kAgentPermissions, text));
  SetText(reasoning_heading_, NativeText(UiText::kAgentReasoning, text));
  constexpr std::array names{
      UiText::kAgentActionsShort, UiText::kAgentResearchShort,
      UiText::kAgentTabsShort, UiText::kAgentOrganizeShort,
      UiText::kAgentHistoryShort};
  constexpr std::array details{
      UiText::kAgentActionsDetail, UiText::kAgentResearchDetail,
      UiText::kAgentTabsDetail, UiText::kAgentOrganizeDetail,
      UiText::kAgentHistoryDetail};
  constexpr std::array labels{
      UiText::kAgentAllowActions, UiText::kAgentAllowResearch,
      UiText::kAgentAllowTabs, UiText::kAgentAllowOrganize,
      UiText::kAgentAllowHistory};
  for (std::size_t index = 0; index < permissions_.size(); ++index) {
    permission_names_[index] = NativeText(names[index], text);
    permission_details_[index] = NativeText(details[index], text);
    const auto label = NativeText(labels[index], text);
    Accessible(permissions_[index], label);
    SetToolTip(permissions_[index], label);
  }
  read_only_name_ = NativeText(UiText::kAgentReadOnly, text);
  read_only_detail_ = NativeText(UiText::kAgentReadOnlyDetail, text);
  context_tab_name_ = NativeText(UiText::kAgentAddContextTab, text);
  context_tab_remove_ = NativeText(UiText::kAgentRemoveContextTab, text);
  context_tab_empty_ = NativeText(UiText::kAgentNoContextTabs, text);
  xaml::Automation::AutomationProperties::SetName(
      access_, NativeText(UiText::kAgentPermissions, text));
  SetButtonText(*new_chat_, NativeText(UiText::kAgentNewChat, text));
  new_chat_->label.Text(NativeText(UiText::kAgentNewChat, text));
  SetText(recents_label_, NativeText(UiText::kAgentRecents, text));
  user_content_ = NativeText(UiText::kAgentUserContent, text);
  text_ready_ = true;
}

// --------------------------------------------------------------- rendering

void AgentPanel::Render(const ShellViewModel& vm, xaml::ElementTheme theme) {
  const auto& agent = vm.agent;
  if (!agent.open || !agent.state) {
    Close();
    return;
  }
  const auto& state = *agent.state;
  const bool opening = !open_;
  if (opening || vm.changed.Has(Dirty::kTabs) ||
      context_tab_supported_ != state.host.context_tab_supported) {
    context_tabs_.clear();
    for (const auto& tab : agent.context_tabs) {
      if (tab.url.starts_with("https://") || tab.url.starts_with("http://")) {
        context_tabs_.emplace_back(tab.id,
                                   tab.title.empty() ? tab.url : tab.title);
      }
    }
  }
  context_tab_supported_ = state.host.context_tab_supported;
  context_tab_ = state.host.context_tab;
  open_ = true;
  page_ = agent.page;
  radius_ = page_ ? agent.radius : kAgent.radius;
  panel_ = agent.panel;
  column_ = agent.history;
  scale_ = vm.scale_factor;
  live_ = agent.live;
  turn_busy_ = state.Busy();
  history_open_ = state.panel.history;
  if (surface_.root.RequestedTheme() != theme)
    backdrop_ = MakeAgentBackdrop(vm.theme.dark);
  dark_ = vm.theme.dark;
  const bool high_contrast = context_.brushes.high_contrast();
  const auto& palette = Palette();
  const media::Brush border =
      high_contrast ? media::Brush(context_.brushes.text)
                    : media::Brush(context_.brushes.For(Color{palette.border}));
  // The islands are transparent over the one surface behind the browser's
  // content; separate acrylic samples per island would show seams.
  for (auto& island : islands_) {
    if (island.root.RequestedTheme() != theme)
      island.root.RequestedTheme(theme);
    if (island.backdrop.SystemBackdrop())
      island.backdrop.SystemBackdrop(nullptr);
    SetBrush(island.root, context_.brushes.transparent);
  }
  if (surface_.root.RequestedTheme() != theme)
    surface_.root.RequestedTheme(theme);
  const auto backdrop = high_contrast ? nullptr : backdrop_;
  if (surface_.backdrop.SystemBackdrop() != backdrop)
    surface_.backdrop.SystemBackdrop(backdrop);
  SetBrush(surface_.frame, high_contrast || !backdrop_
                               ? media::Brush(context_.brushes.menu_background)
                               : media::Brush(context_.brushes.transparent));
  const media::Brush outline =
      high_contrast
          ? media::Brush(context_.brushes.text)
          : media::Brush(context_.brushes.For(Outline(vm.theme, palette)));
  if (surface_.frame.BorderBrush() != outline)
    surface_.frame.BorderBrush(outline);
  SetBrush(surface_.divider, outline);
  SetBrush(consent_, context_.brushes.For(Color{palette.card}));
  if (consent_.BorderBrush() != border)
    consent_.BorderBrush(border);
  // The full-page chat keeps its content in one centered column.
  const double column = page_ ? kAgent.page_column_width
                              : std::numeric_limits<double>::infinity();
  for (const auto& element :
       {xaml::FrameworkElement(header_), xaml::FrameworkElement(body_),
        xaml::FrameworkElement(footer_)})
    if (element.MaxWidth() != column)
      element.MaxWidth(column);
  const auto footer_width = page_ ? std::min<double>(panel_.width, column)
                                  : std::numeric_limits<double>::quiet_NaN();
  if (page_ ? footer_.Width() != footer_width : !std::isnan(footer_.Width()))
    footer_.Width(footer_width);
  error_.Foreground(context_.brushes.For(Color{palette.warning}));
  if (!text_ready_ || vm.changed.Has(Dirty::kText))
    ApplyText(vm.text);

  // Picker state between renders.
  if (providers_ != state.providers)
    providers_ = state.providers;
  provider_ = agent.provider ? agent.provider->id : AgentProviderId{};
  model_ = agent.model;
  reasoning_ = state.panel.reasoning;
  permission_bits_ = state.panel.permissions;

  reconciling_ = true;
  struct Reset {
    bool& value;
    ~Reset() { value = false; }
  } reset{reconciling_};
  RenderHeader(agent, vm.text);
  RenderBody(agent, vm.text);
  RenderFooter(agent, vm.text);
  RenderHistory(agent, vm.text);
  if (picker_ && picker_.IsOpen())
    RenderPickerReasoning();
  if (state.panel.focus_serial != focus_serial_) {
    focus_serial_ = state.panel.focus_serial;
    focus_pending_ = true;
  }
  Relayout();
  FocusComposer();
  if (opening && composer_.Visibility() == xaml::Visibility::Visible) {
    // The prompt card opens like the search box: a fade and one edge sweep.
    fade_.Play(composer_.Child(), context_.motion, high_contrast);
    shimmer_.Play(static_cast<float>(kTokens.radius.overlay -
                                     kTokens.overlay.border_width),
                  context_.motion, high_contrast);
  }
}

void AgentPanel::RenderHeader(const AgentVm& vm, UiTextView text) {
  const auto& state = *vm.state;
  const bool ready = state.host.availability == AgentAvailability::kReady;
  SetText(title_, state.host.title.empty() || !vm.transcript
                      ? NativeText(UiText::kAgentTitle, text)
                      : winrt::to_hstring(state.host.title));
  Show(title_, !vm.page || vm.transcript || state.panel.history || !ready);
  // The full-page chat is a tab: closing it is the tab's job, and its column
  // lists the recent sessions.
  const bool column = !vm.history.empty();
  Show(history_->control, ready && !column);
  Show(new_session_->control, ready && !column);
  Show(close_->control, !vm.page);
  history_->control.Opacity(state.panel.history ? 1.0 : 0.85);

  const auto* provider = vm.provider;
  const bool not_ready = ready && provider && !provider->Usable();
  SetText(provider_status_,
          not_ready ? std::string_view(provider->status) : std::string_view{});
  Show(provider_status_, not_ready && !provider->status.empty());
  Show(sign_in_, ready && provider &&
                     provider->flags.Has(AgentProviderFlag::kCanSignIn) &&
                     !provider->flags.Has(AgentProviderFlag::kSignedIn));
  Show(provider_row_,
       provider_status_.Visibility() == xaml::Visibility::Visible ||
           sign_in_.Visibility() == xaml::Visibility::Visible);

  // The transcript shows a running turn; the header keeps the other states.
  const auto status = state.host.status;
  const bool shows_status = ready && status != AgentStatus::kIdle &&
                            !(status == AgentStatus::kRunning && vm.transcript);
  Show(status_row_, shows_status);
  // T3 shows the provider's mark while it starts.
  const bool starting = shows_status && status == AgentStatus::kStarting &&
                        provider && !provider->icon.empty();
  SetMark(status_mark_,
          starting ? std::string_view(provider->icon) : std::string_view{},
          kAgent.icon_size);
  if (starting && status_mark_.host.Visibility() != xaml::Visibility::Visible)
    status_pulse_.Play(status_mark_.host, context_.motion,
                       context_.brushes.high_contrast(),
                       kTokens.motion.slow_ms);
  Show(status_mark_.host, starting);
  if (shows_status) {
    busy_.IsActive(state.Busy() && status != AgentStatus::kWaiting &&
                   !starting);
    Show(busy_, busy_.IsActive());
    SetText(status_, status == AgentStatus::kFailed && !state.host.error.empty()
                         ? winrt::to_hstring(state.host.error)
                         : NativeText(StatusText(status), text));
  } else if (busy_.IsActive()) {
    busy_.IsActive(false);
  }

  notice_.Message(winrt::to_hstring(state.host.notice));
  notice_.IsOpen(ready && !state.host.notice.empty());
  Show(notice_, ready && !state.host.notice.empty());

  const bool saved = ready && vm.transcript &&
                     state.host.flags.Has(AgentStateFlag::kSavedTranscript) &&
                     !vm.live;
  Show(saved_, saved);
  if (saved) {
    const auto* session = FindSession(state, state.host.session);
    resume_session_ = state.host.session;
    resume_.IsEnabled(session &&
                      session->flags.Has(AgentSessionFlag::kRecoverable) &&
                      state.host.flags.Has(AgentStateFlag::kHistoryEnabled));
  }
}

void AgentPanel::RenderBody(const AgentVm& vm, UiTextView text) {
  const auto& state = *vm.state;
  const auto availability = state.host.availability;
  const bool ready = availability == AgentAvailability::kReady;
  transcript_ = vm.transcript && !state.panel.history;
  body_visible_ = !transcript_;
  Show(body_, body_visible_);
  Show(off_, availability == AgentAvailability::kOff);

  winrt::hstring message;
  bool progress = false, refresh = false;
  if (availability == AgentAvailability::kInstalling) {
    message = NativeText(UiText::kAgentInstalling, text);
    progress = true;
  } else if (availability == AgentAvailability::kUnavailable) {
    message = state.host.error.empty()
                  ? NativeText(UiText::kAgentUnavailable, text)
                  : winrt::to_hstring(state.host.error);
  } else if (ready && !state.panel.history) {
    if (state.providers.empty()) {
      message = NativeText(UiText::kAgentNoProviders, text);
      refresh = true;
    } else if (!state.host.flags.Has(AgentStateFlag::kHistoryEnabled)) {
      message = NativeText(UiText::kAgentHistoryOff, text);
    } else if (!state.host.flags.Has(AgentStateFlag::kCanStart) && !vm.live) {
      message = NativeText(UiText::kAgentCantStart, text);
    } else if (!vm.page) {
      message = NativeText(UiText::kAgentWelcome, text);
    }
  }
  SetText(message_, message);
  Show(message_, !message.empty());
  Show(install_progress_, progress);
  if (progress) {
    install_progress_.IsIndeterminate(state.host.component_progress < 0);
    if (state.host.component_progress >= 0)
      install_progress_.Value(state.host.component_progress);
  }
  Show(refresh_, refresh);
  Show(welcome_, !message.empty() || progress);

  // The full-page chat's column lists recent sessions; the header lists them
  // only when asked, or when docked.
  const bool lists =
      ready && body_visible_ &&
      (state.panel.history || (vm.history.empty() && !state.sessions.empty()));
  Show(lists_, lists);
  const auto filter = state.panel.archived ? archived_ : recent_;
  if (filter_.SelectedItem() != filter)
    filter_.SelectedItem(filter);
  if (lists)
    ReconcileSessions(state, text);
}

void AgentPanel::ReconcileSessions(const AgentState& state, UiTextView text) {
  const bool archived = state.panel.archived;
  for (auto it = session_rows_.begin(); it != session_rows_.end();) {
    const auto* session = FindSession(state, it->first);
    if (session &&
        session->flags.Has(AgentSessionFlag::kArchived) == archived) {
      ++it;
      continue;
    }
    it = session_rows_.erase(it);
  }
  std::vector<AgentSessionId> order;
  const auto resume_text = NativeText(UiText::kAgentResume, text);
  const auto archive_text = NativeText(
      archived ? UiText::kAgentUnarchive : UiText::kAgentArchive, text);
  const auto delete_text = NativeText(UiText::kAgentDelete, text);
  const auto open_text = NativeText(UiText::kAgentOpen, text);
  for (const auto& session : state.sessions) {
    if (session.flags.Has(AgentSessionFlag::kArchived) != archived)
      continue;
    order.push_back(session.id);
    auto& entry = session_rows_[session.id];
    if (!entry) {
      entry = std::make_unique<SessionRow>();
      auto& row = *entry;
      row.row = Grid();
      AddColumn(row.row, 1, xaml::GridUnitType::Star);
      for (int column = 0; column < 3; ++column)
        AddColumn(row.row, 0, xaml::GridUnitType::Auto);
      row.open = controls::Button();
      row.open.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
      row.open.HorizontalContentAlignment(xaml::HorizontalAlignment::Left);
      row.open.Background(context_.brushes.transparent);
      row.open.BorderThickness(UniformThickness(0));
      SetChromeCorners(row.open, UniformCorners(kAgent.inner_radius));
      auto labels = StackPanel();
      row.title = Text(kAgent.body_size, false);
      row.detail = Text(kAgent.detail_size, false);
      row.detail.Foreground(context_.brushes.muted);
      labels.Children().Append(row.title);
      labels.Children().Append(row.detail);
      row.open.Content(labels);
      row.row.Children().Append(row.open);
      const auto id = session.id;
      row.opened =
          row.open.Click(winrt::auto_revoke, [this, id](auto&&, auto&&) {
            Act(AgentActionKind::kOpenSession, id.value);
          });
      row.resume = PackButton(
          context_.icons, context_.brushes, IconRole::kPlay, L"",
          [this, id] { Act(AgentActionKind::kResumeSession, id.value); });
      row.archive = PackButton(
          context_.icons, context_.brushes,
          archived ? IconRole::kUnarchive : IconRole::kArchive, L"",
          [this, id, archived] {
            Act(AgentActionKind::kArchiveSession, id.value, archived ? 0 : 1);
          });
      auto* owner = &row;
      row.remove = PackButton(context_.icons, context_.brushes,
                              IconRole::kDelete, L"", [this, id, owner] {
                                ConfirmDelete(0, id, owner->title.Text(),
                                              owner->remove->control);
                              });
      int column = 1;
      for (auto* button :
           {row.resume.get(), row.archive.get(), row.remove.get()}) {
        Grid::SetColumn(button->control, column++);
        button->control.VerticalAlignment(xaml::VerticalAlignment::Center);
        row.row.Children().Append(button->control);
      }
    }
    auto& row = *entry;
    SetText(row.title, session.title);
    SetText(row.detail, session.detail);
    Show(row.detail, !session.detail.empty());
    Accessible(row.open, std::wstring(open_text) + L": " +
                             std::wstring(winrt::to_hstring(session.title)));
    SetButtonText(*row.resume, resume_text);
    SetButtonText(*row.archive, archive_text);
    SetButtonText(*row.remove, delete_text);
    Show(row.resume->control,
         session.flags.Has(AgentSessionFlag::kRecoverable) &&
             !session.flags.Has(AgentSessionFlag::kActive) &&
             state.host.flags.Has(AgentStateFlag::kHistoryEnabled));
    row.open.IsEnabled(!session.flags.Has(AgentSessionFlag::kActive));
  }
  if (order != session_order_) {
    sessions_.Children().Clear();
    for (const auto id : order)
      sessions_.Children().Append(session_rows_.at(id)->row);
    session_order_ = std::move(order);
  }
  Show(empty_, session_order_.empty());
  Show(sessions_scroll_, !session_order_.empty());
}

void AgentPanel::RenderHistory(const AgentVm& vm, UiTextView text) {
  const auto& state = *vm.state;
  const bool ready = state.host.availability == AgentAvailability::kReady;
  if (vm.history.empty() || !ready) {
    column_ = {};
    return;
  }
  for (auto it = history_rows_.begin(); it != history_rows_.end();) {
    const auto* session = FindSession(state, it->first);
    if (session && !session->flags.Has(AgentSessionFlag::kArchived)) {
      ++it;
      continue;
    }
    it = history_rows_.erase(it);
  }
  const auto resume_text = NativeText(UiText::kAgentResume, text);
  const auto archive_text = NativeText(UiText::kAgentArchive, text);
  const auto delete_text = NativeText(UiText::kAgentDelete, text);
  std::vector<AgentSessionId> order;
  for (const auto& session : state.sessions) {
    if (session.flags.Has(AgentSessionFlag::kArchived))
      continue;
    order.push_back(session.id);
    auto& entry = history_rows_[session.id];
    const auto id = session.id;
    if (!entry) {
      entry = std::make_unique<HistoryRow>();
      auto& row = *entry;
      row.button = QuietButton(context_.brushes);
      row.button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
      row.button.HorizontalContentAlignment(xaml::HorizontalAlignment::Left);
      row.button.Height(kAgent.history_row_height);
      row.button.Padding(
          {kTokens.spacing.tab_padding, 0, kTokens.spacing.tab_padding, 0});
      row.title = Label(L"", kTokens.type.size);
      row.button.Content(row.title);
      row.clicked =
          row.button.Click(winrt::auto_revoke, [this, id](auto&&, auto&&) {
            Act(AgentActionKind::kOpenSession, id.value);
          });
      row.menu = controls::MenuFlyout();
      row.menu.AreOpenCloseAnimationsEnabled(false);
      row.resume = controls::MenuFlyoutItem();
      row.archive = controls::MenuFlyoutItem();
      row.remove = controls::MenuFlyoutItem();
      row.resume.Icon(context_.icons.Path(IconRole::kPlay, kAgent.icon_size));
      row.archive.Icon(
          context_.icons.Path(IconRole::kArchive, kAgent.icon_size));
      row.remove.Icon(context_.icons.Path(IconRole::kDelete, kAgent.icon_size));
      for (const auto& item : {row.resume, row.archive, row.remove})
        row.menu.Items().Append(item);
      row.resumed =
          row.resume.Click(winrt::auto_revoke, [this, id](auto&&, auto&&) {
            Act(AgentActionKind::kResumeSession, id.value);
          });
      row.archived =
          row.archive.Click(winrt::auto_revoke, [this, id](auto&&, auto&&) {
            Act(AgentActionKind::kArchiveSession, id.value, 1);
          });
      auto* owner = &row;
      row.removed = row.remove.Click(
          winrt::auto_revoke, [this, id, owner](auto&&, auto&&) {
            ConfirmDelete(1, id, owner->title.Text(), owner->button);
          });
      row.menu_opening = row.menu.Opening(
          winrt::auto_revoke,
          [this, owner, weak = std::weak_ptr{lifetime_}](auto&&, auto&&) {
            if (weak.expired() || owner->menu_density == context_.menu_density)
              return;
            SetNativeMenuDensity(owner->menu, context_.menu_density);
            owner->menu_density = context_.menu_density;
          });
      row.button.ContextFlyout(row.menu);
    }
    auto& row = *entry;
    SetText(row.title, session.title);
    SetToolTip(row.button, winrt::to_hstring(session.title));
    Accessible(row.button, winrt::to_hstring(session.title));
    row.resume.Text(resume_text);
    row.archive.Text(archive_text);
    row.remove.Text(delete_text);
    const bool active = session.flags.Has(AgentSessionFlag::kActive) ||
                        session.id == state.host.session;
    SetBrush(row.button, active ? media::Brush(context_.brushes.active)
                                : media::Brush(context_.brushes.transparent));
    row.title.Foreground(active ? context_.brushes.text
                                : context_.brushes.muted);
    Show(row.resume, session.flags.Has(AgentSessionFlag::kRecoverable) &&
                         !active &&
                         state.host.flags.Has(AgentStateFlag::kHistoryEnabled));
  }
  if (order != history_order_) {
    history_list_.Children().Clear();
    for (const auto id : order)
      history_list_.Children().Append(history_rows_.at(id)->button);
    history_order_ = std::move(order);
  }
  Show(recents_label_, !history_order_.empty());
}

void AgentPanel::RenderFooter(const AgentVm& vm, UiTextView text) {
  const auto& state = *vm.state;
  const bool ready = state.host.availability == AgentAvailability::kReady;
  const bool hero = vm.page && ready && !vm.transcript && !state.panel.history;
  Show(hero_, hero);
  Show(hero_history_, hero && vm.history.empty() && !state.sessions.empty());

  ReconcileRequests(state, text);
  Show(requests_, ready && !card_order_.empty());

  const bool consent = ready && state.panel.consent_pending && vm.provider;
  Show(consent_, consent);
  if (consent) {
    // The one place besides Settings that says how the provider runs.
    std::wstring detail;
    if (!vm.provider->flags.Has(AgentProviderFlag::kSandboxed))
      detail = NativeText(UiText::kAgentNotSandboxed, text);
    if (vm.provider->flags.Has(AgentProviderFlag::kWebAccess)) {
      if (!detail.empty())
        detail += L" · ";
      detail += NativeText(UiText::kAgentWebAccess, text);
    }
    if (!vm.provider->detail.empty()) {
      if (!detail.empty())
        detail += L". ";
      detail += winrt::to_hstring(vm.provider->detail);
    }
    SetText(consent_detail_, winrt::hstring(detail));
  }

  winrt::hstring error;
  if (state.panel.command_failed)
    error = NativeText(UiText::kAgentCommandFailed, text);
  SetText(error_, error);
  Show(error_, ready && !error.empty());

  ReconcileActivity(state);
  Show(activity_, ready && !activity_order_.empty());
  activity_.Header(winrt::box_value(
      winrt::hstring(std::wstring(activity_text_) + L" (" +
                     std::to_wstring(activity_order_.size()) + L")")));

  can_submit_ = ready &&
                state.host.flags.Has(AgentStateFlag::kHistoryEnabled) &&
                !state.panel.consent_pending && !state.Busy() &&
                (vm.live || (vm.provider && vm.provider->Usable() &&
                             state.host.flags.Has(AgentStateFlag::kCanStart)));
  Show(composer_, ready);
  prompt_.IsEnabled(ready);
  RenderComposer(vm, text);
  // Without the footer's content the panel is only its header.
  Show(islands_[kFooter].root, ready);
}

void AgentPanel::RenderComposer(const AgentVm& vm, UiTextView text) {
  const auto& state = *vm.state;
  const bool high_contrast = context_.brushes.high_contrast();
  // Dictation owns the prompt while listening; each update replaces it.
  if (state.panel.draft_serial != draft_serial_) {
    draft_serial_ = state.panel.draft_serial;
    const auto draft = winrt::to_hstring(state.panel.draft);
    if (prompt_.Text() != draft) {
      applying_draft_ = true;
      prompt_.Text(draft);
      prompt_.Select(static_cast<std::int32_t>(state.panel.draft_caret), 0);
      applying_draft_ = false;
    }
    Show(prompt_source_, state.panel.draft_from_render);
  }
  listening_ = vm.listening;
  const auto& microphone = vm.microphone;
  Show(microphone_->control, microphone.has_value());
  if (microphone) {
    SetButtonText(*microphone_, microphone->label.empty()
                                    ? NativeText(UiText::kAgentDictate, text)
                                    : winrt::to_hstring(microphone->label));
    if (microphone_->tooltip_text != microphone->tooltip) {
      microphone_->tooltip_text = microphone->tooltip;
      if (!microphone->tooltip.empty())
        SetToolTip(microphone_->control,
                   winrt::to_hstring(microphone->tooltip));
    }
    microphone_->control.IsEnabled(microphone->enabled && !state.Busy());
    SetBrush(microphone_->control,
             vm.listening ? media::Brush(context_.brushes.active)
                          : media::Brush(context_.brushes.transparent));
  }
  voice_.SetRadius(static_cast<float>(kTokens.radius.overlay -
                                      kTokens.overlay.border_width));
  voice_.Render(vm.listening, vm.voice_serial, vm.voice_level, dark_,
                context_.motion, high_contrast);

  // The permissions chip names the current access, like T3's mode.
  const auto bits = state.panel.permissions;
  std::wstring access;
  // Full-page chat offers every permission: its page tools use a work tab.
  for (std::size_t index = 0; index < kPermissions.size(); ++index) {
    if (!bits.Has(kPermissions[index]))
      continue;
    if (!access.empty())
      access += L", ";
    access += permission_names_[index];
  }
  const bool read_only = access.empty();
  const bool actions = bits.Has(AgentPermission::kActions);
  SetText(access_label_, read_only ? read_only_name_ : winrt::hstring(access));
  context_.icons.SetPathRole(access_glyph_,
                             read_only ? IconRole::kLock
                             : actions ? IconRole::kOptions
                                       : IconRole::kGlobe,
                             kAgent.icon_size - 2);
  // Docked, the chip keeps only its icon.
  Show(access_label_, vm.page);
  access_.IsEnabled(!vm.live);
  Show(context_tab_button_, context_tab_supported_);
  context_tab_button_.IsEnabled(
      !state.Busy() && !state.panel.consent_pending &&
      !state.host.flags.Has(AgentStateFlag::kSavedTranscript));
  const auto attached = std::ranges::find_if(
      context_tabs_,
      [this](const auto& tab) { return tab.first == context_tab_; });
  const auto attachment_title = attached == context_tabs_.end()
                                    ? winrt::hstring{}
                                    : winrt::to_hstring(attached->second);
  SetText(context_tab_label_, attachment_title);
  Show(context_tab_label_, vm.page && !attachment_title.empty());
  const auto attachment_label =
      attachment_title.empty()
          ? context_tab_name_
          : context_tab_remove_ + L" · " + attachment_title;
  SetToolTip(context_tab_button_, attachment_label);
  Accessible(context_tab_button_, attachment_label);
  SetBrush(context_tab_button_,
           context_tab_.value ? media::Brush(context_.brushes.active)
                              : media::Brush(context_.brushes.transparent));

  // The model button shows the selected provider's initial and model.
  const auto* provider = vm.provider;
  winrt::hstring label;
  if (provider) {
    const auto model =
        std::ranges::find(provider->models, vm.model, &AgentModel::id);
    label =
        model != provider->models.end()
            ? winrt::to_hstring(model->name.empty() ? model->id : model->name)
            : winrt::to_hstring(provider->name);
    if (model != provider->models.end())
      if (const auto* level = Level(*model, state.panel.reasoning))
        label =
            label + L" \u00B7 " +
            winrt::to_hstring(level->name.empty() ? level->id : level->name);
  }
  SetMark(picker_mark_,
          provider ? std::string_view(provider->icon) : std::string_view{},
          kAgent.icon_size);
  SetText(picker_label_, label);
  SetToolTip(picker_button_,
             provider ? winrt::to_hstring(provider->name) + L" · " + label
                      : NativeText(UiText::kAgentModel, text));
  Show(picker_button_, !state.providers.empty());
  Show(stop_->control, vm.live && state.Busy());
  UpdateSend();
}

// ----------------------------------------------------------------- picker

const AgentProvider* AgentPanel::PickerProvider() const noexcept {
  const auto found =
      std::ranges::find(providers_, picker_provider_, &AgentProvider::id);
  return found == providers_.end() ? nullptr : &*found;
}

const AgentModel* AgentPanel::SelectedModel() const noexcept {
  const auto provider =
      std::ranges::find(providers_, provider_, &AgentProvider::id);
  if (provider == providers_.end())
    return nullptr;
  const auto model =
      std::ranges::find(provider->models, model_, &AgentModel::id);
  return model == provider->models.end() ? nullptr : &*model;
}

void AgentPanel::RenderPickerReasoning() {
  const auto& brushes = context_.brushes;
  const auto* model = SelectedModel();
  const auto* shown = PickerProvider();
  const bool visible =
      model && !model->reasoning.empty() && shown && shown->id == provider_;
  Show(reasoning_section_, visible);
  reasoning_levels_.Children().Clear();
  reasoning_rows_.clear();
  if (!visible)
    return;
  const auto* current = Level(*model, reasoning_);
  const auto selected = context_.brushes.For(Color{Palette().card});
  for (const auto& level : model->reasoning) {
    auto& row = reasoning_rows_.emplace_back();
    row.button = QuietButton(brushes);
    row.button.Padding({10, 4, 10, 4});
    SetChromeCorners(row.button, UniformCorners(kAgent.inner_radius - 2));
    const auto name =
        winrt::to_hstring(level.name.empty() ? level.id : level.name);
    auto label = Label(name, kAgent.detail_size);
    const bool chosen = &level == current;
    if (chosen)
      label.FontWeight(kSemiBold);
    row.button.Content(label);
    row.button.Background(chosen ? media::Brush(selected)
                                 : media::Brush(brushes.transparent));
    row.button.IsEnabled(!turn_busy_);
    Accessible(row.button, name);
    const auto id = level.id;
    row.clicked =
        row.button.Click(winrt::auto_revoke, [this, id](auto&&, auto&&) {
          reasoning_ = id;
          Act(AgentActionKind::kSelectReasoning, 0, 0, id);
          RenderPickerReasoning();
        });
    reasoning_levels_.Children().Append(row.button);
  }
}

void AgentPanel::ShowPicker(const xaml::FrameworkElement& anchor) {
  if (!anchor)
    return;
  try {
    const auto& brushes = context_.brushes;
    const auto theme = context_.brushes.element_theme();
    const bool shadows = brushes.show_shadows();
    if (!picker_style_ || theme != picker_theme_ ||
        shadows != picker_shadows_) {
      picker_theme_ = theme;
      picker_shadows_ = shadows;
      picker_style_ =
          xaml::Style(winrt::xaml_typename<controls::FlyoutPresenter>());
      const auto setters = picker_style_.Setters();
      setters.Append(xaml::Setter(
          controls::FlyoutPresenter::IsDefaultShadowEnabledProperty(),
          winrt::box_value(shadows)));
      setters.Append(
          xaml::Setter(xaml::FrameworkElement::RequestedThemeProperty(),
                       winrt::box_value(theme)));
      setters.Append(
          xaml::Setter(controls::Control::ForegroundProperty(), brushes.text));
      setters.Append(xaml::Setter(controls::Control::BackgroundProperty(),
                                  brushes.menu_background));
      setters.Append(xaml::Setter(controls::Control::BorderBrushProperty(),
                                  brushes.menu_border));
      setters.Append(xaml::Setter(
          controls::Control::BorderThicknessProperty(),
          winrt::box_value(UniformThickness(kTokens.menu.border_width))));
      setters.Append(
          xaml::Setter(controls::Control::CornerRadiusProperty(),
                       winrt::box_value(UniformCorners(kTokens.menu.radius))));
      setters.Append(xaml::Setter(
          controls::Control::PaddingProperty(),
          winrt::box_value(UniformThickness(kTokens.menu.padding))));
      picker_.FlyoutPresenterStyle(picker_style_);
    }
    picker_.SystemBackdrop(picker_material_.For(brushes.menu_backdrop_enabled(),
                                                brushes.menu_material(),
                                                brushes.dark()));
    controls::Primitives::FlyoutShowOptions options;
    options.Placement(
        controls::Primitives::FlyoutPlacementMode::TopEdgeAlignedLeft);
    ShowChromeFlyout(picker_, anchor, options);
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Could not open the agent model picker");
  }
}

xaml::UIElement AgentPanel::Mark(std::string_view key, double size) {
  const auto& marks = design::provider_icons::kMarks;
  const auto mark =
      std::ranges::find(marks, key, &design::provider_icons::Mark::key);
  if (key.empty() || mark == std::end(marks))
    return nullptr;
  controls::Canvas canvas;
  canvas.Width(mark->width);
  canvas.Height(mark->height);
  for (const auto& layer : mark->layers) {
    const auto markup = std::format(
        LR"(<Path xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" Data="{}" />)",
        layer.data);
    const auto path =
        xaml::Markup::XamlReader::Load(markup).as<xaml::Shapes::Path>();
    const auto color = dark_ ? layer.dark : layer.light;
    path.StrokeThickness(0);
    path.Fill(color && !context_.brushes.high_contrast()
                  ? media::Brush(context_.brushes.For(Color{color}))
                  : media::Brush(context_.brushes.text));
    controls::Canvas::SetLeft(path, -mark->x);
    controls::Canvas::SetTop(path, -mark->y);
    canvas.Children().Append(path);
  }
  controls::Viewbox box;
  box.Width(size);
  box.Height(size);
  box.Stretch(media::Stretch::Uniform);
  box.Child(canvas);
  return box;
}

void AgentPanel::SetMark(MarkHost& host, std::string_view key, double size) {
  if (host.key == key && host.dark == dark_ &&
      (key.empty() || host.host.Child()))
    return;
  host.key = key;
  host.dark = dark_;
  try {
    host.host.Child(Mark(key, size));
  } catch (...) {
    host.host.Child(nullptr);
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Could not draw an agent provider mark");
  }
  Show(host.host, static_cast<bool>(host.host.Child()));
}

void AgentPanel::RenderPickerProviders() {
  const auto& brushes = context_.brushes;
  // Rebuilt on each open: the rail is rarely shown and carries the marks.
  picker_providers_.Children().Clear();
  provider_rows_.clear();
  provider_rows_.resize(providers_.size());
  for (std::size_t index = 0; index < providers_.size(); ++index) {
    const auto& provider = providers_[index];
    auto& row = provider_rows_[index];
    row.button = QuietButton(brushes);
    row.button.Width(kAgent.button_size + 4);
    row.button.Height(kAgent.button_size + 4);
    row.button.Padding(UniformThickness(0));
    row.button.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    auto content = Grid();
    content.Width(kAgent.button_size + 4);
    content.Height(kAgent.button_size + 4);
    xaml::UIElement mark{nullptr};
    try {
      mark = Mark(provider.icon, kAgent.icon_size + 4);
    } catch (...) {
      mark = nullptr;
    }
    if (!mark) {
      auto initial = Label(Initial(provider.name), kAgent.body_size);
      initial.FontWeight(kSemiBold);
      mark = initial;
    }
    const auto element = mark.as<xaml::FrameworkElement>();
    element.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    element.VerticalAlignment(xaml::VerticalAlignment::Center);
    content.Children().Append(mark);
    const bool shown = provider.id == picker_provider_;
    // T3's selection bar on the rail's inner edge.
    controls::Border bar;
    bar.Width(3);
    bar.Height(kAgent.icon_size + 2);
    SetChromeCorners(bar, UniformCorners(1.5));
    bar.Background(selection_);
    bar.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    bar.VerticalAlignment(xaml::VerticalAlignment::Center);
    bar.Margin({0, 0, -kAgent.row_gap / 2, 0});
    bar.Visibility(shown ? xaml::Visibility::Visible
                         : xaml::Visibility::Collapsed);
    content.Children().Append(bar);
    row.button.Content(content);
    SetBrush(row.button, shown ? media::Brush(brushes.hover)
                               : media::Brush(brushes.transparent));
    row.button.Opacity(provider.Usable() ? 1.0 : 0.55);
    // A running session keeps its provider.
    row.button.IsEnabled(!live_ || provider.id == provider_);
    const auto tooltip = provider.status.empty()
                             ? winrt::to_hstring(provider.name)
                             : winrt::to_hstring(provider.name) + L": " +
                                   winrt::to_hstring(provider.status);
    SetToolTip(row.button, tooltip);
    Accessible(row.button, tooltip);
    row.clicked = row.button.Click(winrt::auto_revoke,
                                   [this, id = provider.id](auto&&, auto&&) {
                                     picker_provider_ = id;
                                     if (!picker_search_.Text().empty())
                                       picker_search_.Text(L"");
                                     RenderPickerProviders();
                                     RenderPickerModels();
                                   });
    picker_providers_.Children().Append(row.button);
  }
}

void AgentPanel::RenderPickerModels() {
  const auto& brushes = context_.brushes;
  RenderPickerReasoning();
  picker_models_.Children().Clear();
  model_rows_.clear();
  const auto* provider = PickerProvider();
  if (!provider) {
    Show(picker_status_, false);
    SetText(picker_empty_, no_models_text_);
    Show(picker_empty_, true);
    return;
  }
  const bool usable = provider->Usable();
  SetText(picker_status_,
          usable ? std::string_view{} : std::string_view(provider->status));
  Show(picker_status_, !usable && !provider->status.empty());
  const auto query = Lower(picker_search_.Text());
  for (const auto& model : provider->models) {
    const auto name =
        winrt::to_hstring(model.name.empty() ? model.id : model.name);
    if (!query.empty() && Lower(name).find(query) == std::wstring::npos &&
        Lower(winrt::to_hstring(model.id)).find(query) == std::wstring::npos)
      continue;
    auto& row = model_rows_.emplace_back();
    row.button = QuietButton(brushes);
    row.button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    row.button.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    row.button.MinHeight(kAgent.picker_row_height);
    row.button.Padding({8, 4, 8, 4});
    auto content = Grid();
    content.ColumnSpacing(10);
    AddColumn(content, kAgent.icon_size, xaml::GridUnitType::Pixel);
    AddColumn(content, 1, xaml::GridUnitType::Star);
    AddColumn(content, 0, xaml::GridUnitType::Auto);
    xaml::UIElement mark{nullptr};
    try {
      mark = Mark(provider->icon, kAgent.icon_size);
    } catch (...) {
      mark = nullptr;
    }
    if (mark)
      content.Children().Append(mark);
    auto title = Label(name, kTokens.type.size_large);
    title.VerticalAlignment(xaml::VerticalAlignment::Center);
    Grid::SetColumn(title, 1);
    content.Children().Append(title);
    const bool selected = provider->id == provider_ && model.id == model_;
    if (selected) {
      auto check = context_.icons.Path(IconRole::kCheck, kAgent.detail_size);
      check.Foreground(brushes.muted);
      check.VerticalAlignment(xaml::VerticalAlignment::Center);
      Grid::SetColumn(check, 2);
      content.Children().Append(check);
    }
    row.button.Content(content);
    row.button.IsEnabled(usable && !turn_busy_ &&
                         (!live_ || provider->id == provider_));
    SetToolTip(row.button,
               model.name.empty() || model.name == model.id
                   ? name
                   : name + L" (" + winrt::to_hstring(model.id) + L")");
    Accessible(row.button, name);
    const auto provider_id = provider->id;
    const auto model_id = model.id;
    row.clicked = row.button.Click(
        winrt::auto_revoke, [this, provider_id, model_id](auto&&, auto&&) {
          PickModel(provider_id, model_id);
        });
    picker_models_.Children().Append(row.button);
  }
  SetText(picker_empty_, no_models_text_);
  Show(picker_empty_, model_rows_.empty() && usable);
}

void AgentPanel::PickModel(AgentProviderId provider, std::string_view model) {
  // A session keeps its provider; its model can change between turns.
  if (turn_busy_ || (live_ && provider != provider_))
    return;
  // The host can publish synchronously; keep the model while selecting.
  const std::string chosen(model);
  try {
    picker_.Hide();
  } catch (...) {
  }
  if (provider != provider_)
    Act(AgentActionKind::kSelectProvider, provider.value);
  Act(AgentActionKind::kSelectModel, 0, 0, chosen);
}

void AgentPanel::PreviewPermission(std::optional<std::size_t> index) {
  for (std::size_t item = 0; item < permissions_.size(); ++item) {
    const bool on = permission_bits_.Has(kPermissions[item]);
    if (Checked(permissions_[item]) != on)
      permissions_[item].IsChecked(on);
    // Permissions apply when a session starts.
    permissions_[item].IsEnabled(!live_);
  }
  if (index && *index < permissions_.size()) {
    SetText(permission_title_, permission_names_[*index]);
    SetText(permission_detail_, permission_details_[*index]);
    return;
  }
  std::wstring names, details;
  for (std::size_t item = 0; item < kPermissions.size(); ++item) {
    if (!permission_bits_.Has(kPermissions[item]))
      continue;
    if (!names.empty()) {
      names += L", ";
      details += L" ";
    }
    names += permission_names_[item];
    details += permission_details_[item];
  }
  SetText(permission_title_,
          names.empty() ? read_only_name_ : winrt::hstring(names));
  SetText(permission_detail_,
          details.empty() ? read_only_detail_ : winrt::hstring(details));
}

void AgentPanel::ReconcileRequests(const AgentState& state, UiTextView text) {
  for (auto it = cards_.begin(); it != cards_.end();) {
    if (std::ranges::find(state.requests, it->first, &AgentRequest::id) !=
        state.requests.end()) {
      ++it;
      continue;
    }
    it = cards_.erase(it);
  }
  const auto& palette = Palette();
  const media::Brush border =
      context_.brushes.high_contrast()
          ? media::Brush(context_.brushes.text)
          : media::Brush(context_.brushes.For(Color{palette.border}));
  std::vector<AgentRequestId> order;
  bool rebuilt = false;
  for (const auto& request : state.requests) {
    order.push_back(request.id);
    auto& entry = cards_[request.id];
    if (!entry || entry->kind != request.kind) {
      rebuilt = true;
      entry = std::make_unique<RequestCard>();
      auto& card = *entry;
      card.kind = request.kind;
      card.body = StackPanel();
      card.body.Spacing(kAgent.row_gap);
      card.title = Text(kAgent.body_size);
      card.title.FontWeight(kSemiBold);
      if (request.kind == AgentRequestKind::kSignIn) {
        auto lock = context_.icons.Path(IconRole::kLock, kAgent.icon_size);
        lock.Foreground(context_.brushes.muted);
        xaml::Automation::AutomationProperties::SetAccessibilityView(
            lock, xaml::Automation::Peers::AccessibilityView::Raw);
        card.body.Children().Append(lock);
      }
      card.detail = Text(kAgent.detail_size);
      card.target = Text(kAgent.detail_size, false);
      card.target.Foreground(context_.brushes.muted);
      card.target.IsTextSelectionEnabled(true);
      card.highlighted = Text(kAgent.detail_size);
      card.highlighted.Foreground(context_.brushes.muted);
      card.warning = Text(kAgent.detail_size);
      card.preview = controls::Expander();
      card.preview.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
      card.preview.HorizontalContentAlignment(
          xaml::HorizontalAlignment::Stretch);
      card.preview_text = Text(kAgent.detail_size);
      card.preview_text.IsTextSelectionEnabled(true);
      controls::ScrollViewer preview;
      preview.MaxHeight(kAgent.preview_max_height);
      preview.Content(card.preview_text);
      card.preview.Content(preview);
      card.buttons = StackPanel();
      card.buttons.Orientation(request.kind == AgentRequestKind::kSignIn
                                   ? controls::Orientation::Vertical
                                   : controls::Orientation::Horizontal);
      card.buttons.HorizontalAlignment(xaml::HorizontalAlignment::Right);
      card.buttons.Spacing(kAgent.row_gap);
      for (const auto& element :
           {xaml::UIElement(card.title), xaml::UIElement(card.detail),
            xaml::UIElement(card.target), xaml::UIElement(card.highlighted),
            xaml::UIElement(card.warning), xaml::UIElement(card.preview),
            xaml::UIElement(card.buttons)})
        card.body.Children().Append(element);
      card.card = controls::Border();
      card.card.Padding(UniformThickness(kAgent.padding));
      SetChromeCorners(card.card, UniformCorners(kAgent.inner_radius));
      card.card.BorderThickness(UniformThickness(kAgent.border_width));
      card.card.Child(card.body);
      struct Choice {
        UiText label;
        AgentDecision decision;
        bool accent;
      };
      std::vector<Choice> choices;
      switch (request.kind) {
        case AgentRequestKind::kAction:
        default:
          choices = {
              {UiText::kAgentDeny, AgentDecision::kDeny, false},
              {UiText::kAgentAllowOnce, AgentDecision::kAllowOnce, true}};
          break;
        case AgentRequestKind::kSignIn:
          choices = {
              {UiText::kAgentDeny, AgentDecision::kDeny, false},
              {UiText::kAgentAllowInChat, AgentDecision::kAllowSiteInChat,
               false},
              {UiText::kAgentAllowOnce, AgentDecision::kAllowOnce, true}};
          break;
        case AgentRequestKind::kNavigation:
          choices = {
              {UiText::kAgentDeny, AgentDecision::kDeny, false},
              {UiText::kAgentAlwaysAllow, AgentDecision::kAlwaysAllowSite,
               false},
              {UiText::kAgentAllowOnce, AgentDecision::kAllowOnce, true}};
          break;
        case AgentRequestKind::kHandoff:
          choices = {{UiText::kAgentStop, AgentDecision::kDeny, false},
                     {UiText::kAgentContinue, AgentDecision::kAllowOnce, true}};
          break;
        case AgentRequestKind::kFirstContext:
          choices = {{UiText::kAgentCancel, AgentDecision::kDeny, false},
                     {UiText::kAgentShare, AgentDecision::kAllowOnce, true}};
          break;
      }
      for (const auto& choice : choices) {
        auto button = TextButton(choice.accent);
        button.Tag(winrt::box_value(static_cast<std::uint32_t>(choice.label)));
        card.buttons.Children().Append(button);
        const auto id = request.id;
        const auto decision = choice.decision;
        auto* owner = &card;
        card.clicks.push_back(button.Click(
            winrt::auto_revoke, [this, id, decision, owner](auto&&, auto&&) {
              if (owner->decided)
                return;
              // One decision per request; the host removes the card.
              owner->decided = true;
              for (const auto& action : owner->actions)
                action.IsEnabled(false);
              Act(AgentActionKind::kRequestDecision, id.value,
                  std::to_underlying(decision));
            }));
        card.actions.push_back(button);
      }
    }
    auto& card = *entry;
    SetBrush(card.card, context_.brushes.For(Color{palette.card}));
    if (card.card.BorderBrush() != border)
      card.card.BorderBrush(border);
    const auto title =
        request.title.empty() && request.kind == AgentRequestKind::kHandoff
            ? NativeText(UiText::kAgentHandoff, text)
        : request.title.empty() &&
                request.kind == AgentRequestKind::kFirstContext
            ? NativeText(UiText::kAgentFirstContext, text)
            : winrt::to_hstring(request.title);
    SetText(card.title, title);
    SetText(card.detail, request.detail);
    Show(card.detail, !request.detail.empty());
    SetText(card.target, request.target);
    Show(card.target, !request.target.empty());
    SetText(card.highlighted, NativeText(UiText::kAgentHighlighted, text));
    Show(card.highlighted, request.flags.Has(AgentRequestFlag::kHighlighted));
    const bool user_content = request.flags.Has(AgentRequestFlag::kUserContent);
    if (user_content) {
      SetText(card.warning,
              state.host.user_content_warning.empty()
                  ? winrt::hstring(user_content_)
                  : winrt::to_hstring(state.host.user_content_warning));
      card.warning.Foreground(context_.brushes.For(Color{palette.warning}));
    }
    Show(card.warning, user_content);
    const bool preview = request.kind == AgentRequestKind::kFirstContext &&
                         !request.preview.empty();
    Show(card.preview, preview);
    if (preview) {
      card.preview.Header(
          winrt::box_value(NativeText(UiText::kAgentFirstContext, text)));
      SetText(card.preview_text, request.preview);
    }
    for (const auto& button : card.actions) {
      const auto label =
          static_cast<UiText>(winrt::unbox_value<std::uint32_t>(button.Tag()));
      button.Content(winrt::box_value(NativeText(label, text)));
      if (label == UiText::kAgentAlwaysAllow)
        Show(button, request.flags.Has(AgentRequestFlag::kCanAlwaysAllow));
      if (label == UiText::kAgentAllowInChat)
        Show(button, request.flags.Has(AgentRequestFlag::kCanAllowInChat));
    }
  }
  if (rebuilt || order != card_order_) {
    requests_.Children().Clear();
    for (const auto id : order)
      requests_.Children().Append(cards_.at(id)->card);
    card_order_ = std::move(order);
  }
}

void AgentPanel::ReconcileActivity(const AgentState& state) {
  const auto prefix =
      activity_order_.size() <= state.activity.size() &&
      std::ranges::equal(
          activity_order_,
          std::span(state.activity).first(activity_order_.size()), {}, {},
          &AgentActivity::id);
  if (!prefix) {
    activity_list_.Children().Clear();
    activity_order_.clear();
    std::erase_if(activity_rows_, [&](const auto& entry) {
      return std::ranges::find(state.activity, entry.first,
                               &AgentActivity::id) == state.activity.end();
    });
  }
  for (std::size_t index = 0; index < state.activity.size(); ++index) {
    const auto& item = state.activity[index];
    auto& row = activity_rows_[item.id];
    if (!row.row) {
      row.row = Grid();
      row.row.ColumnSpacing(kAgent.row_gap);
      AddColumn(row.row, 0, xaml::GridUnitType::Auto);
      AddColumn(row.row, 1, xaml::GridUnitType::Star);
      row.glyph = context_.icons.Path(IconRole::kCheck, kAgent.detail_size);
      row.ring = controls::ProgressRing();
      row.ring.Width(kAgent.detail_size);
      row.ring.Height(kAgent.detail_size);
      row.ring.MinWidth(0);
      row.ring.MinHeight(0);
      row.text = Text(kAgent.detail_size);
      Grid::SetColumn(row.text, 1);
      row.row.Children().Append(row.glyph);
      row.row.Children().Append(row.ring);
      row.row.Children().Append(row.text);
    }
    const bool running = item.state == AgentActivityState::kRunning;
    if (row.ring.IsActive() != running)
      row.ring.IsActive(running);
    Show(row.ring, running);
    Show(row.glyph, !running);
    if (!running)
      context_.icons.SetPathRole(
          row.glyph,
          item.state == AgentActivityState::kDone     ? IconRole::kCheck
          : item.state == AgentActivityState::kFailed ? IconRole::kWarning
                                                      : IconRole::kClose,
          kAgent.detail_size);
    SetText(row.text, item.description.empty()
                          ? std::string_view(item.tool)
                          : std::string_view(item.description));
    if (index >= activity_order_.size()) {
      activity_list_.Children().Append(row.row);
      activity_order_.push_back(item.id);
    }
  }
}

// ----------------------------------------------------------------- layout

void AgentPanel::Relayout() {
  if (!open_ || panel_.empty())
    return;
  // The full-page chat fills the page card, which draws no outline.
  const float edge =
      page_ && !context_.brushes.high_contrast() ? 0.0f : kAgent.border_width;
  const auto width =
      static_cast<float>(std::max(0.0f, panel_.width - 2 * edge));
  const winrt::Windows::Foundation::Size available{
      width, std::numeric_limits<float>::infinity()};
  header_.Measure(available);
  const float header = std::ceil(header_.DesiredSize().Height + 2 * edge);
  float footer = 0;
  if (islands_[kFooter].root.Visibility() == xaml::Visibility::Visible) {
    footer_.Measure(available);
    footer = std::ceil(footer_.DesiredSize().Height + 2 * edge);
  }
  AgentPanelParts parts;
  if (page_ && footer > 0 && !transcript_ && !history_open_) {
    // Before a transcript the heading and prompt card form one block at
    // pageCenter of the free height, never over the header's buttons.
    const float free = std::max(0.0f, panel_.height - footer);
    const float split =
        std::clamp(free * kAgent.page_center, std::min(header, free), free);
    parts.top = {panel_.x, panel_.y, panel_.width, split};
    parts.bottom = {panel_.x, panel_.y + split, panel_.width,
                    panel_.height - split};
  } else {
    parts = SplitAgentPanel(panel_, header, footer, transcript_);
  }
  const double radius = radius_;
  const bool apart = !parts.transcript.empty();
  const bool joined = footer > 0 && !apart;
  // The surface draws the outline; the islands only clip to its corners.
  const auto none = UniformThickness(0);
  PlaceSurface();
  Place(islands_[kHeader], parts.top,
        {radius, radius, joined ? 0.0 : radius, joined ? 0.0 : radius}, none);
  if (footer > 0)
    Place(islands_[kFooter], parts.bottom,
          {apart ? radius : 0.0, apart ? radius : 0.0, radius, radius}, none);
  else
    HideIsland(islands_[kFooter]);
  if (!column_.empty())
    Place(islands_[kHistory], column_, UniformCorners(radius), none);
  else
    HideIsland(islands_[kHistory]);
  if (header != reported_header_ || footer != reported_footer_) {
    reported_header_ = header;
    reported_footer_ = footer;
    context_.delegate.OnAgentPanelMeasured(header, footer);
  }
}

void AgentPanel::Place(Island& island,
                       Rect client,
                       const xaml::CornerRadius& corners,
                       const xaml::Thickness& border) {
  if (client.empty() || !std::isfinite(scale_) || scale_ <= 0) {
    HideIsland(island);
    return;
  }
  island.hide.BeforeShow();
  island.client = client;
  if (island.frame.CornerRadius() != corners) {
    SetChromeCorners(island.frame, corners);
    SetChromeCorners(island.backdrop, corners);
  }
  if (island.frame.BorderThickness() != border)
    island.frame.BorderThickness(border);
  const auto px = [this](float value) {
    return static_cast<std::int32_t>(std::lround(value * scale_));
  };
  const auto left = px(client.x), top = px(client.y);
  const winrt::Windows::Graphics::RectInt32 bounds{
      left, top, std::max(1, px(client.right()) - left),
      std::max(1, px(client.bottom()) - top)};
  if (island.bounds != bounds) {
    island.source.SiteBridge().MoveAndResize(bounds);
    island.bounds = bounds;
  }
  if (!island.visible) {
    island.source.SiteBridge().Show();
    island.visible = true;
  }
}

void AgentPanel::HideIsland(Island& island) noexcept try {
  if (!island.source || !island.visible)
    return;
  island.visible = false;
  const auto bridge = island.source.SiteBridge();
  const HWND window =
      winrt::Microsoft::UI::GetWindowFromWindowId(bridge.WindowId());
  // Hand keyboard focus back before the island leaves.
  ReleaseFocus(window, nullptr, parent_);
  island.hide.Hide(window, island.root.DispatcherQueue(),
                   [bridge] { bridge.Hide(); });
} catch (...) {
  platform::WriteDefaultLog(LogLevel::kWarning,
                            "Agent panel island could not hide");
}

void AgentPanel::BuildSurface() {
  static const bool registered = [] {
    WNDCLASSEXW info{sizeof(info)};
    info.lpfnWndProc = SurfaceProc;
    info.hInstance = GetModuleHandleW(nullptr);
    info.lpszClassName = kSurfaceClass;
    return RegisterClassExW(&info) != 0 ||
           GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
  }();
  winrt::check_bool(registered);
  // Disabled and below the browser's compositor window: it is seen only
  // where the browser leaves its frame transparent, and never hit.
  surface_.host = CreateWindowExW(
      WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOPARENTNOTIFY, kSurfaceClass, L"",
      WS_CHILD | WS_DISABLED | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 0, 0,
      parent_, nullptr, GetModuleHandleW(nullptr), nullptr);
  winrt::check_bool(surface_.host != nullptr);
  surface_.root = Grid();
  surface_.root.IsHitTestVisible(false);
  surface_.root.FlowDirection(xaml::FlowDirection::LeftToRight);
  surface_.backdrop = controls::SystemBackdropElement();
  surface_.frame = controls::Border();
  surface_.divider = controls::Border();
  surface_.divider.Width(kAgent.border_width);
  surface_.divider.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  surface_.divider.Visibility(xaml::Visibility::Collapsed);
  surface_.root.Children().Append(surface_.backdrop);
  surface_.root.Children().Append(surface_.frame);
  surface_.root.Children().Append(surface_.divider);
  xaml::Hosting::DesktopWindowXamlSource source;
  source.Initialize(winrt::Microsoft::UI::GetWindowIdFromWindow(surface_.host));
  source.Content(surface_.root);
  surface_.source = source;
  source.SiteBridge().Hide();
}

void AgentPanel::PlaceSurface() {
  Rect client = panel_;
  if (!column_.empty()) {
    const float left = std::min(client.x, column_.x);
    const float top = std::min(client.y, column_.y);
    client = {left, top, std::max(client.right(), column_.right()) - left,
              std::max(client.bottom(), column_.bottom()) - top};
  }
  if (!surface_.source || client.empty() || !std::isfinite(scale_) ||
      scale_ <= 0) {
    HideSurface();
    return;
  }
  const auto corners = UniformCorners(radius_);
  if (surface_.frame.CornerRadius() != corners) {
    SetChromeCorners(surface_.frame, corners);
    SetChromeCorners(surface_.backdrop, corners);
  }
  const auto edge = UniformThickness(kAgent.border_width);
  if (surface_.frame.BorderThickness() != edge)
    surface_.frame.BorderThickness(edge);
  // On the full-page chat a line halves the gap between history and chat.
  Show(surface_.divider, !column_.empty());
  if (!column_.empty()) {
    const float at = column_.x < panel_.x ? (column_.right() + panel_.x) / 2
                                          : (panel_.right() + column_.x) / 2;
    const xaml::Thickness margin{at - client.x - kAgent.border_width / 2.0, 0,
                                 0, 0};
    if (surface_.divider.Margin() != margin)
      surface_.divider.Margin(margin);
  }
  const auto px = [this](float value) {
    return static_cast<std::int32_t>(std::lround(value * scale_));
  };
  const auto left = px(client.x), top = px(client.y);
  const winrt::Windows::Graphics::RectInt32 bounds{
      left, top, std::max(1, px(client.right()) - left),
      std::max(1, px(client.bottom()) - top)};
  try {
    if (surface_.bounds != bounds || !surface_.visible) {
      SetWindowPos(surface_.host, HWND_BOTTOM, bounds.X, bounds.Y, bounds.Width,
                   bounds.Height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
      surface_.source.SiteBridge().MoveAndResize(
          {0, 0, bounds.Width, bounds.Height});
      surface_.bounds = bounds;
    }
    if (!surface_.visible) {
      surface_.source.SiteBridge().Show();
      surface_.visible = true;
    }
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Agent panel surface could not be placed");
  }
}

void AgentPanel::HideSurface() noexcept try {
  if (!surface_.visible)
    return;
  surface_.visible = false;
  surface_.source.SiteBridge().Hide();
  ShowWindow(surface_.host, SW_HIDE);
} catch (...) {
  platform::WriteDefaultLog(LogLevel::kWarning,
                            "Agent panel surface could not hide");
}

void AgentPanel::Close() noexcept {
  if (!open_)
    return;
  open_ = false;
  focus_pending_ = false;
  shimmer_.Stop();
  fade_.Stop();
  voice_.Stop();
  try {
    for (auto& confirm : confirms_)
      confirm.flyout.Hide();
    picker_.Hide();
    context_tab_menu_.Hide();
  } catch (...) {
  }
  for (auto& island : islands_)
    HideIsland(island);
  HideSurface();
  reported_header_ = reported_footer_ = -1;
}

void AgentPanel::Raise() noexcept try {
  for (auto& island : islands_)
    if (island.visible) {
      island.input.Raise();
      island.source.SiteBridge().MoveInZOrderAtTop();
    }
} catch (...) {
  platform::WriteDefaultLog(LogLevel::kWarning,
                            "Agent panel could not be raised");
}

// ---------------------------------------------------------------- composer

void AgentPanel::UpdateSend() {
  const bool has_text = !prompt_.Text().empty();
  send_->control.IsEnabled(can_submit_ && has_text);
}

void AgentPanel::Submit() {
  if (!can_submit_)
    return;
  const auto text = winrt::to_string(prompt_.Text());
  if (text.find_first_not_of(" \t\r\n") == std::string::npos)
    return;
  prompt_.Text(L"");
  Act(AgentActionKind::kSubmit, 0, 0, text);
}

void AgentPanel::ToggleDictation() {
  if (listening_) {
    Act(AgentActionKind::kDictate, 0, 0);
    return;
  }
  const auto text = winrt::to_string(prompt_.Text());
  const auto start = static_cast<std::uint64_t>(
      std::max<std::int32_t>(0, prompt_.SelectionStart()));
  const auto end = start + static_cast<std::uint64_t>(std::max<std::int32_t>(
                               0, prompt_.SelectionLength()));
  Act(AgentActionKind::kDictate, (start << 32) | end, 1, text);
  FocusComposer();
}

void AgentPanel::ConfirmDelete(std::size_t list,
                               AgentSessionId id,
                               const winrt::hstring& title,
                               const xaml::FrameworkElement& anchor) {
  auto& confirm = confirms_[std::min(list, confirms_.size() - 1)];
  confirm_session_ = id;
  confirm.text.Text(title);
  try {
    ShowChromeFlyout(confirm.flyout, anchor);
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Could not confirm deleting an agent session");
  }
}

void AgentPanel::FocusComposer() {
  if (!focus_pending_ || !open_ || !prompt_.IsLoaded() ||
      prompt_.Visibility() != xaml::Visibility::Visible ||
      composer_.Visibility() != xaml::Visibility::Visible ||
      !islands_[kFooter].visible)
    return;
  try {
    // WinUI can focus the TextBox in XAML before its desktop island has
    // keyboard focus. Enter the island on the explicit composer request.
    auto& source = islands_[kFooter].source;
    if (!source.HasFocus()) {
      source.NavigateFocus(xaml::Hosting::XamlSourceFocusNavigationRequest(
          xaml::Hosting::XamlSourceFocusNavigationReason::Restore));
    }
    if (prompt_.Focus(xaml::FocusState::Programmatic))
      focus_pending_ = false;
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Could not focus the agent prompt");
  }
}

}  // namespace kr::win
