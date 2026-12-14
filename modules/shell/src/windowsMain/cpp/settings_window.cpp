#include "settings_window.hpp"

#include <microsoft.ui.xaml.window.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Windows.System.h>

#include <algorithm>
#include <cmath>
#include <limits>

#include "icon_view.hpp"
#include "krypton/ui/platform/platform.hpp"
#include "native_appearance.hpp"
#include "native_input.hpp"
#include "settings_containers.hpp"

namespace kr::win {
SettingsWindow::SettingsWindow(HWND owner, ViewContext& context)
    : owner_(owner), context_(context) {}

namespace {
constexpr std::array kLinkOptions{LayoutOption::kQuickWindowGlobalShortcut,
                                  LayoutOption::kQuickWindowForExternalLinks,
                                  LayoutOption::kGlanceShiftClick,
                                  LayoutOption::kGlanceCrossSite};
constexpr std::array kLinkLabels{
    UiText::kSettingsQuickWindowGlobalShortcut, UiText::kSettingsQuickWindow,
    UiText::kSettingsGlanceShiftClick, UiText::kSettingsGlanceCrossSite};
}  // namespace

const xaml::DataTemplate& SettingsStyle::DropdownText() const {
  if (!dropdown_text) {
    // WinUI uses the item template for the selected value too. The faceplate
    // constrains the text, while the popup can measure its natural width.
    dropdown_text =
        xaml::Markup::XamlReader::Load(
            LR"(<DataTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation">
              <TextBlock Text="{Binding}" TextTrimming="CharacterEllipsis"
                         VerticalAlignment="Center"/>
            </DataTemplate>)")
            .as<xaml::DataTemplate>();
  }
  return dropdown_text;
}

void SettingsStyle::Dropdown(const controls::ComboBox& control) const {
  BindInterfaceFont(control, InterfaceFontDefault::kSettings);
  control.Width(kTokens.settings.dropdown_width);
  control.MaxDropDownHeight(kTokens.settings.dropdown_max_height);
  control.HorizontalAlignment(xaml::HorizontalAlignment::Right);
  control.ItemTemplate(DropdownText());
}

controls::ComboBoxItem SettingsStyle::DropdownItem() const {
  controls::ComboBoxItem item;
  item.ContentTemplate(DropdownText());
  return item;
}

SettingsWindow::~SettingsWindow() {
  input_target_.Reset();
  fade_.Stop();
  lifetime_.reset();
  activated_.revoke();
  selected_.revoke();
  invoked_.revoke();
  double_tapped_.clear();
  pane_opened_.revoke();
  pane_closed_.revoke();
  display_changed_.revoke();
  key_.revoke();
  fallback_key_.revoke();
  searched_.revoke();
  submitted_.revoke();
  resized_.revoke();
  try {
    if (closing_registered_)
      app_window_.Closing(closing_);
    if (window_)
      window_.Close();
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Settings window could not close");
  }
}

void SettingsWindow::Build() {
  if (window_)
    return;
  // The module runtime already owns the one process-wide XAML Application.
  window_ = xaml::Window();
  window_.SystemBackdrop(media::MicaBackdrop());
  app_window_ = window_.AppWindow();
  app_window_.TitleBar().IconShowOptions(
      winrt::Microsoft::UI::Windowing::IconShowOptions::HideIconAndSystemMenu);
  HWND native = nullptr;
  winrt::check_hresult(
      window_.as<::IWindowNative>()->get_WindowHandle(&native));
  native_ = native;
  SetLastError(0);
  if (!SetWindowLongPtrW(native, GWLP_HWNDPARENT,
                         reinterpret_cast<LONG_PTR>(owner_)))
    winrt::check_bool(GetLastError() == 0);
  navigation_ = controls::NavigationView();
  navigation_.IsSettingsVisible(false);
  navigation_.IsBackButtonVisible(
      controls::NavigationViewBackButtonVisible::Collapsed);
  navigation_.PaneDisplayMode(controls::NavigationViewPaneDisplayMode::Auto);
  navigation_.OpenPaneLength(kTokens.settings.navigation_width);
  navigation_.CompactPaneLength(kTokens.settings.navigation_compact_width);
  navigation_.ExpandedModeThresholdWidth(kTokens.settings.expanded_threshold);
  navigation_.CompactModeThresholdWidth(kTokens.settings.compact_threshold);
  navigation_.IsTitleBarAutoPaddingEnabled(false);
  navigation_.IsPaneOpen(true);
  SetChromeFontSize(navigation_, kTokens.settings.body_size);
  root_ = controls::Grid();
  backdrop_.Root().Opacity(kTokens.settings.navigation_tint_opacity);
  root_.Children().Append(backdrop_.Root());
  root_.Children().Append(navigation_);
  content_background_ = style_.background;
  accent_ = media::SolidColorBrush();
  accent_text_ = media::SolidColorBrush();
  for (const auto key : {L"TextOnAccentFillColorPrimaryBrush",
                         L"TextOnAccentFillColorSecondaryBrush"})
    root_.Resources().Insert(winrt::box_value(key), accent_text_);
  BindInterfaceFont(navigation_, InterfaceFontDefault::kSettings);
  for (const auto key :
       {L"AccentFillColorDefaultBrush", L"AccentFillColorSecondaryBrush",
        L"AccentFillColorTertiaryBrush", L"SystemControlHighlightAccentBrush",
        L"NavigationViewSelectionIndicatorForeground",
        L"RadioButtonForegroundChecked", L"ComboBoxBorderBrushFocused",
        L"TextControlBorderBrushFocused"})
    root_.Resources().Insert(winrt::box_value(key), accent_);
  navigation_.Resources().Insert(
      winrt::box_value(L"NavigationViewExpandedPaneBackground"),
      context_.brushes.transparent);
  navigation_.Resources().Insert(
      winrt::box_value(L"NavigationViewContentBackground"),
      content_background_);
  search_ = controls::AutoSuggestBox();
  BindInterfaceFont(search_, InterfaceFontDefault::kSettings);
  search_.Margin(UniformThickness(kTokens.settings.search_margin));
  // A PathIcon copies an inherited Foreground into its shape and keeps the
  // previous theme's brush after a theme switch, so Settings icons take the
  // style brushes, which are recoloured in place.
  auto query_icon = context_.icons.Path(IconRole::kSearch,
                                        kTokens.settings.navigation_icon_size);
  query_icon.Foreground(style_.secondary);
  search_.QueryIcon(query_icon);
  navigation_.PaneFooter(search_);
  resized_ = root_.SizeChanged(winrt::auto_revoke,
                               [this](auto&&, auto&&) { Backdrop(); });
  searched_ = search_.TextChanged(
      winrt::auto_revoke,
      [this](auto&&, const controls::AutoSuggestBoxTextChangedEventArgs& args) {
        if (args.Reason() ==
            controls::AutoSuggestionBoxTextChangeReason::UserInput)
          Search();
      });
  submitted_ = search_.QuerySubmitted(
      winrt::auto_revoke,
      [this](auto&&,
             const controls::AutoSuggestBoxQuerySubmittedEventArgs& args) {
        std::uint32_t index = 0;
        if (args.ChosenSuggestion() &&
            (!suggestions_ ||
             !suggestions_.IndexOf(args.ChosenSuggestion(), index)))
          return;
        if (index >= results_.size())
          return;
        const auto entry = results_[index].entry;
        search_.IsSuggestionListOpen(false);
        focus_target_ = entry.label;
        context_.delegate.OnSettingsSectionSelected(entry.section);
        if (navigation_.DisplayMode() !=
            controls::NavigationViewDisplayMode::Expanded)
          navigation_.IsPaneOpen(false);
      });
  content_ = controls::StackPanel();
  content_.Spacing(kTokens.settings.section_gap);
  content_.MaxWidth(kTokens.settings.content_max_width);
  content_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  content_.Padding(
      {kTokens.settings.page_padding, kTokens.settings.page_top_padding,
       kTokens.settings.page_padding, kTokens.settings.page_padding});
  title_ = Label(L"", kTokens.settings.page_title_size);
  title_.FontWeight(kSemiBold);
  BindInterfaceFont(title_, InterfaceFontDefault::kSettings);
  title_.TextWrapping(xaml::TextWrapping::Wrap);
  title_.Foreground(style_.text);
  title_.Margin({kTokens.settings.row_inset, 0, 0, 0});

  content_.Children().Append(title_);
  description_ = Label(L"", kTokens.settings.body_size);
  BindInterfaceFont(description_, InterfaceFontDefault::kSettings);
  description_.TextWrapping(xaml::TextWrapping::Wrap);
  description_.Foreground(context_.brushes.muted);
  description_.Visibility(xaml::Visibility::Collapsed);
  content_.Children().Append(description_);
  error_ = controls::InfoBar();
  error_.Severity(controls::InfoBarSeverity::Error);
  error_.IsClosable(false);
  content_.Children().Append(error_);
  empty_ = Label(L"", kTokens.settings.body_size);
  empty_.TextWrapping(xaml::TextWrapping::Wrap);
  empty_.Foreground(context_.brushes.muted);
  content_.Children().Append(empty_);
  browser_ = std::make_unique<BrowserSettingsPanel>(context_, style_);
  content_.Children().Append(browser_->Root());
  scroll_ = controls::ScrollViewer();
  scroll_.HorizontalScrollBarVisibility(
      controls::ScrollBarVisibility::Disabled);
  scroll_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  scroll_.Content(content_);
  navigation_.Content(scroll_);
  const std::weak_ptr<int> weak = lifetime_;
  for (const auto& section : SettingsSections()) {
    controls::NavigationViewItem item;
    item.MinHeight(kTokens.settings.navigation_item_height);
    SetChromeFontSize(item, kTokens.settings.body_size);
    auto icon = context_.icons.Path(section.icon,
                                    kTokens.settings.navigation_icon_size);
    icon.Foreground(style_.text);
    item.Icon(icon);
    double_tapped_.push_back(item.DoubleTapped(
        winrt::auto_revoke,
        [this, weak](auto&&,
                     const xaml::Input::DoubleTappedRoutedEventArgs& args) {
          if (weak.expired() || !visible_)
            return;
          context_.delegate.OnSettingsNavigationChanged(!navigation_collapsed_);
          args.Handled(true);
        }));
    navigation_.MenuItems().Append(item);
    items_.push_back(item);
  }
  activated_ = window_.Activated(
      winrt::auto_revoke,
      [this, weak](auto&&, const xaml::WindowActivatedEventArgs& args) {
        if (weak.expired() || !visible_)
          return;
        if (args.WindowActivationState() !=
            xaml::WindowActivationState::Deactivated) {
          if (privacy_)
            privacy_->CloseStaleConfirmation();
          return;
        }
        if (shortcuts_)
          shortcuts_->Cancel();
        if (containers_)
          containers_->CancelDrag();
        if (DialogOpen())
          return;
        // Opening and programmatic focus handoffs can also deactivate WinUI.
        // Only an actual outside press should light-dismiss this window.
        const bool pressed = std::ranges::any_of(
            std::array{VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1,
                       VK_XBUTTON2},
            [](int key) { return GetAsyncKeyState(key) < 0; });
        POINT cursor{};
        if (pressed && GetCursorPos(&cursor))
          OnPointerPress(WindowFromPoint(cursor));
      });
  selected_ = navigation_.SelectionChanged(
      winrt::auto_revoke, [this, weak](auto&&, auto&& args) {
        if (!weak.expired())
          SelectNavigationItem(args.SelectedItem());
      });
  invoked_ = navigation_.ItemInvoked(
      winrt::auto_revoke, [this, weak](auto&&, auto&& args) {
        // Invoking the selected item can leave the selection event unchanged.
        if (!weak.expired())
          SelectNavigationItem(args.InvokedItemContainer());
      });
  key_ = root_.KeyDown(
      winrt::auto_revoke,
      [this, weak](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
        if (!weak.expired() &&
            args.Key() == winrt::Windows::System::VirtualKey::Escape) {
          if (DialogOpen())
            return;
          Dismiss();
          args.Handled(true);
        }
      });
  record_key_down_ = root_.PreviewKeyDown(winrt::auto_revoke,
                                          [this, weak](auto&&, auto&& args) {
                                            if (!weak.expired() && shortcuts_)
                                              shortcuts_->KeyDown(args);
                                          });
  record_key_up_ =
      root_.PreviewKeyUp(winrt::auto_revoke, [this, weak](auto&&, auto&& args) {
        if (!weak.expired() && shortcuts_)
          shortcuts_->KeyUp(args);
      });
  fallback_key_ = root_.ProcessKeyboardAccelerators(
      winrt::auto_revoke,
      [this](auto&&,
             const xaml::Input::ProcessKeyboardAcceleratorEventArgs& args) {
        if (!args.Handled() && (!shortcuts_ || !shortcuts_->Recording()) &&
            !DialogOpen() &&
            context_.input.ForwardUnhandledKey(
                static_cast<std::uint32_t>(args.Key())))
          args.Handled(true);
      });
  // AppWindow does not implement IWeakReferenceSource: own its explicit token.
  closing_ = app_window_.Closing([this, weak](auto&&, auto&& args) {
    if (weak.expired())
      return;
    args.Cancel(true);
    Dismiss();
  });
  closing_registered_ = true;
  title_bar_ = controls::Grid();
  title_bar_.Height(kTokens.settings.title_bar_height);
  title_bar_.VerticalAlignment(xaml::VerticalAlignment::Top);
  root_.Children().Append(title_bar_);
  window_.Content(root_);
  winrt::check_bool(input_target_.Initialize(native, root_).has_value());
  window_.ExtendsContentIntoTitleBar(true);
  window_.SetTitleBar(title_bar_);
  pane_opening_ =
      navigation_.PaneOpening(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
        if (!weak.expired() && visible_ && !reconciling_ &&
            navigation_collapsed_) {
          // Opening forced compact mode otherwise leaves the pane overlaid
          // on the Settings page. Restore the adaptive layout.
          context_.delegate.OnSettingsNavigationChanged(false);
        }
      });
  pane_opened_ =
      navigation_.PaneOpened(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
        if (!weak.expired())
          Backdrop();
      });
  pane_closed_ =
      navigation_.PaneClosed(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
        if (!weak.expired())
          Backdrop();
      });
  display_changed_ = navigation_.DisplayModeChanged(
      winrt::auto_revoke, [this, weak](auto&&, auto&&) {
        if (!weak.expired())
          Backdrop();
      });
  if (const auto presenter =
          app_window_.Presenter()
              .try_as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>()) {
    presenter.IsMaximizable(false);
    presenter.IsMinimizable(false);
    const auto scale =
        static_cast<float>(GetDpiForWindow(owner_)) / USER_DEFAULT_SCREEN_DPI;
    presenter.PreferredMinimumWidth(
        winrt::box_value(static_cast<int>(std::lround(
                             kTokens.settings.minimum_width * scale)))
            .as<foundation::IReference<int>>());
    presenter.PreferredMinimumHeight(
        winrt::box_value(static_cast<int>(std::lround(
                             kTokens.settings.minimum_height * scale)))
            .as<foundation::IReference<int>>());
  }
}

void SettingsWindow::SelectNavigationItem(
    const foundation::IInspectable& item) {
  if (!item || !visible_ || reconciling_)
    return;
  const auto selected = item.try_as<controls::NavigationViewItem>();
  const auto match = std::ranges::find(items_, selected);
  if (match != items_.end())
    context_.delegate.OnSettingsSectionSelected(
        SettingsSections()[static_cast<std::size_t>(match - items_.begin())]
            .section);
}

bool SettingsWindow::DialogOpen() const {
  return (browser_ && browser_->DialogOpen()) ||
         (containers_ && containers_->DialogOpen()) ||
         (local_models_ && local_models_->DialogOpen()) ||
         (privacy_ && privacy_->DialogOpen()) ||
         (agent_ && agent_->DialogOpen());
}

void SettingsWindow::OnPointerPress(HWND target) {
  if (!visible_ || !target || DialogOpen() || Owns(target))
    return;
  context_.delegate.OnSettingsDeactivated();
}

void SettingsWindow::Dismiss() {
  if (!visible_)
    return;
  Hide();
  context_.delegate.OnSettingsDismissed();
}

void SettingsWindow::Hide() {
  fade_.Stop();
  if (shortcuts_)
    shortcuts_->Cancel();
  SavePosition();
  if (browser_)
    browser_->DismissDialog();
  if (containers_)
    containers_->Dismiss();
  if (local_models_)
    local_models_->DismissDialog();
  if (agent_)
    agent_->DismissDialog();
  visible_ = false;
  // Hiding an active, non-popup owned window makes Windows activate the next
  // window in z-order, which can be another application's: the browser then
  // drops behind it as if minimized. Hand activation back to the owner first,
  // as a closing dialog does. A window the user already activated keeps it,
  // and keyboard focus is left to the browser's own activation handling.
  if (const HWND owner = GetAncestor(owner_, GA_ROOT);
      native_ && owner && GetForegroundWindow() == native_ &&
      IsWindowVisible(owner) && !IsIconic(owner))
    SetActiveWindow(owner);
  const auto window = app_window_;
  hide_.Hide(native_, root_.DispatcherQueue(),
             [this, weak = std::weak_ptr<int>(lifetime_), window] {
               window.Hide();
               if (!weak.expired()) {
                 if (browser_icons_)
                   browser_icons_->ReleasePreviews();
                 context_.hover_changed();
               }
             });
}

void SettingsWindow::Render(const ShellViewModel& vm) {
  if (vm.changed.Has(Dirty::kText)) {
    text_ready_ = false;
    if (appearance_)
      appearance_->InvalidateText();
    if (privacy_)
      privacy_->InvalidateText();
  }
  if (!vm.settings.state.open) {
    if (app_window_)
      app_icon_.Update(app_window_, vm.settings.appearance.browser_icon);
    if (privacy_)
      privacy_->Render(vm.privacy_features, vm.text, false, false);
    if (visible_)
      Hide();
    return;
  }
  Build();
  app_icon_.Update(app_window_, vm.settings.appearance.browser_icon);
  hide_.BeforeShow();
  if (shown_section_ && *shown_section_ != vm.settings.state.section)
    SavePosition();
  reconciling_ = true;
  struct Reset {
    bool& value;
    ~Reset() { value = false; }
  } reset{reconciling_};
  theme_ = vm.theme;
  workspace_theme_ =
      vm.theme.workspace_theme
          ? std::optional<WorkspaceTheme>(*vm.theme.workspace_theme)
          : std::nullopt;
  theme_.workspace_theme = workspace_theme_ ? &*workspace_theme_ : nullptr;
  style_.Apply(vm.theme, context_.brushes);
  if (navigation_collapsed_ != vm.settings.state.navigation_collapsed) {
    navigation_collapsed_ = vm.settings.state.navigation_collapsed;
    const bool open =
        !navigation_collapsed_ &&
        (navigation_.IsPaneOpen() ||
         navigation_.ActualWidth() >= kTokens.settings.expanded_threshold);
    navigation_.PaneDisplayMode(
        navigation_collapsed_
            ? controls::NavigationViewPaneDisplayMode::LeftCompact
            : controls::NavigationViewPaneDisplayMode::Auto);
    navigation_.IsPaneOpen(open);
  }
  // Switches and accent resources follow the control accent: the theme's,
  // or Windows' when the user chose it.
  const Color accent = vm.theme.control_accent.a()
                           ? vm.theme.control_accent
                           : Color{kTokens.settings.toggle_cyan};
  const bool contrast = context_.brushes.high_contrast();
  const auto accent_fill =
      contrast ? context_.brushes.active.Color() : NativeColor(accent);
  const auto accent_ink =
      contrast ? context_.brushes.text.Color()
               : NativeColor(Color{SettingsAccentUsesDarkText(accent)
                                       ? kTokens.settings.accent_dark_text
                                       : kTokens.settings.accent_light_text});
  if (accent_.Color() != accent_fill)
    accent_.Color(accent_fill);
  Backdrop();
  if (accent_text_.Color() != accent_ink)
    accent_text_.Color(accent_ink);
  style_.ApplyAccent(accent_fill, accent_ink);
  const auto theme =
      vm.theme.dark ? xaml::ElementTheme::Dark : xaml::ElementTheme::Light;
  if (root_.RequestedTheme() != theme)
    root_.RequestedTheme(theme);
  const auto title_theme =
      context_.brushes.high_contrast()
          ? winrt::Microsoft::UI::Windowing::TitleBarTheme::UseDefaultAppMode
      : vm.theme.dark ? winrt::Microsoft::UI::Windowing::TitleBarTheme::Dark
                      : winrt::Microsoft::UI::Windowing::TitleBarTheme::Light;
  if (title_theme_ != title_theme) {
    app_window_.TitleBar().PreferredTheme(title_theme);
    title_theme_ = title_theme;
  }
  const auto direction = vm.text.right_to_left
                             ? xaml::FlowDirection::RightToLeft
                             : xaml::FlowDirection::LeftToRight;
  if (root_.FlowDirection() != direction)
    root_.FlowDirection(direction);
  const bool refresh_text = !text_ready_ || vm.changed.Has(Dirty::kText);
  if (refresh_text) {
    window_.Title(NativeText(UiText::kSettingsTitle, vm.text));
    no_results_ = NativeText(UiText::kSettingsNoResults, vm.text);
    search_.PlaceholderText(
        NativeText(UiText::kSettingsSearchPlaceholder, vm.text));
    Accessible(search_,
               NativeText(UiText::kSettingsSearchPlaceholder, vm.text));
  }
  description_.Text(
      NativeText(SettingsDescription(vm.settings.state.section), vm.text));
  error_.Message(NativeText(UiText::kSettingsError, vm.text));
  error_.IsOpen(vm.settings.browser->error);
  error_.Visibility(vm.settings.browser->error ? xaml::Visibility::Visible
                                               : xaml::Visibility::Collapsed);
  bool has_content = false;
  bool catalog_changed =
      refresh_text || search_entries_.size() != vm.settings.entries.size();
  for (std::size_t i = 0; !catalog_changed && i < search_entries_.size(); ++i) {
    const auto& current = vm.settings.entries[i];
    const auto& previous = search_entries_[i].entry;
    catalog_changed = current.label != previous.label ||
                      current.description != previous.description ||
                      current.section != previous.section;
  }
  for (const auto& entry : vm.settings.entries)
    has_content |= entry.section == vm.settings.state.section;
  if (catalog_changed) {
    search_entries_.clear();
    for (const auto& entry : vm.settings.entries)
      search_entries_.push_back({entry, std::string(vm.text[entry.label]),
                                 std::string(vm.text[entry.description])});
    if (!search_.Text().empty())
      Search();
  }
  has_content |= vm.settings.state.section == SettingsSection::kPrivacy &&
                 !vm.privacy_features.rows.empty();
  const bool models_visible =
      vm.settings.state.section == SettingsSection::kLanguages &&
      vm.settings.local_models && !vm.settings.local_models->rows.empty();
  if (models_visible && !local_models_) {
    local_models_ = std::make_unique<LocalModelsPanel>(context_, style_);
    content_.Children().InsertAt(3, local_models_->Root());
  }
  if (local_models_) {
    if (!models_visible)
      local_models_->DismissDialog();
    local_models_->Root().Visibility(models_visible
                                         ? xaml::Visibility::Visible
                                         : xaml::Visibility::Collapsed);
    if (models_visible)
      local_models_->Render(*vm.settings.local_models, vm.text, refresh_text);
  }
  has_content |= models_visible;
  const bool shortcuts_visible =
      vm.settings.state.section == SettingsSection::kKeyboardShortcuts &&
      vm.settings.browser->shortcuts_available;
  if (shortcuts_visible && !shortcuts_) {
    shortcuts_ = std::make_unique<ShortcutSettings>(context_, style_);
    content_.Children().InsertAt(3, shortcuts_->Root());
  }
  if (shortcuts_) {
    if (shortcuts_visible)
      shortcuts_->Render(
          *vm.settings.browser,
          vm.settings.appearance.flags.Has(AppearanceFlag::kShortcutSymbols),
          vm.settings.state.appearance_editable, vm.text, refresh_text);
    else
      shortcuts_->Cancel();
    shortcuts_->Root().Visibility(shortcuts_visible
                                      ? xaml::Visibility::Visible
                                      : xaml::Visibility::Collapsed);
  }
  has_content |= shortcuts_visible;
  const auto profile =
      vm.containers ? vm.containers->primary_profile : ProfileId{};
  const auto* catalog =
      vm.containers ? vm.containers->Catalog(profile) : nullptr;
  const bool show_containers =
      vm.settings.state.section == SettingsSection::kContainers && catalog &&
      catalog->available;
  if (show_containers && !containers_) {
    containers_ = std::make_unique<SettingsContainers>(context_, style_);
    content_.Children().InsertAt(3, containers_->Root());
  }
  if (containers_) {
    const bool revealing =
        containers_->Root().Visibility() != xaml::Visibility::Visible;
    if (!show_containers)
      containers_->Dismiss();
    containers_->Root().Visibility(show_containers
                                       ? xaml::Visibility::Visible
                                       : xaml::Visibility::Collapsed);
    if (show_containers)
      containers_->Render(profile, *catalog, vm.text,
                          !vm.settings.appearance.flags.Has(
                              AppearanceFlag::kHideDefaultContainerMarkers),
                          vm.settings.state.appearance_editable,
                          refresh_text || revealing);
  }
  has_content |= show_containers;
  RenderLinks(vm.settings, vm.text, refresh_text);
  RenderAppearanceMotionLink(vm.settings, vm.text);
  const bool icons_visible =
      vm.settings.state.section == SettingsSection::kBrowserIcon &&
      vm.settings.state.appearance_editable &&
      vm.settings.appearance.flags.Has(AppearanceFlag::kBrowserIconAvailable);
  if (icons_visible && !browser_icons_) {
    browser_icons_ = std::make_unique<BrowserIconSettings>(context_, style_);
    content_.Children().InsertAt(3, browser_icons_->Root());
  }
  if (browser_icons_) {
    const auto visibility =
        icons_visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
    if (browser_icons_->Root().Visibility() != visibility)
      browser_icons_->Root().Visibility(visibility);
    if (icons_visible)
      browser_icons_->Render(vm.settings.appearance.browser_icon, vm.text,
                             refresh_text);
  }
  empty_.Text(NativeText(UiText::kSettingsEmpty, vm.text));
  empty_.Visibility(has_content ? xaml::Visibility::Collapsed
                                : xaml::Visibility::Visible);
  browser_->Render(vm.settings, vm.text, refresh_text,
                   vm.changed.HasAny(Dirty::kSpaces | Dirty::kSettings |
                                     Dirty::kContainers));
  const auto sections = SettingsSections();
  for (std::size_t index = 0; index < sections.size(); ++index) {
    const auto& section = sections[index];
    const bool available =
        std::ranges::any_of(vm.settings.sections, [&](const auto& candidate) {
          return candidate.section == section.section;
        });
    const auto visibility =
        available ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
    if (items_[index].Visibility() != visibility)
      items_[index].Visibility(visibility);
    if (refresh_text)
      items_[index].Content(
          winrt::box_value(NativeText(section.label, vm.text)));
    if (section.section == vm.settings.state.section) {
      if (navigation_.SelectedItem() != items_[index])
        navigation_.SelectedItem(items_[index]);
      const auto label = NativeText(section.label, vm.text);
      if (title_.Text() != label)
        title_.Text(label);
    }
  }
  const bool general = vm.settings.state.section == SettingsSection::kGeneral;
  if ((general || vm.settings.appearance_visible) && !appearance_) {
    appearance_ = std::make_unique<AppearanceSettings>(context_, style_);
    content_.Children().InsertAt(3, appearance_->Root());
    content_.Children().InsertAt(4, appearance_->TabBehaviorRoot());
  }
  if (appearance_) {
    appearance_->Root().Visibility(
        vm.settings.appearance_visible &&
                (vm.settings.state.appearance_editable ||
                 vm.settings.state.layout_editable)
            ? xaml::Visibility::Visible
            : xaml::Visibility::Collapsed);
    if (general || vm.settings.appearance_visible)
      appearance_->Render(vm.settings, vm.text, vm.theme, refresh_text);
    else
      appearance_->TabBehaviorRoot().Visibility(xaml::Visibility::Collapsed);
  }
  const bool privacy = vm.settings.state.section == SettingsSection::kPrivacy;
  if (privacy && !privacy_) {
    privacy_ = std::make_unique<PrivacySettings>(context_, style_);
    content_.Children().InsertAt(3, privacy_->Root());
  }
  if (privacy_) {
    privacy_->Render(vm.privacy_features, vm.text, refresh_text,
                     visible_ && Owns(GetForegroundWindow()));
    privacy_->Root().Visibility(privacy && !vm.privacy_features.rows.empty()
                                    ? xaml::Visibility::Visible
                                    : xaml::Visibility::Collapsed);
  }
  const bool agent = privacy && vm.agent.settings_visible;
  if (agent && !agent_ && privacy_) {
    agent_ = std::make_unique<AgentSettings>(context_, style_);
    std::uint32_t index = 0;
    if (content_.Children().IndexOf(privacy_->Root(), index))
      content_.Children().InsertAt(index + 1, agent_->Root());
    else
      content_.Children().Append(agent_->Root());
  }
  if (agent_) {
    if (agent)
      agent_->Render(vm.agent, vm.text, refresh_text);
    else
      agent_->DismissDialog();
    agent_->Root().Visibility(agent ? xaml::Visibility::Visible
                                    : xaml::Visibility::Collapsed);
  }
  text_ready_ = true;
  if (visible_ && content_.IsLoaded() &&
      shown_section_ != vm.settings.state.section)
    fade_.Play(content_, context_.motion, context_.brushes.high_contrast(),
               kTokens.motion.normal_ms);
  const bool section_changed = shown_section_ != vm.settings.state.section;
  shown_section_ = vm.settings.state.section;
  if (section_changed && visible_)
    content_.UpdateLayout();
  if (section_changed && visible_)
    scroll_.ChangeView(nullptr, offsets_[std::to_underlying(*shown_section_)],
                       nullptr, true);
  if (focus_target_) {
    content_.UpdateLayout();
    if (vm.settings.state.section == SettingsSection::kLinks) {
      for (std::size_t i = 0; i < kLinkLabels.size(); ++i)
        if (kLinkLabels[i] == *focus_target_ && link_rows_[i].toggle)
          link_rows_[i].toggle.Focus(xaml::FocusState::Programmatic);
    } else if (show_containers && containers_) {
      containers_->Focus(*focus_target_);
    } else if (!browser_->Focus(*focus_target_) && appearance_ &&
               (general || vm.settings.appearance_visible)) {
      appearance_->Focus(*focus_target_);
    }
    focus_target_.reset();
  }
  if (!visible_ || open_serial_ != vm.settings.state.open_serial) {
    open_serial_ = vm.settings.state.open_serial;
    if (!visible_)
      Position();
    visible_ = true;
    window_.Activate();
    if (const auto previous =
            focus_[std::to_underlying(vm.settings.state.section)].get())
      previous.Focus(xaml::FocusState::Programmatic);
  }
}
void SettingsWindow::RenderLinks(const ShellViewModel::SettingsVm& vm,
                                 const UiTextView& text,
                                 bool refresh) {
  const bool visible =
      vm.state.section == SettingsSection::kLinks && vm.state.layout_editable;
  if (visible && !links_) {
    links_ = controls::StackPanel();
    links_.Spacing(kTokens.settings.section_gap);
    constexpr std::array groups{UiText::kSettingsQuickWindowGroup,
                                UiText::kSettingsGlanceGroup};
    for (std::size_t i = 0; i < groups.size(); ++i) {
      controls::StackPanel group;
      group.Spacing(kTokens.settings.heading_gap);
      link_headings_[i] =
          Label(NativeText(groups[i], text), kTokens.settings.body_size);
      link_headings_[i].FontWeight(kSemiBold);
      link_headings_[i].Foreground(style_.text);
      group.Children().Append(link_headings_[i]);
      controls::StackPanel rows;
      for (std::size_t j = i * 2; j < (i + 1) * 2; ++j) {
        auto& row = link_rows_[j];
        controls::Grid grid;
        AddColumn(grid, 1, xaml::GridUnitType::Star);
        AddColumn(grid, 0, xaml::GridUnitType::Auto);
        grid.ColumnSpacing(kTokens.settings.row_inset);
        grid.Padding({kTokens.settings.row_inset, kTokens.settings.row_padding,
                      kTokens.settings.row_inset,
                      kTokens.settings.row_padding});
        controls::StackPanel labels;
        labels.VerticalAlignment(xaml::VerticalAlignment::Center);
        row.label = Label(L"", kTokens.settings.body_size);
        row.label.TextWrapping(xaml::TextWrapping::Wrap);
        row.label.Foreground(style_.text);
        labels.Children().Append(row.label);
        if (kLinkOptions[j] == LayoutOption::kGlanceCrossSite) {
          link_note_ = Label(L"", kTokens.settings.body_size);
          link_note_.TextWrapping(xaml::TextWrapping::Wrap);
          link_note_.Foreground(style_.secondary);
          labels.Children().Append(link_note_);
        }
        row.toggle = controls::ToggleSwitch();
        style_.Toggle(row.toggle);
        row.changed = row.toggle.Toggled(
            winrt::auto_revoke,
            [this, option = kLinkOptions[j]](const auto& sender, const auto&) {
              if (!reconciling_)
                context_.delegate.OnSettingsLayoutEdited(
                    {option,
                     sender.template as<controls::ToggleSwitch>().IsOn()});
            });
        controls::Grid::SetColumn(row.toggle, 1);
        grid.Children().Append(labels);
        grid.Children().Append(row.toggle);
        rows.Children().Append(grid);
      }
      group.Children().Append(style_.Card(rows));
      links_.Children().Append(group);
    }
    content_.Children().InsertAt(3, links_);
    refresh = true;
  }
  if (!links_)
    return;
  const auto visibility =
      visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
  if (links_.Visibility() != visibility)
    links_.Visibility(visibility);
  if (!visible)
    return;
  if (refresh) {
    link_headings_[0].Text(NativeText(UiText::kSettingsQuickWindowGroup, text));
    link_headings_[1].Text(NativeText(UiText::kSettingsGlanceGroup, text));
    const auto note = NativeText(UiText::kSettingsGlanceCrossSiteDetail, text);
    link_note_.Text(note);
    xaml::Automation::AutomationProperties::SetHelpText(
        link_rows_.back().toggle, note);
  }
  for (std::size_t i = 0; i < link_rows_.size(); ++i) {
    auto& row = link_rows_[i];
    if (refresh) {
      const auto label = NativeText(kLinkLabels[i], text);
      row.label.Text(label);
      Accessible(row.toggle, label);
    }
    const bool enabled = LayoutOptionValue(vm.layout, kLinkOptions[i]);
    if (row.toggle.IsOn() != enabled)
      row.toggle.IsOn(enabled);
  }
}

void SettingsWindow::SavePosition() {
  if (!shown_section_)
    return;
  const auto index = std::to_underlying(*shown_section_);
  offsets_[index] = scroll_.VerticalOffset();
  if (root_.XamlRoot()) {
    if (const auto focused =
            xaml::Input::FocusManager::GetFocusedElement(root_.XamlRoot())
                .try_as<xaml::UIElement>())
      focus_[index] = winrt::make_weak(focused);
  }
}
void SettingsWindow::Backdrop() {
  const auto width = static_cast<float>(root_.ActualWidth());
  const auto height = static_cast<float>(root_.ActualHeight());
  backdrop_.Render(theme_, {0, 0, width, height}, {0, 0, width, height},
                   context_.brushes.high_contrast());
  if (width > 0) {
    const bool expanded = navigation_.DisplayMode() ==
                              controls::NavigationViewDisplayMode::Expanded &&
                          navigation_.IsPaneOpen();
    navigation_.IsPaneToggleButtonVisible(!expanded);
    search_.Visibility(navigation_.IsPaneOpen() ? xaml::Visibility::Visible
                                                : xaml::Visibility::Collapsed);
    const float padding = expanded ? kTokens.settings.page_padding
                                   : kTokens.settings.narrow_padding;
    const xaml::Thickness insets{padding, kTokens.settings.page_top_padding,
                                 padding, padding};
    if (content_.Padding() != insets)
      content_.Padding(insets);
    const float pane =
        expanded ? kTokens.settings.navigation_width
                 : static_cast<float>(navigation_.CompactPaneLength());
    title_bar_.Margin(root_.FlowDirection() == xaml::FlowDirection::RightToLeft
                          ? xaml::Thickness{0, 0, pane, 0}
                          : xaml::Thickness{pane, 0, 0, 0});
  }
}
void SettingsWindow::Position() {
  RECT owner{};
  MONITORINFO monitor{sizeof(MONITORINFO)};
  if (!GetWindowRect(owner_, &owner) ||
      !GetMonitorInfoW(MonitorFromWindow(owner_, MONITOR_DEFAULTTONEAREST),
                       &monitor))
    return;
  const float scale =
      static_cast<float>(GetDpiForWindow(owner_)) / USER_DEFAULT_SCREEN_DPI;
  const auto dips = [scale](const RECT& bounds) {
    return Rect{bounds.left / scale, bounds.top / scale,
                (bounds.right - bounds.left) / scale,
                (bounds.bottom - bounds.top) / scale};
  };
  const auto bounds = SettingsWindowBounds(dips(owner), dips(monitor.rcWork));
  const auto pixels = [scale](float value) {
    return static_cast<int>(std::lround(value * scale));
  };
  app_window_.MoveAndResize({pixels(bounds.x), pixels(bounds.y),
                             pixels(bounds.width), pixels(bounds.height)});
}
void SettingsWindow::Search() {
  results_.clear();
  suggestions_ =
      winrt::single_threaded_observable_vector<foundation::IInspectable>();
  const auto query = winrt::to_string(search_.Text());
  if (!query.empty())
    for (const auto& candidate : search_entries_) {
      if (SettingsTextMatches(candidate.label, query) ||
          SettingsTextMatches(candidate.description, query)) {
        results_.push_back(candidate);
        suggestions_.Append(
            winrt::box_value(winrt::to_hstring(candidate.label)));
      }
    }
  if (!query.empty() && results_.empty())
    suggestions_.Append(winrt::box_value(no_results_));
  search_.ItemsSource(suggestions_);
}
}  // namespace kr::win
