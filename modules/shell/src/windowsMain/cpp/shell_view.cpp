#include <windows.h>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

#include "agent_panel.hpp"
#include "boost_editor.hpp"
#include "browser_tools_window.hpp"
#include "chrome_header.hpp"
#include "chrome_reveal.hpp"
#include "command_bar.hpp"
#include "delayed_tasks.hpp"
#include "download_arrival.hpp"
#include "floating_chrome.hpp"
#include "icon_view.hpp"
#include "input_trace.hpp"
#include "island_hide.hpp"
#include "krypton/ui/core/env.hpp"
#include "krypton/ui/core/log.hpp"
#include "krypton/ui/layout/popup_layout.hpp"
#include "krypton/ui/model/focus_ownership.hpp"
#include "krypton/ui/platform/platform.hpp"
#include "library_panel.hpp"
#include "library_visuals.hpp"
#include "menu_presenter.hpp"
#include "native_appearance.hpp"
#include "native_frame.hpp"
#include "native_input.hpp"
#include "native_titlebar.hpp"
#include "native_typography.hpp"
#include "onboarding_view.hpp"
#include "permission_prompt.hpp"
#include "quick_window_cards.hpp"
#include "settings_window.hpp"
#include "sidebar_chrome.hpp"
#include "sidebar_splitter.hpp"
#include "split_chooser.hpp"
#include "tab_list.hpp"
#include "tab_preview_surface.hpp"
#include "tab_switcher.hpp"
#include "theme_backdrop.hpp"
#include "theme_editor.hpp"
#include "top_chrome.hpp"
#include "transient_surface.hpp"
#include "url_drop_target.hpp"
#include "winui_runtime.hpp"
#include "workspace_editor.hpp"

namespace kr {
namespace {
using namespace win;
using controls::Control;
using controls::Grid;
using winrt::Windows::System::VirtualKey;
namespace hosting = xaml::Hosting;

template <typename Component, typename... Args>
Component CreateNativeComponent(std::string_view name, Args&&... args) {
  try {
    return Component(std::forward<Args>(args)...);
  } catch (const winrt::hresult_error& error) {
    throw winrt::hresult_error(
        error.code(), winrt::to_hstring(std::format(
                          "{}: {}", name, winrt::to_string(error.message()))));
  }
}

bool IsPointerPress(UINT message) noexcept {
  switch (message) {
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDBLCLK:
    case WM_XBUTTONDBLCLK:
    case WM_POINTERDOWN:
      return true;
    default:
      return false;
  }
}

bool EndsPointerInteraction(UINT message) noexcept {
  return message == WM_LBUTTONUP || message == WM_RBUTTONUP ||
         message == WM_MBUTTONUP || message == WM_XBUTTONUP ||
         message == WM_POINTERUP || message == WM_CAPTURECHANGED ||
         message == WM_POINTERCAPTURECHANGED || message == WM_CANCELMODE;
}

HWND WindowOf(const hosting::DesktopWindowXamlSource& source) {
  return source ? winrt::Microsoft::UI::GetWindowFromWindowId(
                      source.SiteBridge().WindowId())
                : nullptr;
}

bool AcceptsText(const winrt::Windows::Foundation::IInspectable& element) {
  return element.try_as<controls::TextBox>() ||
         element.try_as<controls::RichEditBox>() ||
         element.try_as<controls::PasswordBox>();
}

// Popup content, such as an open flyout, is not part of the root's tree.
bool WithinRoot(const winrt::Windows::Foundation::IInspectable& element,
                const xaml::UIElement& root) {
  for (auto node = element.try_as<xaml::DependencyObject>(); node;
       node = media::VisualTreeHelper::GetParent(node))
    if (node == root)
      return true;
  return !element;
}

// Settings and browser-tool windows keep their content loaded while hidden,
// and XAML hides their popups with them. A ComboBox, AutoSuggestBox or
// NumberBox popup still stays open there: only focus loss or light dismiss
// closes it, and closing it from a hide path would set Win32 focus to the
// hidden window. A popup in a hidden top-level window takes no input.
bool HiddenTopLevel(HWND window) noexcept {
  return !(GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD) &&
         !IsWindowVisible(window);
}

struct RootEvents {
  xaml::FrameworkElement::LayoutUpdated_revoker layout;
  xaml::UIElement::GotFocus_revoker focused;
  xaml::UIElement::KeyDown_revoker key;
  xaml::UIElement::ProcessKeyboardAccelerators_revoker fallback;
  xaml::UIElement::PointerEntered_revoker entered;
  xaml::UIElement::PointerExited_revoker exited;
  xaml::FrameworkElement::Loaded_revoker loaded;
  xaml::UIElement::RightTapped_revoker context;
  xaml::UIElement::ContextRequested_revoker keyboard_context;
  hosting::DesktopWindowXamlSource::GotFocus_revoker native_focus;
  hosting::DesktopWindowXamlSource::TakeFocusRequested_revoker depart;
  winrt::Microsoft::UI::Input::InputPointerSource pointer{nullptr};
  winrt::event_token pressed{}, released{}, capture_lost{}, routed_away{},
      routed_released{};
  RootEvents() = default;
  RootEvents(const RootEvents&) = delete;
  RootEvents& operator=(const RootEvents&) = delete;
  ~RootEvents() { Reset(); }
  void Reset() noexcept {
    layout.revoke();
    focused.revoke();
    key.revoke();
    fallback.revoke();
    entered.revoke();
    exited.revoke();
    loaded.revoke();
    context.revoke();
    keyboard_context.revoke();
    native_focus.revoke();
    depart.revoke();
    // CoreInput's source does not provide the weak references required by
    // auto_revoke. Keep the source alive and revoke its tokens in this owner.
    if (pointer) {
      pointer.PointerPressed(pressed);
      pointer.PointerReleased(released);
      pointer.PointerCaptureLost(capture_lost);
      pointer.PointerRoutedAway(routed_away);
      pointer.PointerRoutedReleased(routed_released);
      pointer = nullptr;
    }
  }
};

class WinUIShellView final : public ShellView {
 public:
  WinUIShellView(HWND parent,
                 ShellViewDelegate& delegate,
                 const ThemeVm& initial_theme,
                 bool hosted)
      : parent_(parent),
        delegate_(delegate),
        hosted_(hosted),
        presented_(!hosted),
        tab_previews_(parent, motion_),
        glass_(delegate_,
               [this](const xaml::FrameworkElement& element) {
                 return Bounds(element);
               }),
        context_{
            delegate_,
            brushes_,
            images_,
            [this](const xaml::FrameworkElement& element) {
              return Bounds(element);
            },
            [this](const xaml::FrameworkElement& element) {
              return PointerOver(element);
            },
            [this](MenuKind kind, std::uint64_t target, Rect anchor) {
              tabs_.CancelRenameGesture();
              delegate_.OnMenuRequested(kind, target, anchor);
            },
            [this, weak = std::weak_ptr<int>(lifetime_)] {
              if (!weak.expired()) {
                QueueHoverRefresh();
                QueueFocusReturn();
              }
            },
            tab_previews_,
            motion_,
            input_,
            icons_,
            glass_,
            [this] { return WorkspaceGesturesAllowed(); },
            [this](WorkspaceSwipePhase phase) {
              workspace_gesture_active_ =
                  phase == WorkspaceSwipePhase::kBegin ||
                  phase == WorkspaceSwipePhase::kUpdate;
              trace_.Record(InputTraceEvent::kSwipe, parent_,
                            focus_.generation(),
                            static_cast<std::uint64_t>(phase));
            },
            [this, weak = std::weak_ptr<int>(lifetime_)](
                const xaml::FrameworkElement& preview,
                bool active) {
              return !weak.expired() && HoverPopupAllowed(preview, active);
            },
            [this, weak = std::weak_ptr<int>(lifetime_)](
                const xaml::FrameworkElement& keep) {
              if (!weak.expired())
                sidebar_.DismissHoverPopups(keep);
            },
            [this](Point point, bool active) {
              (void)UrlDragChanged(point, active);
            },
            [this]() -> std::optional<std::pair<std::uint64_t, std::uint64_t>> {
              if (!presented_ || !input_.Owns(GetForegroundWindow()) ||
                  composing_ || BlocksChromeInput() || url_drag_active_ ||
                  menu_.OwnsInput() || menu_source_closing_ ||
                  command_bar_.IsOpen() || theme_editor_.IsOpen())
                return std::nullopt;
              return std::pair{download_input_serial_,
                               focus_.surface_generation()};
            },
            [this](const xaml::FrameworkElement& row) {
              return DownloadDragOwnsInput(row);
            },
            [this](DownloadDragTrace reason) {
              trace_.Record(InputTraceEvent::kDownloadDrag, parent_,
                            download_input_serial_,
                            static_cast<std::uint64_t>(reason));
            },
            [this](TabRenameTrace reason) { TraceTabRename(reason); },
            [this] { QueueInlineRenameFocusReturn(); },
            [this](const xaml::FrameworkElement& source,
                   std::move_only_function<void()> cancel) {
              return BeginFileDrag(source, std::move(cancel));
            },
            [this](const xaml::FrameworkElement& ancestor) {
              return download_drag_source_ &&
                     WithinRoot(download_drag_source_, ancestor);
            },
            [this](std::string_view family) { typography_.Retry(family); },
            [this] { return input_interaction_; }},
        header_(CreateNativeComponent<ChromeHeader>("Chrome header",
                                                    context_,
                                                    anchors_dirty_)),
        tabs_(CreateNativeComponent<TabList>("Tab list",
                                             context_,
                                             anchors_dirty_)),
        sidebar_(CreateNativeComponent<SidebarChrome>("Sidebar",
                                                      context_,
                                                      header_,
                                                      tabs_.Root())),
        splitter_(context_),
        command_bar_(parent, context_),
        theme_editor_(parent, context_),
        menu_(parent,
              context_,
              [this] {
                shown_menu_request_ = 0;
                menu_loaded_.revoke();
                ReleaseReveals();
                DispatchMenuCloseTask();
                QueueFocusReturn();
                if (space_creation_focus_)
                  PostNativeTask([this] { TryFocusSpaceCreation(); },
                                 winrt::Microsoft::UI::Dispatching::
                                     DispatcherQueuePriority::Low);
              }),
        library_(parent, context_, sidebar_.Root(), tabs_),
        notification_(parent) {
    tabs_.SetNewTabButton(sidebar_.NewTabButton());
    tabs_.library_drop = [this](TabId tab, Point point, bool commit) {
      return library_.DropSidebarTab(tab, point, commit);
    };
    tabs_.clear_library_drop = [this] { library_.ClearSpaceDropTarget(); };
    root_.Children().Append(sidebar_.Root());
    root_.Children().Append(splitter_.Root());
    brushes_.Apply(initial_theme);
    const auto initial_scheme = initial_theme.dark ? xaml::ElementTheme::Dark
                                                   : xaml::ElementTheme::Light;
    root_.RequestedTheme(initial_scheme);
    root_.Children().InsertAt(0, sidebar_backdrop_.Root());
    brushes_.Install(root_);
    menu_.InstallStyle(root_);
    root_.Background(brushes_.sidebar_gradient);
    sidebar_surface_.Initialize(root_);
    InitializeIsland(source_, sidebar_surface_.Root(), input_targets_[0]);
    // A hosted shell shares a frame whose caption, hit testing and backdrop
    // belong to the shell that created it. It follows that caption's metrics.
    if (!hosted_) {
      if (auto result = titlebar_.Initialize(parent_, delegate_); !result)
        platform::WriteDefaultLog(LogLevel::kWarning, result.error().message);
      titlebar_.ApplyTheme(initial_theme.dark, brushes_.high_contrast(),
                           brushes_.chrome_text.Color());
    } else {
      NativeTitleBar::Listen(
          parent_, this, [](void* self, const NativeTitleBarMetrics& metrics) {
            auto& view = *static_cast<WinUIShellView*>(self);
            if (view.presented_)
              view.delegate_.OnNativeTitleBarChanged(metrics);
          });
    }
    constexpr NativeFrame::SettingsChanged settings = [](void* self) {
      static_cast<WinUIShellView*>(self)->motion_.RefreshContrast();
    };
    constexpr NativeFrame::ActivationChanged activation = [](void* self,
                                                             bool active) {
      static_cast<WinUIShellView*>(self)->OnActivationChanged(active);
    };
    if (auto result =
            hosted_
                ? frame_.InitializeHosted(parent_, this, settings, activation)
                : frame_.Initialize(parent_, this, settings, activation);
        !result)
      throw winrt::hresult_error(E_FAIL,
                                 winrt::to_hstring(result.error().message));
    AttachFrameIslands();
    frame_.ObserveFrameLoop([](void* self) {
      auto& view = *static_cast<WinUIShellView*>(self);
      ++view.caption_hover_serial_;
      view.caption_hover_pending_ = false;
      view.CancelHorizontalHide();
      view.QueueHoverRefresh();
    });
    frame_.TraceCaptionInput(trace_);
    frame_.ObservePresentation([](void* self) {
      static_cast<WinUIShellView*>(self)->QueueCaptionMetrics();
    });
    titlebar_.ObserveCaptionInput(
        this,
        [](void* self) {
          static_cast<WinUIShellView*>(self)->QueueHoverRefresh();
        },
        [](void* self, bool active) {
          auto& view = *static_cast<WinUIShellView*>(self);
          view.sdk_move_size_ = active;
          view.TraceCaption(active ? CaptionTrace::kSdkMoveEntered
                                   : CaptionTrace::kSdkMoveExited);
          ++view.caption_hover_serial_;
          view.caption_hover_pending_ = false;
          view.CancelHorizontalHide();
          view.QueueHoverRefresh();
          if (!active)
            view.QueueFocusReturn();
        });
    if (auto result = input_.Initialize(
            parent_, this,
            [](void* self, const MSG& message) {
              return static_cast<WinUIShellView*>(self)->ProcessNativeMessage(
                  message);
            },
            [](void* self, const MSG& message) {
              return static_cast<WinUIShellView*>(self)
                  ->delegate_.OnUnhandledKey(&message);
            },
            [](void* self, HWND target, HWND previous) {
              auto& view = *static_cast<WinUIShellView*>(self);
              const bool own_focus_return =
                  view.returning_focus_ && view.HostFocus(target);
              if (!own_focus_return &&
                  !view.IsPopupFocusReturn(target, previous))
                ++view.input_interaction_;
              if (!own_focus_return) {
                view.tabs_.CancelArmedRename();
                if (!view.menu_.OwnsInput() && !view.closing_menu_ &&
                    !view.menu_source_closing_)
                  view.delegate_.OnTabRenameInteractionChanged();
              }
              view.command_bar_.NativeFocusChanged(target, previous);
              if (view.HostFocus(target))
                view.QueueInlineRenamePageDismissal();
              if (!NativeInputTarget::Contains(target) ||
                  !view.input_.Owns(target))
                return;
              view.trace_.Record(InputTraceEvent::kFocus, target,
                                 view.focus_.generation(),
                                 reinterpret_cast<std::uintptr_t>(previous));
              view.QueueFocusReturn();
            });
        !result)
      throw winrt::hresult_error(E_FAIL,
                                 winrt::to_hstring(result.error().message));
    input_.SetEnabled(presented_);
    WireRoot(false, events_[0]);
    WatchWindowTransparency();
    sidebar_drop_ = std::make_unique<UrlDropTarget>(context_, root_);
  }

  ~WinUIShellView() override {
    tabs_.CancelDrag();
    tabs_.library_drop = nullptr;
    tabs_.clear_library_drop = nullptr;
    UpdateJoinedCaptionOwner(false);
    NativeTitleBar::Unlisten(this);
    focus_.SetActive(false);
    HideDragHandles();
    lifetime_.reset();
    if (auto* row = context_.download_press)
      row->CancelPress();
    CancelFileDrag();
    trace_.Dump();
    glance_prompt_.reset();
    quick_window_cards_.reset();
    download_arrival_.reset();
    tabs_.CloseTabRenameEditor();
    input_.Reset();
    sidebar_drop_.reset();
    toolbar_drop_.reset();
    for (auto& target : input_targets_)
      target.Reset();
    onboarding_.reset();
    frame_.Reset();
    settings_.reset();
    task_manager_.reset();
    permission_manager_.reset();
    permission_prompt_.reset();
    for (auto& events : agent_events_)
      events.Reset();
    agent_.reset();
    boost_editor_.reset();
    workspace_editor_.reset();
    delayed_tasks_.Reset();
    for (auto& events : events_)
      events.Reset();
    tab_switcher_.reset();
    tab_previews_.Reset();
    titlebar_.Reset();
    menu_loaded_.revoke();
    menu_.Close();
    command_bar_.Close();
    theme_editor_.Close();
    library_.Close();
    for (const auto& source : {source_, toolbar_source_, menu_source_}) {
      if (source) {
        source.Content(nullptr);
        source.Close();
      }
    }
  }

  void Render(const ShellViewModel& vm) override {
    const NativeAppearance::Scope appearance_scope(&appearance_);
    if (rendered_ && vm.changed == Flags<Dirty>{Dirty::kPageColor}) {
      UpdateSeamlessToolbarColor(vm);
      return;
    }
    if (!rendered_ || vm.changed.Has(Dirty::kSettings))
      typography_.Update(vm.settings.interface_font);
    appearance_.Apply(vm.theme.customization.corners,
                      vm.theme.customization.font_size);
    glass_.Update(vm);
    if (vm.split_chooser.open && !split_chooser_)
      split_chooser_ = std::make_unique<SplitChooser>(
          parent_, context_,
          [this](bool blocked) { command_bar_.SetFocusBlocked(blocked); });
    if (split_chooser_ &&
        vm.changed.HasAny(Dirty::kMultiPage | Dirty::kTabs | Dirty::kImages |
                          Dirty::kText | Dirty::kTheme | Dirty::kWindow |
                          Dirty::kLayout))
      split_chooser_->Render(
          vm.split_chooser, vm.text, vm.client, vm.scale_factor,
          vm.theme.dark ? xaml::ElementTheme::Dark : xaml::ElementTheme::Light,
          vm.images);
    const bool profile = !rendered_ && EnvFlag("KR_UI_PROFILE");
    std::array<std::chrono::steady_clock::time_point, 7> stages{};
    std::array<std::chrono::steady_clock::time_point, 3> theme_stages{};
    const auto mark = [&](std::size_t stage) {
      if (profile)
        stages[stage] = std::chrono::steady_clock::now();
    };
    mark(0);
    const bool boost_open =
        vm.boost_editor && vm.boost_editor->open && !vm.boost_editor->picking;
    const bool sidebar_creation =
        presented_ && vm.workspace_editor.open &&
        vm.workspace_editor.sidebar_creation.has_value();
    modal_open_ = boost_open || vm.settings.state.open ||
                  (vm.workspace_editor.open && !sidebar_creation) ||
                  vm.split_chooser.open || vm.onboarding.open;
    const bool command_was_open = command_bar_.IsOpen();
    rendering_ = true;
    struct RenderScope {
      bool& active;
      ~RenderScope() { active = false; }
    } scope{rendering_};
    if (modal_open_ || sidebar_creation || vm.library.open ||
        vm.command_bar.open || vm.theme_editor.open)
      sidebar_.DismissHoverPopups();
    const auto window_material = vm.theme.window_material;
    if (vm.changed.Has(Dirty::kTheme) ||
        window_material != rendered_window_material_ || !rendered_) {
      rendered_window_material_ = window_material;
      const bool shadows_changed =
          brushes_.show_shadows() != vm.theme.show_shadows;
      const bool menu_style_changed =
          shadows_changed || !rendered_ || brushes_.dark() != vm.theme.dark;
      brushes_.Apply(vm.theme);
      motion_.SetPolicy(vm.theme.customization.reduce_motion,
                        vm.theme.customization.animation_speed);
      icons_.SetThemeAccent(vm.theme);
      if (shadows_changed) {
        for (const auto& target : NativeInputTarget::Roots())
          if (target.element && input_.Owns(target.window))
            brushes_.InstallFlyoutShadowStyle(target.element);
      }
      if (menu_style_changed) {
        for (const auto& root :
             {root_, toolbar_source_ ? toolbar_root_ : Grid{nullptr},
              menu_root_}) {
          if (!root)
            continue;
          menu_.InstallStyle(root);
        }
      }
      if (profile)
        theme_stages[0] = std::chrono::steady_clock::now();
      if (profile)
        theme_stages[1] = std::chrono::steady_clock::now();
      const auto theme =
          vm.theme.dark ? xaml::ElementTheme::Dark : xaml::ElementTheme::Light;
      if (root_.RequestedTheme() != theme)
        root_.RequestedTheme(theme);
      if (toolbar_root_ && toolbar_root_.RequestedTheme() != theme)
        toolbar_root_.RequestedTheme(theme);
      if (profile)
        theme_stages[2] = std::chrono::steady_clock::now();
      icons_.SetPack(vm.theme.icon_pack, rendered_);
      sidebar_.SetIncognito(vm.theme.incognito);
    }
    if (vm.changed.Has(Dirty::kTheme) || vm.changed.Has(Dirty::kWindow) ||
        !rendered_)
      sidebar_.SetLibraryIcon(vm.theme, vm.scale_factor);
    if (vm.changed.Has(Dirty::kText) || !rendered_) {
      const auto direction = vm.text.right_to_left
                                 ? xaml::FlowDirection::RightToLeft
                                 : xaml::FlowDirection::LeftToRight;
      root_.FlowDirection(direction);
      if (toolbar_root_)
        toolbar_root_.FlowDirection(direction);
      header_.SetText(vm.text);
      sidebar_.SetText(vm.text);
      splitter_.SetText(vm.text);
      tabs_.SetText(vm.text);
      if (top_chrome_)
        top_chrome_->SetText(vm.text);
      command_bar_.SetText(vm.text);
      menu_.SetText(vm.text);
      anchors_dirty_ = true;
    }
    mark(1);
    const auto previous_tabs = layout_.tabs;
    const auto previous_toolbar_layout = layout_.toolbar_layout;
    const bool previous_narrow_rail = layout_.narrow_sidebar_rail;
    if (vm.changed.Has(Dirty::kLayout) || vm.changed.Has(Dirty::kWindow) ||
        !rendered_) {
      if (layout_.toolbar_layout != vm.layout.toolbar_layout ||
          layout_.tabs != vm.layout.tabs ||
          layout_.horizontal_compact() != vm.layout.horizontal_compact() ||
          layout_.caption_overlay != vm.layout.caption_overlay ||
          layout_.sidebar_on_right != vm.layout.sidebar_on_right ||
          vm.header.fullscreen) {
        ++caption_hover_serial_;
        ++outside_hover_serial_;
        caption_hover_pending_ = outside_hover_pending_ =
            outside_hover_expired_ = false;
        CancelHorizontalHide();
      }
      const bool caption_metrics_changed =
          layout_.native_titlebar != vm.layout.native_titlebar;
      const auto previous_sidebar_client_band = FloatingSidebarClientBand();
      const auto previous_top_control_rows = TopControlRows();
      const bool toggle_side_changed =
          layout_.sidebar_on_right != vm.layout.sidebar_on_right;
      const bool navigation_slot_changed = layout_.toolbar_sidebar_slot_width !=
                                           vm.layout.toolbar_sidebar_slot_width;
      layout_ = vm.layout;
      UpdateJoinedCaptionOwner(presented_ && layout_.joined_captions);
      if (caption_metrics_changed)
        TraceCaption(CaptionTrace::kCaptionMetricsChanged);
      sidebar_.SetWorkspaceSwipeEnabled(
          vm.settings.layout.flags.Has(LayoutFlag::kWorkspaceSwipe));
      fullscreen_ = vm.header.fullscreen;
      client_ = vm.client;
      scale_ = vm.scale_factor;
      collapsed_chrome_height_ =
          PageFrameMargin(client_, vm.settings.layout.flags, kTokens);
      // Only Sidebar's revealed top strip borrows the top island: an opaque
      // bar beneath the system caption buttons.
      const bool previous_caption_bar = caption_bar_;
      caption_bar_ = layout_.toolbar_layout == ToolbarLayout::kSingle &&
                     !layout_.caption_strip.empty() && !fullscreen_ &&
                     !layout_.quick;
      const bool top_visible = layout_.toolbar_visible || caption_bar_;
      const bool sync_captions =
          caption_bar_ || (layout_.horizontal_compact() && top_visible);
      if (FloatingSidebarClientBand() != previous_sidebar_client_band ||
          (layout_.vertical_top_toolbar() &&
           (toggle_side_changed || navigation_slot_changed)) ||
          TopControlRows() != previous_top_control_rows) {
        if (placement_anchors_pending_)
          PublishCaptionInput(caption_input_blocked_);
        else
          InvalidateChromePlacement();
      }
      if (placement_anchors_pending_)
        frame_.Update({}, {}, fullscreen_);
      else
        frame_.Update(layout_.drag_area(), drag_exclusions_, fullscreen_,
                      presented_ ? layout_.caption_strip : Rect{});
      if (caption_bar_ != previous_caption_bar)
        trace_.Record(
            InputTraceEvent::kCaption, GetFocus(), focus_.generation(),
            static_cast<std::uint64_t>(caption_bar_
                                           ? CaptionTrace::kStripShown
                                           : CaptionTrace::kStripClosing));
      if (!hosted_) {
        titlebar_.SetScale(vm.scale_factor);
        if (!sync_captions || vm.onboarding.open)
          SetNativeCaptionVisible(!fullscreen_ && !layout_.quick &&
                                  (vm.onboarding.open ||
                                   !layout_.caption_overlay ||
                                   (presented_ && layout_.caption_visible)));
        else if (!presented_ || previous_tabs != layout_.tabs ||
                 previous_toolbar_layout != layout_.toolbar_layout ||
                 !caption_reveal_ready_)
          SetNativeCaptionVisible(false);
      }
      if (!sync_captions || !presented_ || previous_tabs != layout_.tabs ||
          previous_toolbar_layout != layout_.toolbar_layout)
        caption_reveal_ready_ = false;
      SetFrameCaptionButtons(hosted_ ? !layout_.caption_overlay ||
                                           layout_.caption_visible
                                     : titlebar_.CaptionVisible());
      // Preserve outgoing rows during a reveal's exit. A layout switch must
      // reparent the list before reconciling the incoming layout's items.
      const bool toolbar_leaving =
          previous_tabs == layout_.tabs &&
          previous_toolbar_layout == layout_.toolbar_layout && !top_visible &&
          reveal_animated_[1] &&
          toolbar_root_.Visibility() == xaml::Visibility::Visible;
      if (!toolbar_leaving) {
        if (!top_chrome_ &&
            (layout_.toolbar_visible || layout_.tabs != TabLayout::kVertical)) {
          EnsureToolbarRoot();
          top_chrome_ = std::make_unique<TopChrome>(context_, header_, tabs_,
                                                    toolbar_root_);
          top_chrome_->SetText(vm.text);
        }
        if (top_chrome_)
          top_chrome_->SetLayout(layout_, sidebar_.Root());
        else
          header_.SetLayout(layout_);
      }
      if (!sidebar_creation) {
        sidebar_.CloseSpaceCreation();
        space_creation_focus_.reset();
      }
      sidebar_.SetIconOnly(layout_.sidebar_icon_only,
                           layout_.narrow_sidebar_rail);
      sidebar_.SetLibraryPlacement(layout_.tabs != TabLayout::kVertical,
                                   header_.LibrarySlot());

      tabs_.SetIconOnly(layout_.sidebar_icon_only, layout_.narrow_sidebar_rail);
      tabs_.SetDockedFrame(layout_.sidebar_on_right,
                           layout_.sidebar_tabs_outset,
                           layout_.sidebar_page_row_inset);
      splitter_.SetLayout(layout_, vm.scale_factor);
      // Only the presented profile's shell shows chrome over a shared frame.
      PlaceIsland(source_, root_, brushes_.sidebar_gradient, island_hide_[0],
                  input_targets_[0], layout_.sidebar, layout_.sidebar_island,
                  layout_.sidebar_visible && presented_, vm.scale_factor);
      if (top_visible && presented_)
        EnsureToolbarIsland();
      if (toolbar_source_) {
        const auto bar = caption_bar_ ? layout_.caption_strip : layout_.toolbar;
        const auto flares = ToolbarFlares(bar);
        PlaceIsland(toolbar_source_, toolbar_root_, brushes_.toolbar_gradient,
                    island_hide_[1], input_targets_[1], bar,
                    ToolbarIsland(flares), top_visible && presented_,
                    vm.scale_factor,
                    layout_.horizontal_compact() &&
                        (vm.command_bar.open || !vm.header.window_active ||
                         horizontal_deactivated_),
                    flares, sync_captions);
      }
      anchors_dirty_ = true;
    }
    if (layout_.horizontal_compact() && layout_.toolbar_visible &&
        vm.command_bar.open) {
      // The address surface is placed before its editor receives focus.
      reveals_[1].FinishShowing();
    }
    const bool native_reveals =
        IsNativeWindowMaterial(vm.settings.appearance.window_material) &&
        !vm.theme.high_contrast;
    if (vm.changed.HasAny(Dirty::kTheme | Dirty::kLayout | Dirty::kWindow) ||
        !rendered_) {
      // Quality glass leaves steady chrome unpainted over the host's system
      // backdrop. Reveals that float over the page keep the opaque gradient.
      const bool native = IsNativeWindowMaterial(vm.theme.window_material);
      const bool clear = vm.theme.transparent_chrome;
      const auto border =
          brushes_.high_contrast()
              ? brushes_.icon
              : brushes_.For(Color{vm.theme.dark
                                       ? kTokens.compact.border
                                       : kTokens.compact.light_border});
      const auto paint = [](const Grid& root, const media::Brush& brush) {
        if (root.Background() != brush)
          root.Background(brush);
      };
      // Hidden layout geometry is not the outgoing surface's geometry. Retain
      // its margins, clipping, opaque floor and shadow until IslandHide runs.
      if (layout_.sidebar_visible) {
        sidebar_surface_.Update(layout_.sidebar, layout_.sidebar_island,
                                layout_.sidebar_overlays, vm.theme.dark,
                                brushes_, vm.theme.show_shadows, vm.theme,
                                native_reveals);
        root_.BorderBrush(border);
        paint(root_,
              (layout_.sidebar_overlays ? native_reveals : native || clear)
                  ? media::Brush(brushes_.transparent)
                  : media::Brush(brushes_.sidebar_gradient));
      }
      if (toolbar_surface_ && (layout_.toolbar_visible || caption_bar_)) {
        const bool floating = layout_.toolbar_overlays || caption_bar_;
        const auto bar = caption_bar_ ? layout_.caption_strip : layout_.toolbar;
        const auto flares = ToolbarFlares(bar);
        const auto island = ToolbarIsland(flares);
        toolbar_surface_->Update(bar, island, floating, vm.theme.dark, brushes_,
                                 vm.theme.show_shadows, vm.theme,
                                 native_reveals,
                                 layout_.horizontal_compact() || caption_bar_);
        toolbar_surface_->UpdateFlares(flares, island, client_, brushes_,
                                       vm.theme, native_reveals);
        toolbar_root_.BorderBrush(border);
        paint(toolbar_root_, (layout_.seamless_toolbar ||
                              (floating ? native_reveals : native || clear))
                                 ? media::Brush(brushes_.transparent)
                                 : media::Brush(brushes_.toolbar_gradient));
      }
      if (!hosted_) {
        caption_floor_ = CaptionFloor(vm.theme, native_reveals);
        titlebar_.ApplyTheme(vm.theme.dark, brushes_.high_contrast(),
                             brushes_.chrome_text.Color(), caption_floor_);
      }
      LayoutSeamlessToolbar();
    }
    UpdateSeamlessToolbarColor(vm);
    menu_.SetAppearance(vm.settings.appearance.flags);
    if (vm.settings.state.open && !settings_)
      settings_ = std::make_unique<SettingsWindow>(parent_, context_);
    if (settings_ &&
        (vm.changed.Has(Dirty::kSettings) || vm.changed.Has(Dirty::kTheme) ||
         vm.changed.Has(Dirty::kContainers) || vm.changed.Has(Dirty::kLayout) ||
         vm.changed.Has(Dirty::kText) || vm.changed.Has(Dirty::kAgent) ||
         vm.changed.Has(Dirty::kPrivacyFeatures) || !rendered_))
      settings_->Render(vm);
    images_.Drop(vm.dropped_images);
    if (vm.changed.Has(Dirty::kImages))
      menu_.RefreshImages(vm.images);
    if (vm.browser_tools.tasks_open && !task_manager_)
      task_manager_ =
          std::make_unique<BrowserToolWindow>(parent_, context_, true);
    if (vm.browser_tools.permissions_open && !permission_manager_)
      permission_manager_ =
          std::make_unique<BrowserToolWindow>(parent_, context_, false);
    if (vm.browser_tools.prompt && !permission_prompt_)
      permission_prompt_ =
          std::make_unique<PermissionPromptView>(parent_, context_);
    if (vm.changed.Has(Dirty::kBrowserTools) || vm.changed.Has(Dirty::kTheme) ||
        vm.changed.Has(Dirty::kWindow) || vm.changed.Has(Dirty::kText) ||
        vm.changed.Has(Dirty::kImages) || !rendered_) {
      if (task_manager_)
        task_manager_->Render(vm);
      if (permission_manager_)
        permission_manager_->Render(vm);
      if (permission_prompt_)
        permission_prompt_->Render(vm);
    }
    if (((vm.command_bar.open && !vm.command_bar.automatic_focus) ||
         vm.theme_editor.open) &&
        menu_.IsOpen())
      menu_.Close();
    if (vm.changed.Has(Dirty::kLayout) || vm.changed.Has(Dirty::kWindow) ||
        vm.changed.Has(Dirty::kTheme) || vm.changed.Has(Dirty::kText))
      menu_.Update(client_, scale_, root_.RequestedTheme(),
                   root_.FlowDirection());
    if (layout_.sidebar_visible)
      sidebar_backdrop_.Render(
          vm.theme, client_, layout_.sidebar,
          brushes_.high_contrast() ||
              (layout_.sidebar_overlays
                   ? native_reveals
                   : IsNativeWindowMaterial(vm.theme.window_material) ||
                         vm.theme.transparent_chrome),
          BackdropPlacement(0, layout_.sidebar));
    if (toolbar_backdrop_ && (layout_.toolbar_visible || caption_bar_)) {
      const auto bar = caption_bar_ ? layout_.caption_strip : layout_.toolbar;
      toolbar_backdrop_->Render(
          vm.theme, client_, bar,
          layout_.seamless_toolbar || brushes_.high_contrast() ||
              (layout_.toolbar_overlays || caption_bar_
                   ? native_reveals
                   : IsNativeWindowMaterial(vm.theme.window_material) ||
                         vm.theme.transparent_chrome),
          BackdropPlacement(1, bar));
    }
    mark(2);
    // An armed or running extension reorder ends with the window's
    // activation. Another Krypton window taking activation sends no app-level
    // deactivation, and a press armed before the drag threshold holds no
    // capture whose loss would end it.
    if (!vm.header.window_active) {
      header_.CancelExtensionDrag();
      menu_.CancelExtensionDrag();
    }
    header_.Render(vm, !hosted_ ? titlebar_.Enabled()
                                : NativeTitleBar::Current(parent_).has_value());
    if (layout_.quick &&
        (!rendered_ ||
         vm.changed.HasAny(Dirty::kLibrary | Dirty::kTheme | Dirty::kLayout |
                           Dirty::kWindow | Dirty::kText))) {
      if (!quick_window_cards_ && vm.quick_window.info)
        quick_window_cards_ =
            std::make_unique<QuickWindowCards>(parent_, context_);
      if (quick_window_cards_)
        quick_window_cards_->Render(vm, presented_, scale_);
    }
    if (vm.changed.HasAny(Dirty::kMultiPage | Dirty::kTheme | Dirty::kText |
                          Dirty::kWindow | Dirty::kLayout) ||
        !rendered_) {
      const auto* prompt =
          presented_ && !fullscreen_ ? vm.glance_prompt : nullptr;
      if (prompt && !glance_prompt_ && delegate_.CanAnswerGlancePrompt()) {
        const std::weak_ptr<int> weak = lifetime_;
        glance_prompt_ = std::make_unique<GlancePromptCard>(
            parent_, context_,
            [this, weak] {
              if (!weak.expired() && glance_prompt_->Owns(GetFocus()))
                glance_return_generation_ = input_interaction_;
            },
            [this, weak] {
              if (weak.expired())
                return;
              if (std::exchange(glance_return_generation_, std::nullopt) ==
                  input_interaction_)
                focus_.Enter(FocusOwner::kPage);
              QueueHoverRefresh();
              QueueFocusReturn();
            });
      }
      if (glance_prompt_)
        glance_prompt_->Render(prompt, vm, client_, scale_);
    }
    mark(3);
    if (!layout_.quick &&
        (!rendered_ ||
         vm.changed.HasAny(Dirty::kTabs | Dirty::kActiveTab | Dirty::kImages |
                           Dirty::kTabPreview | Dirty::kText | Dirty::kTheme |
                           Dirty::kLayout | Dirty::kWindow) ||
         (tabs_.TabRenameOwnsInput() && vm.changed.Has(Dirty::kMultiPage))))
      tabs_.Render(vm);
    if (vm.containers && vm.changed.HasAny(Dirty::kContainers | Dirty::kTheme))
      tabs_.UpdateContainerMarkers(*vm.containers,
                                   vm.changed.Has(Dirty::kTheme));
    mark(4);
    if (vm.changed.Has(Dirty::kThemeEditor) || vm.changed.Has(Dirty::kTheme) ||
        vm.changed.Has(Dirty::kLayout) || vm.changed.Has(Dirty::kWindow) ||
        vm.changed.Has(Dirty::kText) || !rendered_)
      theme_editor_.Render(vm);
    if (vm.changed.Has(Dirty::kSpaces))
      for (const auto& space : vm.spaces)
        if (space.active && space.id != traced_space_) {
          traced_space_ = space.id;
          trace_.Record(workspace_gesture_active_
                            ? InputTraceEvent::kWorkspaceFromGesture
                            : InputTraceEvent::kWorkspaceFromHost,
                        parent_, focus_.generation(), space.id.value);
        }
    if (vm.changed.HasAny(Dirty::kSpaces | Dirty::kTheme) || !rendered_ ||
        previous_narrow_rail != layout_.narrow_sidebar_rail)
      sidebar_.Render(vm.spaces);
    if (vm.changed.HasAny(Dirty::kLibrary | Dirty::kImages | Dirty::kTheme |
                          Dirty::kText | Dirty::kTabs | Dirty::kActiveTab |
                          Dirty::kSpaces | Dirty::kLayout | Dirty::kWindow |
                          Dirty::kCommandBar) ||
        !rendered_) {
      if (!layout_.quick)
        sidebar_.RenderLibrary(vm);
      library_.Render(vm, root_.RequestedTheme());
    }
    if (download_start_serial_ != vm.library.download_start_serial) {
      download_start_serial_ = vm.library.download_start_serial;
      const auto serial = download_start_serial_;
      if (serial && presented_ && motion_.Enabled(brushes_.high_contrast())) {
        PostTask([this, serial, accent = vm.library.palette.accent] {
          if (presented_ && download_start_serial_ == serial &&
              motion_.Enabled(brushes_.high_contrast()))
            PlayDownloadArrival(accent);
        });
      }
    }
    if (vm.changed.Has(Dirty::kActions) || vm.changed.Has(Dirty::kImages))
      anchors_dirty_ = true;
    if (vm.agent.open && presented_ && !agent_) {
      agent_ = std::make_unique<AgentPanel>(parent_, context_);
      for (std::size_t island = 0; island < AgentPanel::kIslands; ++island)
        WireAgentRoot(island);
    }
    if (agent_ && (vm.changed.HasAny(Dirty::kAgent | Dirty::kLayout |
                                     Dirty::kWindow | Dirty::kTheme |
                                     Dirty::kText | Dirty::kPrivacyFeatures |
                                     Dirty::kActions | Dirty::kTabs) ||
                   !rendered_)) {
      if (presented_)
        agent_->Render(vm, root_.RequestedTheme());
      else
        agent_->Close();
    }
    if (sidebar_creation) {
      const bool opening = !sidebar_.SpaceCreationOwnsInput();
      sidebar_.RenderSpaceCreation(vm.workspace_editor, vm.text,
                                   vm.changed.Has(Dirty::kText));
      if (opening) {
        sidebar_.DismissHoverPopups();
        tabs_.DismissHover();
        space_creation_focus_.emplace(
            vm.workspace_editor.serial,
            vm.workspace_editor.sidebar_creation->interaction);
        PostNativeTask(
            [this] { TryFocusSpaceCreation(); },
            winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low);
      }
    } else if (const auto complete = sidebar_.TakeSpaceCreationCompletion();
               complete && *complete == input_interaction_ && presented_ &&
               return_focus_ && input_targets_[0].Owns(GetFocus())) {
      focus_.Enter(FocusOwner::kPage);
      QueueFocusReturn();
    }
    if (vm.workspace_editor.open && !sidebar_creation && !workspace_editor_)
      workspace_editor_ = std::make_unique<WorkspaceEditor>(
          parent_, context_,
          [this](bool blocked) { command_bar_.SetFocusBlocked(blocked); });
    if (workspace_editor_ &&
        (vm.changed.Has(Dirty::kWorkspaceEditor) ||
         vm.changed.Has(Dirty::kText) || vm.changed.Has(Dirty::kTheme) ||
         vm.changed.Has(Dirty::kLayout) || vm.changed.Has(Dirty::kWindow) ||
         !rendered_))
      workspace_editor_->Render(
          sidebar_creation ? WorkspaceEditorVm{} : vm.workspace_editor, vm.text,
          client_, scale_, root_.RequestedTheme(),
          vm.changed.Has(Dirty::kText));
    if (boost_open && !boost_editor_)
      boost_editor_ = std::make_unique<BoostEditor>(parent_, context_);
    if (boost_editor_ && vm.boost_editor &&
        (vm.changed.Has(Dirty::kWorkspaceEditor) ||
         vm.changed.Has(Dirty::kTheme) || vm.changed.Has(Dirty::kLayout) ||
         vm.changed.Has(Dirty::kWindow) || !rendered_))
      boost_editor_->Render(*vm.boost_editor, client_, scale_,
                            root_.RequestedTheme(), vm.theme.accent);
    mark(5);
    if (vm.changed.Has(Dirty::kCommandBar) || vm.changed.Has(Dirty::kActions) ||
        vm.changed.Has(Dirty::kLayout) || vm.changed.Has(Dirty::kWindow) ||
        vm.changed.Has(Dirty::kImages) || vm.changed.Has(Dirty::kTheme) ||
        vm.changed.Has(Dirty::kText) || !rendered_) {
      command_bar_.Render(vm.command_bar, client_, scale_,
                          root_.RequestedTheme(), vm.images);
    }
    if (vm.onboarding.open && !onboarding_)
      onboarding_ = std::make_unique<OnboardingView>(parent_, context_, frame_);
    if (!vm.onboarding.open && onboarding_) {
      onboarding_.reset();
      onboarding_caption_region_.reset();
      anchors_dirty_ = true;
    }
    if (onboarding_ &&
        (vm.changed.HasAny(Dirty::kOnboarding | Dirty::kTheme | Dirty::kText |
                           Dirty::kLayout | Dirty::kWindow | Dirty::kImages |
                           Dirty::kPrivacyFeatures) ||
         !rendered_)) {
      onboarding_->Render(vm);
      const auto width = static_cast<int>(std::lround(client_.width * scale_));
      const auto height =
          static_cast<int>(std::lround(client_.height * scale_));
      if (onboarding_->Window() && width > 0 && height > 0)
        ClipCaption(onboarding_->Window(), client_, scale_, width, height,
                    onboarding_caption_region_, true);
      anchors_dirty_ = true;
    }
    if (!rendered_ || vm.changed.Has(Dirty::kTheme)) {
      const auto brush = HandleBrush();
      sidebar_surface_.DragHandle().SetBrush(brush);
      if (toolbar_surface_)
        toolbar_surface_->DragHandle().SetBrush(brush);
      splitter_.SetHandleBrush(brush);
    }
    if (vm.tab_switcher.open && !tab_switcher_)
      tab_switcher_ = std::make_unique<TabSwitcher>(parent_, context_, [this] {
        SyncFocusSurfaces();
        QueueFocusReturn();
        QueueHoverRefresh();
      });
    if (tab_switcher_ &&
        (vm.changed.HasAny(Dirty::kTabSwitcher | Dirty::kTabs | Dirty::kImages |
                           Dirty::kTheme | Dirty::kText | Dirty::kWindow |
                           Dirty::kLayout) ||
         !rendered_)) {
      tab_switcher_->Render(vm, root_.RequestedTheme());
      if (!vm.tab_switcher.open)
        switcher_keys_ = false;
    }
    if (library_.IsOpen())
      library_.Raise();
    if (command_bar_.IsOpen())
      command_bar_.Raise();
    else if (theme_editor_.IsOpen())
      theme_editor_.Raise();
    else
      menu_.Raise();
    if (tab_switcher_ && tab_switcher_->OwnsInput())
      tab_switcher_->Raise();
    if (onboarding_)
      onboarding_->Raise();
    if (vm.changed.Has(Dirty::kLayout) || vm.changed.Has(Dirty::kWindow) ||
        command_was_open != command_bar_.IsOpen() || !rendered_)
      QueueHoverRefresh();
    const auto focus_generation = focus_.generation();
    SyncFocusSurfaces(false);
    if (focus_generation != focus_.generation())
      QueueFocusReturn();
    if (!rendered_)
      QueueCaptionMetrics();
    rendered_ = true;
    mark(6);
    if (profile) {
      const auto elapsed_ms = [](auto begin, auto end) {
        return std::chrono::duration<double, std::milli>(end - begin).count();
      };
      platform::WriteDefaultLog(
          LogLevel::kInfo,
          std::format("first theme: brushes {:.3f}, captions {:.3f}, XAML "
                      "theme {:.3f}, text {:.3f} ms",
                      elapsed_ms(stages[0], theme_stages[0]),
                      elapsed_ms(theme_stages[0], theme_stages[1]),
                      elapsed_ms(theme_stages[1], theme_stages[2]),
                      elapsed_ms(theme_stages[2], stages[1])));
      const auto ms = [&](std::size_t end) {
        return std::chrono::duration<double, std::milli>(stages[end] -
                                                         stages[end - 1])
            .count();
      };
      platform::WriteDefaultLog(
          LogLevel::kInfo,
          std::format("first native render: theme/text {:.3f}, "
                      "islands/backdrop {:.3f}, header {:.3f}, tabs {:.3f}, "
                      "sidebar/editor {:.3f}, search {:.3f} ms",
                      ms(1), ms(2), ms(3), ms(4), ms(5), ms(6)));
    }
  }

  void PostTask(Task task) override { PostNativeTask(std::move(task)); }
  void PostMenuCloseTask(Task task) override {
    menu_close_task_ = std::move(task);
    DispatchMenuCloseTask();
  }

  void DispatchMenuCloseTask() {
    if (!shown_menu_request_ && !menu_.OwnsInput() && !menu_source_closing_)
      if (auto task = std::exchange(menu_close_task_, {}))
        PostTask(std::move(task));
  }

  void PostNativeTask(
      Task task,
      winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority priority =
          winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Normal) {
    const std::weak_ptr<int> weak = lifetime_;
    root_.DispatcherQueue().TryEnqueue(
        priority, [this, weak, task = std::move(task)]() mutable {
          if (weak.expired())
            return;
          const NativeAppearance::Scope appearance_scope(&appearance_);
          try {
            task();
          } catch (const winrt::hresult_error& error) {
            platform::WriteDefaultLog(
                LogLevel::kError,
                std::format("Native UI task failed (0x{:08X}): {}",
                            static_cast<std::uint32_t>(error.code().value),
                            winrt::to_string(error.message())));
          } catch (...) {
            platform::WriteDefaultLog(LogLevel::kError,
                                      "Native UI task failed");
          }
        });
  }

  void ShowNotification(std::string_view text) override {
    if (client_.empty())
      return;
    const auto& t = design::kTokens.notification;
    notification_.Ensure();
    const auto& root = notification_.Root();
    if (!notification_backdrop_) {
      notification_backdrop_ = std::make_unique<ThemeBackdrop>();
      notification_surface_ = controls::Border();
      notification_label_ = Label(L"", t.font_size);
      notification_label_.FontWeight(kSemiBold);
      notification_label_.VerticalAlignment(xaml::VerticalAlignment::Center);
      notification_label_.TextWrapping(xaml::TextWrapping::Wrap);
      controls::Border inset;
      inset.Padding({t.padding + t.label_margin, t.padding,
                     t.padding + t.label_margin, t.padding});
      inset.Child(notification_label_);
      controls::Grid layers;
      layers.Children().Append(notification_backdrop_->Root());
      layers.Children().Append(inset);
      notification_surface_.Child(layers);
      root.Children().Append(notification_surface_);
    }
    const auto& surface = notification_surface_;
    const auto& label = notification_label_;
    if (brushes_.high_contrast())
      surface.Background(brushes_.menu_background);
    else
      surface.Background(brushes_.transparent);
    SetChromeCorners(surface, UniformCorners(t.radius));
    surface.MinHeight(t.height);
    surface.BorderBrush(brushes_.menu_border);
    surface.BorderThickness(
        UniformThickness(brushes_.high_contrast() ? t.contrast_border : 0));
    label.Text(winrt::to_hstring(text));
    label.Foreground(brushes_.text);
    const auto width_limit = std::max(0.0f, client_.width - 2 * t.margin);
    surface.MaxWidth(width_limit);
    surface.Measure({width_limit, client_.height});
    const auto desired = surface.DesiredSize();
    const float width = std::min(width_limit, desired.Width);
    const Rect frame = PlaceNotification(client_, {width, desired.Height},
                                         layout_.sidebar_on_right);
    const auto color = [](const auto& stop) {
      const auto value = stop.Color();
      return Color::FromArgb(value.A, value.R, value.G, value.B);
    };
    const auto stops = brushes_.toolbar_gradient.GradientStops();
    notification_.Show(frame, scale_, root_.RequestedTheme());
    notification_backdrop_->Render(
        MakeLinearThemeGradient(color(stops.GetAt(0)), color(stops.GetAt(1)),
                                client_),
        0, client_, frame, brushes_.high_contrast());
    notification_fade_.Play(root, motion_, brushes_.high_contrast(), t.fade_ms);
    if (auto peer = xaml::Automation::Peers::FrameworkElementAutomationPeer::
            CreatePeerForElement(label))
      peer.RaiseNotificationEvent(
          xaml::Automation::Peers::AutomationNotificationKind::ActionCompleted,
          xaml::Automation::Peers::AutomationNotificationProcessing::
              ImportantMostRecent,
          winrt::to_hstring(text), L"browser-notification");
    const auto serial = ++notification_serial_;
    const std::weak_ptr<int> weak = lifetime_;
    PostDelayedTask(
        [this, weak, serial] {
          if (!weak.expired() && notification_serial_ == serial) {
            notification_fade_.Stop();
            notification_.Hide();
          }
        },
        std::chrono::milliseconds(static_cast<int>(t.duration_ms)));
  }

  void PostDelayedTask(Task task, std::chrono::milliseconds delay) override {
    if (delay <= std::chrono::milliseconds::zero()) {
      PostTask(std::move(task));
      return;
    }
    delayed_tasks_.Post(root_.DispatcherQueue(), std::move(task), delay);
  }

  // The per-thread hook has already processed removed messages. Keeping this
  // legacy slot as a no-op prevents old host pumps from translating twice.
  bool PreTranslateMessage(const void*) override { return false; }
  bool OwnsWindowFrame() const noexcept override { return true; }

  bool ProcessNativeMessage(const MSG& native) {
    if (EndsPointerInteraction(native.message))
      horizontal_toolbar_press_ = false;
    if (native.message == WM_KEYDOWN || native.message == WM_SYSKEYDOWN ||
        native.message == WM_NCLBUTTONDOWN ||
        native.message == WM_NCRBUTTONDOWN ||
        native.message == WM_NCMBUTTONDOWN ||
        native.message == WM_NCXBUTTONDOWN ||
        native.message == WM_NCPOINTERDOWN ||
        native.message == WM_IME_STARTCOMPOSITION) {
      tabs_.CancelRenameGesture();
      ++input_interaction_;
      ++download_input_serial_;
      delegate_.OnTabRenameInteractionChanged();
    }
    if (native.message == WM_MOUSEWHEEL || native.message == WM_MOUSEHWHEEL ||
        native.message == WM_POINTERWHEEL || native.message == WM_POINTERHWHEEL)
      QueueContextMenuScrollDismissal(native.pt);
    // Settings and its popups have their own XAML root. Let their controls
    // process input before the browser's switcher and focus-loan handlers.
    if (settings_ && settings_->Owns(native.hwnd)) {
      if (pointer_down_ && EndsPointerInteraction(native.message)) {
        pointer_down_ = false;
        QueueFocusReturn();
      }
      return false;
    }
    const bool key_down =
        native.message == WM_KEYDOWN || native.message == WM_SYSKEYDOWN;
    const bool key_up =
        native.message == WM_KEYUP || native.message == WM_SYSKEYUP;
    const bool switcher_open =
        switcher_keys_ || (tab_switcher_ && tab_switcher_->OwnsInput());
    if (key_down && native.wParam == VK_TAB && GetKeyState(VK_CONTROL) < 0 &&
        GetKeyState(VK_MENU) >= 0 && !composing_ && !GetCapture() &&
        (switcher_open || (!BlocksChromeInput() && !BrowserToolsOwnInput() &&
                           !(settings_ && settings_->OwnsInput()) &&
                           !menu_.OwnsInput() && !command_bar_.OwnsInput() &&
                           !theme_editor_.IsOpen() && !HasOpenFlyouts() &&
                           !(boost_editor_ && boost_editor_->OwnsInput())))) {
      const bool handled =
          delegate_.OnTabSwitcherMoved(GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
      if (handled) {
        switcher_keys_ = true;
        tabs_.DismissHover();
        sidebar_.DismissHoverPopups();
        return true;
      }
    }
    if (switcher_open) {
      if ((key_up &&
           (native.wParam == VK_CONTROL || native.wParam == VK_LCONTROL ||
            native.wParam == VK_RCONTROL) &&
           GetKeyState(VK_CONTROL) >= 0) ||
          (key_down && native.wParam == VK_RETURN)) {
        switcher_keys_ = false;
        if (tab_switcher_)
          tab_switcher_->Close();
        delegate_.OnTabSwitcherAccepted(
            std::numeric_limits<std::size_t>::max());
        SyncFocusSurfaces();
        QueueFocusReturn();
        return true;
      }
      if (key_down && (native.wParam == VK_ESCAPE || native.wParam == VK_F6)) {
        switcher_keys_ = false;
        if (tab_switcher_)
          tab_switcher_->Close();
        delegate_.OnTabSwitcherDismissed();
        SyncFocusSurfaces();
        QueueFocusReturn();
        return true;
      }
      if (key_down && (native.wParam == VK_LEFT || native.wParam == VK_RIGHT ||
                       native.wParam == VK_UP || native.wParam == VK_DOWN)) {
        const int columns = tab_switcher_ ? tab_switcher_->Columns() : 1;
        const int delta = native.wParam == VK_LEFT    ? -1
                          : native.wParam == VK_RIGHT ? 1
                          : native.wParam == VK_UP    ? -columns
                                                      : columns;
        (void)delegate_.OnTabSwitcherMoved(delta);
        return true;
      }
    }
    if (key_down && native.wParam == VK_ESCAPE &&
        (header_.IsExtensionDragging() || menu_.IsExtensionDragging())) {
      header_.CancelExtensionDrag();
      menu_.CancelExtensionDrag();
      return true;
    }
    if ((native.message == WM_KEYDOWN || native.message == WM_SYSKEYDOWN) &&
        native.wParam == VK_ESCAPE && tabs_.IsDragging()) {
      // Escape ends a sidebar drag. Consume it here, before the key hand-back
      // below would retarget it to the page.
      tabs_.CancelDrag();
      return true;
    }
    if (native.message == WM_IME_STARTCOMPOSITION)
      composing_ = true;
    if (native.message == WM_IME_ENDCOMPOSITION) {
      composing_ = false;
      QueueFocusReturn();
    }
    if (native.message == WM_KEYDOWN && native.wParam == VK_F12 &&
        GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) < 0)
      trace_.Dump();
    if (IsPointerPress(native.message)) {
      tabs_.CancelRenameGesture();
      ++download_input_serial_;
      OnPointerPress(native.hwnd, native.pt);
    } else if (command_bar_.IsOpen() && (native.message == WM_NCLBUTTONDOWN ||
                                         native.message == WM_NCRBUTTONDOWN ||
                                         native.message == WM_NCMBUTTONDOWN ||
                                         native.message == WM_NCXBUTTONDOWN ||
                                         native.message == WM_NCPOINTERDOWN))
      DismissCommandBarAt(native.pt);
    else if (EndsPointerInteraction(native.message)) {
      pointer_down_ = false;
      QueueFocusReturn();
    } else if ((native.message == WM_MOUSEMOVE ||
                native.message == WM_NCMOUSEMOVE ||
                native.message == WM_POINTERUPDATE) &&
               !NativeInputTarget::Contains(native.hwnd) &&
               NativeInputTarget::Contains(GetFocus()))
      // XAML can miss the exit into the native page. Return keyboard focus
      // on that crossing, after the pointer has finished using chrome.
      QueueFocusReturn();
    else if (key_down && !composing_ &&
             NativeInputTarget::Contains(native.hwnd) &&
             FocusWithinSteadyRoot()) {
      // Pointer focus must not strand page typing when the cursor stays over
      // chrome. Tab/F6 deliberately enter keyboard navigation instead.
      if (native.wParam == VK_TAB || native.wParam == VK_F6) {
        SyncFocusSurfaces();
        if (focus_.owner() != FocusOwner::kTransient) {
          focus_.Enter(FocusOwner::kKeyboardChrome);
          return_focus_ = nullptr;
        }
      } else if (return_focus_) {
        ReturnFocus(true);
        if (HostFocus(GetFocus()))
          // The input hook retargets this original queued key to the host.
          return false;
        // Capture, a held button or an open surface can delay the hand-back.
        // Keep the pointer loan and its destination until that blocker ends.
        QueueFocusReturn();
      }
    }
    if (trace_menus_ &&
        (native.message == WM_LBUTTONDOWN || native.message == WM_RBUTTONDOWN ||
         native.message == WM_NCLBUTTONDOWN ||
         native.message == WM_POINTERDOWN)) {
      wchar_t window_class[128]{};
      GetClassNameW(native.hwnd, window_class, 128);
      const auto hit = SendMessageW(parent_, WM_NCHITTEST, 0,
                                    MAKELPARAM(native.pt.x, native.pt.y));
      Log(LogLevel::kWarning,
          "menu trace: input hwnd {} class {} message {} screen {},{} hit {} "
          "open {}",
          reinterpret_cast<std::uintptr_t>(native.hwnd),
          winrt::to_string(std::wstring_view(window_class)), native.message,
          native.pt.x, native.pt.y, hit, menu_.IsOpen());
    }
    if (key_down && HandleGlancePromptKey(native.wParam))
      return true;
    if (library_.IsOpen()) {
      const bool escape =
          (native.message == WM_KEYDOWN || native.message == WM_SYSKEYDOWN) &&
          native.wParam == VK_ESCAPE;
      if (!menu_.IsOpen() && escape) {
        if (library_.IsComposing())
          return false;
        if (library_.HandleEscape())
          return true;
        library_.Close();
        delegate_.OnLibraryDismissed();
        SyncFocusSurfaces();
        return true;
      }
      if (IsPointerPress(native.message) &&
          GetAncestor(native.hwnd, GA_ROOT) == parent_) {
        auto point = native.pt;
        if (ScreenToClient(parent_, &point)) {
          const Point cursor{static_cast<float>(point.x) / scale_,
                             static_cast<float>(point.y) / scale_};
          if (!library_.Contains(cursor) && !menu_.Contains(cursor)) {
            // Dismiss before dispatch, without consuming the outside click.
            library_.Close();
            delegate_.OnLibraryDismissed();
            SyncFocusSurfaces();
          }
        }
      }
    }
    if (menu_.IsOpen()) {
      if ((native.message == WM_KEYDOWN || native.message == WM_SYSKEYDOWN) &&
          native.wParam == VK_ESCAPE) {
        menu_.Close();
        return true;
      }
      const bool pointer_down = native.message == WM_LBUTTONDOWN ||
                                native.message == WM_RBUTTONDOWN ||
                                native.message == WM_MBUTTONDOWN ||
                                native.message == WM_XBUTTONDOWN ||
                                native.message == WM_NCLBUTTONDOWN ||
                                native.message == WM_NCRBUTTONDOWN;
      // Native popup windows receive their own clicks. The browser's child
      // HWNDs need explicit light dismissal across the XAML island boundary.
      if (pointer_down && GetAncestor(native.hwnd, GA_ROOT) == parent_) {
        auto point = native.pt;
        if (ScreenToClient(parent_, &point) &&
            !menu_.Contains({static_cast<float>(point.x) / scale_,
                             static_cast<float>(point.y) / scale_}))
          menu_.Close();
      }
    }
    const bool revealable =
        !layout_.caption_reveal.empty() ||
        (!layout_.sidebar.empty() &&
         (!layout_.sidebar_visible || layout_.sidebar_overlays)) ||
        (!layout_.toolbar.empty() &&
         (!layout_.toolbar_visible || layout_.toolbar_overlays));
    const bool top_handle_available =
        !drag_handle_bands_[0].empty() || !drag_handle_bands_[1].empty();
    if (IsPointerPress(native.message) ||
        EndsPointerInteraction(native.message))
      QueueHoverRefresh();
    if ((revealable || top_handle_available) &&
        native.message == WM_NCMOUSEMOVE &&
        native.hwnd != reveal_leave_window_) {
      TRACKMOUSEEVENT request{sizeof(request), TME_LEAVE | TME_NONCLIENT,
                              native.hwnd, 0};
      if (TrackMouseEvent(&request))
        reveal_leave_window_ = native.hwnd;
    } else if (native.message == WM_NCMOUSELEAVE &&
               native.hwnd == reveal_leave_window_) {
      reveal_leave_window_ = nullptr;
    }
    const bool handle_hover_event =
        top_handle_available &&
        (top_handle_hovered_ || native.hwnd == parent_ ||
         native.message == WM_NCMOUSEMOVE || native.message == WM_NCMOUSELEAVE);
    if ((revealable || handle_hover_event || sidebar_.HasActiveHoverPopup()) &&
        (native.message == WM_MOUSEMOVE || native.message == WM_NCMOUSEMOVE ||
         native.message == WM_MOUSELEAVE || native.message == WM_NCMOUSELEAVE))
      QueueHoverRefresh();
    // A transition to the native page can bypass WinUI's PointerExited.
    if (tab_previews_.IsPointerPreview() &&
        (native.message == WM_MOUSEMOVE || native.message == WM_NCMOUSEMOVE ||
         native.message == WM_POINTERUPDATE ||
         native.message == WM_MOUSELEAVE || native.message == WM_NCMOUSELEAVE))
      QueueHoverRefresh();
    return windows::PreTranslateMessage(&native);
  }

  bool FullContextMenuRequested() const noexcept override {
    return GetKeyState(VK_SHIFT) < 0;
  }

  void ShowMenu(std::uint32_t request,
                const MenuTree& tree,
                Rect anchor,
                const ImageStore& images,
                MenuKind kind) override {
    const bool refresh = shown_menu_request_ == request;
    if (!refresh) {
      menu_close_task_ = {};
      horizontal_toolbar_menu_ =
          layout_.horizontal_compact() && layout_.toolbar_visible &&
          kind != MenuKind::kPage &&
          layout_.toolbar.Contains(
              {anchor.x + anchor.width / 2, anchor.y + anchor.height / 2});
      CancelPendingTabRename();
      pending_folder_rename_.reset();
      tabs_.CancelRenameGesture();
      tabs_.CloseTabRenameEditor();
      sidebar_.DismissHoverPopups();
      if (command_bar_.IsOpen())
        command_bar_.Close();
      if (const HWND focus = HostFocus(GetFocus()))
        return_focus_ = focus;
      shown_menu_request_ = request;
      focus_.SetSurface(FocusSurface::kMenu, true);
      tabs_.DismissHover();
      trace_.Record(InputTraceEvent::kSurface, GetFocus(), focus_.generation(),
                    request);
    }
    if (refresh ? menu_source_request_ != request
                : tree.panel || layout_.sidebar_visible ||
                      layout_.toolbar_visible) {
      menu_.Show(request, tree, anchor, images, kind, layout_, root_,
                 toolbar_root_, client_, scale_);
      return;
    }
    // A transient popup owner keeps host-surface menus available when all
    // steady chrome is hidden. It exists only while the popup needs it.
    if (!menu_source_) {
      menu_root_ = Grid();
      brushes_.Install(menu_root_);
      menu_.InstallStyle(menu_root_);
      menu_source_ = hosting::DesktopWindowXamlSource();
      const auto island_parent = input_targets_[2].IslandParent(parent_);
      winrt::check_bool(island_parent.has_value());
      menu_source_.Initialize(
          winrt::Microsoft::UI::GetWindowIdFromWindow(*island_parent));
      menu_source_.ShouldConstrainPopupsToWorkArea(true);
      menu_source_.Content(menu_root_);
      winrt::check_bool(
          input_targets_[2]
              .Initialize(winrt::Microsoft::UI::GetWindowFromWindowId(
                              menu_source_.SiteBridge().WindowId()),
                          menu_root_)
              .has_value());
    }
    if (!refresh) {
      menu_source_request_ = request;
      menu_source_closing_ = false;
      menu_root_.RequestedTheme(root_.RequestedTheme());
      menu_root_.FlowDirection(root_.FlowDirection());
      island_hide_[2].BeforeShow();
      menu_source_.SiteBridge().MoveAndResize(
          {static_cast<std::int32_t>(std::lround(client_.x * scale_)),
           static_cast<std::int32_t>(std::lround(client_.y * scale_)), 1, 1});
    }
    ShellLayout popup_layout;
    popup_layout.sidebar = {client_.x, client_.y, 1 / scale_, 1 / scale_};
    popup_layout.sidebar_visible = true;
    if (!menu_root_.IsLoaded()) {
      const std::weak_ptr<int> weak = lifetime_;
      menu_loaded_ = menu_root_.Loaded(
          winrt::auto_revoke,
          [this, weak, request, owned_tree = tree, anchor, kind,
           images = &images, popup_layout](auto&&, auto&&) {
            if (weak.expired() || shown_menu_request_ != request || !presented_)
              return;
            menu_loaded_.revoke();
            menu_.Show(request, owned_tree, anchor, *images, kind, popup_layout,
                       menu_root_, menu_root_, client_, scale_);
          });
      if (!refresh)
        menu_source_.SiteBridge().Show();
      return;
    }
    if (!refresh)
      menu_source_.SiteBridge().Show();
    menu_.Show(request, tree, anchor, images, kind, popup_layout, menu_root_,
               menu_root_, client_, scale_);
  }

  void TraceTabRename(TabRenameTrace reason) override {
    trace_.Record(InputTraceEvent::kTabRename, parent_, input_interaction_,
                  static_cast<std::uint64_t>(reason));
  }

  void QueueInlineRenameFocusReturn() {
    const auto interaction = input_interaction_;
    PostTask([this, interaction] {
      if (interaction != input_interaction_ || !presented_ ||
          tabs_.TabRenameOwnsInput() || !return_focus_)
        return;
      SyncFocusSurfaces();
      if (focus_.owner() != FocusOwner::kText)
        return;
      const auto focused = GetFocus();
      for (const auto& target : NativeInputTarget::Roots())
        if (input_.Owns(target.window) && target.Owns(focused))
          if (const auto root = target.XamlRoot();
              root &&
              AcceptsText(xaml::Input::FocusManager::GetFocusedElement(root)))
            return;
      focus_.Enter(FocusOwner::kPointerChrome);
      QueueFocusReturn();
    });
  }

  void QueueInlineRenamePageDismissal() {
    const auto session = tabs_.InlineRenameSession();
    if (!session)
      return;
    const auto interaction = input_interaction_;
    // Win32 focus can leave while the island still remembers its TextBox.
    PostNativeTask([this, session, interaction] {
      if (presented_ && interaction == input_interaction_ &&
          tabs_.InlineRenameSession() == session && HostFocus(GetFocus())) {
        tabs_.CloseTabRenameEditor(/*return_focus=*/false);
        SyncFocusSurfaces(false);
      }
    });
  }

  bool IsPopupFocusReturn(HWND target, HWND previous) const noexcept {
    if (!target || !previous)
      return false;
    const auto previous_root = GetAncestor(previous, GA_ROOT);
    const auto target_root = GetAncestor(target, GA_ROOT);
    // A WinUI popup can restore the owning island after it raises Closed.
    // Keep the input serial for that hop, and invalidate it for other moves.
    if (previous_root && previous_root != target_root &&
        GetWindow(previous_root, GW_OWNER)) {
      if ((library_.OwnsFocus(target) && library_.OwnsFocus(previous)) ||
          ((sidebar_.SpaceCreationOwnsInput() || pending_folder_rename_) &&
           input_targets_[0].Owns(target) && input_targets_[0].Owns(previous)))
        return true;
    }
    return hiding_menu_island_ && input_targets_[2].Owns(previous) &&
           (HostFocus(target) || input_targets_[0].Owns(target) ||
            input_targets_[1].Owns(target) || library_.OwnsFocus(target));
  }

  void TryFocusSpaceCreation() {
    if (!space_creation_focus_ || !sidebar_.SpaceCreationOwnsInput())
      return;
    const auto [serial, interaction] = *space_creation_focus_;
    if (interaction != input_interaction_) {
      space_creation_focus_.reset();
      delegate_.OnSidebarSpaceCreationCanceled(serial);
      return;
    }
    if (shown_menu_request_ || menu_.OwnsInput() || menu_source_closing_)
      return;
    space_creation_focus_.reset();
    if (modal_open_ || !CanFocusDeferredEditor() || !layout_.sidebar_visible ||
        !IsWindowVisible(WindowOf(source_))) {
      delegate_.OnSidebarSpaceCreationCanceled(serial);
      return;
    }
    if (const auto current = HostFocus(GetFocus()))
      return_focus_ = current;
    else if (!return_focus_)
      return_focus_ = parent_;
    if (!sidebar_.FocusSpaceCreation(serial))
      delegate_.OnSidebarSpaceCreationCanceled(serial);
  }

  void CancelPendingTabRename() override {
    tabs_.CancelArmedRename();
    if (pending_tab_rename_)
      TraceTabRename(TabRenameTrace::kPresentationChanged);
    pending_tab_rename_.reset();
    ++tab_rename_request_;
  }

  void FocusNative(Anchor target) override {
    delegate_.OnTabRenameInteractionChanged();
    // The host moves keyboard focus into chrome on purpose; keep it there.
    focus_.Enter(FocusOwner::kKeyboardChrome);
    return_focus_ = nullptr;
    pending_focus_ = target;
    TryNativeFocus();
  }

  void TryNativeFocus() {
    if (!pending_focus_ ||
        (!layout_.sidebar_visible && !layout_.toolbar_visible))
      return;
    const auto target = *pending_focus_;
    pending_focus_.reset();
    bool focused = header_.FocusNative(target);
    if (!focused && target.kind == AnchorKind::kTab)
      focused = tabs_.FocusNative(TabId{target.id});
    if (!focused && target.kind == AnchorKind::kElement) {
      const auto element = static_cast<Element>(target.id);
      focused = element == Element::kSidebar
                    ? tabs_.Root().Focus(xaml::FocusState::Programmatic)
                    : sidebar_.FocusNative(element) ||
                          (top_chrome_ && top_chrome_->FocusNative(element));
    }
    if (!focused)
      pending_focus_ = target;
  }

  void DismissMenu(std::uint32_t request) noexcept override try {
    if (shown_menu_request_ != request)
      return;
    shown_menu_request_ = 0;
    menu_loaded_.revoke();
    {
      closing_menu_ = true;
      struct CloseScope {
        bool& closing;
        ~CloseScope() { closing = false; }
      } scope{closing_menu_};
      menu_.Close();
      HideMenuSource();
    }
    QueueTabRenameEditor();
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Menu popup owner could not hide");
  }

  bool RequestTabRenameEditor(TabId tab,
                              TabId anchor,
                              std::string_view title) override {
    if (!presented_ ||
        (!layout_.sidebar_visible && !layout_.tab_strip_visible &&
         !library_.TabsFor(anchor))) {
      TraceTabRename(TabRenameTrace::kAnchorUnavailable);
      return false;
    }
    pending_tab_rename_ = PendingTabRename{
        .tab = tab, .anchor = anchor, .title = std::string(title)};
    ++tab_rename_request_;
    QueueTabRenameEditor();
    return true;
  }

  void RequestFolderRenameEditor(SpaceId space, FolderId folder) override {
    const bool from_library = library_.ShowsSpaceCards();
    if (!presented_ ||
        (!from_library &&
         (!layout_.sidebar_visible || layout_.tabs != TabLayout::kVertical ||
          layout_.sidebar_icon_only || layout_.narrow_sidebar_rail)))
      return;
    if (library_.OwnsInput() && !from_library) {
      library_.CloseThen(
          [this, space, folder] { RequestFolderRenameEditor(space, folder); });
      return;
    }
    pending_folder_rename_ =
        PendingFolderRename{space, folder, input_interaction_, from_library};
    QueueFolderRenameEditor();
  }

  void QueueFolderRenameEditor() {
    if (!pending_folder_rename_ || folder_rename_queued_)
      return;
    folder_rename_queued_ = true;
    PostNativeTask(
        [this] {
          folder_rename_queued_ = false;
          if (!pending_folder_rename_)
            return;
          const auto& pending = *pending_folder_rename_;
          const bool placed = pending.from_library
                                  ? library_.ShowsSpaceCards()
                                  : pending.space == traced_space_ &&
                                        layout_.sidebar_visible &&
                                        layout_.tabs == TabLayout::kVertical &&
                                        !layout_.sidebar_icon_only &&
                                        !layout_.narrow_sidebar_rail;
          if (pending.interaction != input_interaction_ || !presented_ ||
              !placed) {
            pending_folder_rename_.reset();
            return;
          }
          if (shown_menu_request_ || menu_.OwnsInput() || closing_menu_ ||
              menu_source_closing_)
            return;
          tabs_.DismissHover();
          sidebar_.DismissHoverPopups();
          if (HasOpenFlyouts())
            return;
          auto* rows = pending.from_library
                           ? library_.TabsFor(pending.space, pending.folder)
                           : &tabs_;
          if (!rows)
            return;
          const auto rename =
              std::exchange(pending_folder_rename_, std::nullopt);
          if (BlocksChromeInput() || command_bar_.OwnsInput() ||
              !(rename->from_library ? CanHandleDeferredMenuInput()
                                     : CanFocusDeferredEditor()))
            return;
          if (const auto page = HostFocus(GetFocus()))
            return_focus_ = page;
          else if (!return_focus_)
            return_focus_ = parent_;
          if (!rows->ShowInlineFolderRenameEditor(rename->folder))
            QueueFocusReturn();
        },
        winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low);
  }

  void QueueTabRenameEditor() {
    if (!pending_tab_rename_)
      return;
    if (shown_menu_request_ || menu_.OwnsInput() || closing_menu_ ||
        menu_source_closing_) {
      TraceTabRename(TabRenameTrace::kWaitingForMenuClose);
      return;
    }
    const auto request = tab_rename_request_;
    PostNativeTask(
        [this, request] {
          if (request != tab_rename_request_ || !pending_tab_rename_)
            return;
          if (shown_menu_request_ || menu_.OwnsInput() || closing_menu_ ||
              menu_source_closing_) {
            TraceTabRename(TabRenameTrace::kWaitingForMenuClose);
            return;
          }
          auto rename = std::exchange(pending_tab_rename_, std::nullopt);
          if (!CanHandleDeferredMenuInput() || HasOpenFlyouts()) {
            TraceTabRename(TabRenameTrace::kInputOwnedElsewhere);
          } else if (library_.OwnsInput()) {
            auto* rows = library_.TabsFor(rename->anchor);
            TraceTabRename(rows && rows->ShowTabRenameEditor(rename->tab,
                                                             rename->anchor,
                                                             rename->title)
                               ? TabRenameTrace::kOpened
                               : TabRenameTrace::kAnchorUnavailable);
          } else if (!layout_.sidebar_visible && !layout_.tab_strip_visible) {
            TraceTabRename(TabRenameTrace::kAnchorUnavailable);
          } else {
            tabs_.DismissHover();
            sidebar_.DismissHoverPopups();
            TraceTabRename(tabs_.ShowTabRenameEditor(
                               rename->tab, rename->anchor, rename->title)
                               ? TabRenameTrace::kOpened
                               : TabRenameTrace::kAnchorUnavailable);
          }
          QueueFocusReturn();
        },
        winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low);
  }

  Result<void> RegisterGlassBackdrop(
      const GlassBackdropResource& resource) override {
    return glass_.Register(resource);
  }
  Result<void> SubmitGlassBackdrop(const GlassBackdropFrame& frame) override {
    return glass_.Submit(frame);
  }
  Result<void> DropGlassBackdrop(std::uint64_t id) override {
    return glass_.Drop(id);
  }

 private:
  void PlayDownloadArrival(Color accent) {
    if (layout_.quick || layout_.card.empty())
      return;
    const auto center = [](Rect rect) {
      return Point{rect.x + rect.width / 2, rect.y + rect.height / 2};
    };
    const bool vertical = layout_.tabs == TabLayout::kVertical;
    const bool control_visible =
        vertical ? layout_.sidebar_visible && !layout_.sidebar_icon_only
                 : layout_.toolbar_visible;
    const auto library = control_visible ? sidebar_.LibraryBounds() : Rect{};
    const auto fallback =
        vertical ? Point{layout_.sidebar_on_right ? client_.right() : client_.x,
                         std::max(client_.y,
                                  client_.bottom() -
                                      kTokens.download_arrival.bottom_inset)}
                 : Point{client_.x + client_.width / 2, client_.y};
    if (!download_arrival_)
      download_arrival_ = std::make_unique<DownloadArrival>(parent_);
    download_arrival_->Play(client_, center(layout_.card),
                            library.empty() ? fallback : center(library),
                            scale_, root_.RequestedTheme(), brushes_, motion_,
                            accent);
  }

  bool HasOpenFlyouts(const xaml::FrameworkElement& inside = nullptr,
                      bool toolbar_only = false) const {
    const auto toolbar_xaml_root = toolbar_only && toolbar_root_
                                       ? toolbar_root_.XamlRoot()
                                       : xaml::XamlRoot{nullptr};
    for (const auto& target : NativeInputTarget::Roots())
      if (input_.Owns(target.window) && !HiddenTopLevel(target.window))
        if (const auto root = target.XamlRoot())
          if (!toolbar_only || root == toolbar_xaml_root)
            for (const auto& popup :
                 media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root)) {
              const auto child = popup.Child();
              // Passive tooltips and the popover containing this row may stay
              // open.
              if (!child.try_as<controls::ToolTip>() &&
                  (!inside || !child || !WithinRoot(inside, child)))
                return true;
            }
    return false;
  }

  bool DownloadDragOwnsInput(const xaml::FrameworkElement& row) const {
    const auto root = row.XamlRoot();
    if (!root || shown_menu_request_ || menu_source_request_ ||
        command_bar_.OwnsInput() || BrowserToolsOwnInput() ||
        (settings_ && settings_->OwnsInput()) ||
        (boost_editor_ && boost_editor_->OwnsInput()) ||
        (tab_switcher_ && tab_switcher_->OwnsInput()) ||
        (library_.OwnsInput() && !library_.Shows(root)) || HasOpenFlyouts(row))
      return false;

    // XAML has released the row. Windows can still report capture on the
    // input window that delivered the gesture. Only accept that root's capture.
    const auto capture = GetCapture();
    for (const auto& target : NativeInputTarget::Roots())
      if (input_.Owns(target.window) && target.XamlRoot() == root)
        return IsWindowVisible(target.window) &&
               (!capture || (input_.Owns(capture) && target.Owns(capture)));
    return false;
  }

  std::move_only_function<void()> BeginFileDrag(
      const xaml::FrameworkElement& source,
      std::move_only_function<void()> cancel) {
    if (download_drag_source_)
      return {};
    const std::weak_ptr<int> weak = lifetime_;
    auto finish = [this, weak] {
      if (weak.expired())
        return;
      download_drag_source_ = nullptr;
      cancel_download_drag_ = nullptr;
      focus_.SetSurface(FocusSurface::kDownloadDrag, false);
      QueueHoverRefresh();
      if (presented_ && input_.Owns(GetForegroundWindow()) && GetFocus())
        QueueFocusReturn();
    };
    download_drag_source_ = source;
    cancel_download_drag_ = std::move(cancel);
    focus_.SetSurface(FocusSurface::kDownloadDrag, true);
    QueueHoverRefresh();
    return finish;
  }

  void CancelFileDrag() {
    // Cancellation can complete synchronously and clear ownership.
    if (auto cancel = std::move(cancel_download_drag_))
      cancel();
  }

  bool BrowserToolsOwnInput() const noexcept {
    return (permission_prompt_ && permission_prompt_->OwnsInput()) ||
           (permission_manager_ && permission_manager_->OwnsInput()) ||
           (task_manager_ && task_manager_->OwnsInput());
  }
  bool HandleGlancePromptKey(WPARAM key) {
    if (!glance_prompt_ || !glance_prompt_->IsOpen() || composing_ ||
        (key != VK_ESCAPE && key != VK_F6) || GetKeyState(VK_CONTROL) < 0 ||
        GetKeyState(VK_MENU) < 0 || GetCapture())
      return false;
    SyncFocusSurfaces();
    if (focus_.owner() == FocusOwner::kTransient)
      return false;
    if (key == VK_ESCAPE)
      return glance_prompt_->Answer(true);
    const auto current = GetFocus();
    if (glance_prompt_->Owns(current)) {
      focus_.Enter(FocusOwner::kPage);
      QueueFocusReturn();
      return true;
    }
    const auto host = HostFocus(current);
    if (!host || pointer_down_ || GetKeyState(VK_LBUTTON) < 0 ||
        GetKeyState(VK_RBUTTON) < 0)
      return false;
    if (!glance_prompt_->Focus())
      return false;
    return_focus_ = host;
    focus_.Enter(FocusOwner::kKeyboardChrome);
    return true;
  }

  void SyncFocusSurfaces(bool inspect_popups = true) {
    focus_.SetSurface(FocusSurface::kSidebarReveal, reveal_closing_[0]);
    focus_.SetSurface(FocusSurface::kToolbarReveal, reveal_closing_[1]);
    focus_.SetSurface(FocusSurface::kGlancePrompt,
                      glance_prompt_ && glance_prompt_->IsClosing());
    focus_.SetSurface(FocusSurface::kMenu,
                      shown_menu_request_ || menu_.OwnsInput() ||
                          menu_source_request_ || menu_source_closing_);
    focus_.SetSurface(FocusSurface::kSearch, command_bar_.OwnsInput());
    focus_.SetSurface(FocusSurface::kEditor,
                      (tab_switcher_ && tab_switcher_->OwnsInput()) ||
                          sidebar_.SpaceCreationOwnsInput() ||
                          tabs_.TabRenameOwnsInput() ||
                          theme_editor_.IsOpen() ||
                          (boost_editor_ && boost_editor_->OwnsInput()));
    focus_.SetSurface(FocusSurface::kLibrary, library_.OwnsInput());
    focus_.SetSurface(FocusSurface::kModal,
                      modal_open_ || BrowserToolsOwnInput() ||
                          (settings_ && settings_->OwnsInput()) ||
                          (boost_editor_ && boost_editor_->OwnsInput()));
    if (inspect_popups)
      focus_.SetSurface(FocusSurface::kFlyout, HasOpenFlyouts());
  }

  bool HoverPopupAllowed(const xaml::FrameworkElement& preview,
                         bool active) const {
    if ((tab_switcher_ && tab_switcher_->OwnsInput()) || modal_open_ ||
        sidebar_.SpaceCreationOwnsInput() || BrowserToolsOwnInput() ||
        (settings_ && settings_->OwnsInput()) || url_drag_active_ ||
        (boost_editor_ && boost_editor_->OwnsInput()) || composing_ ||
        menu_.OwnsInput() || command_bar_.OwnsInput() ||
        theme_editor_.IsOpen() || library_.OwnsInput() ||
        GetAncestor(GetForegroundWindow(), GA_ROOTOWNER) !=
            GetAncestor(parent_, GA_ROOTOWNER))
      return false;
    bool owns_popup = false;
    for (const auto& target : NativeInputTarget::Roots())
      if (input_.Owns(target.window) && !HiddenTopLevel(target.window))
        if (const auto root = target.XamlRoot())
          for (const auto& popup :
               media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root)) {
            // The native popup may still own input during its closing phase.
            // GetOpenPopupsForXamlRoot retains it until that phase finishes.
            if (popup.Child().try_as<controls::ToolTip>())
              continue;
            bool own = WithinRoot(preview, popup.Child());
            // A flyout's logical content is available before its presenter has
            // completed template realization and attached the visual parents.
            for (auto child = popup.Child(); child && !own;) {
              own = child == preview;
              const auto content = child.try_as<controls::ContentControl>();
              child = content ? content.Content().try_as<xaml::UIElement>()
                              : xaml::UIElement{nullptr};
            }
            if (!own)
              return false;
            owns_popup = true;
          }
    return active || owns_popup ||
           (!GetCapture() && GetKeyState(VK_LBUTTON) >= 0 &&
            GetKeyState(VK_RBUTTON) >= 0 && GetKeyState(VK_MBUTTON) >= 0 &&
            GetKeyState(VK_XBUTTON1) >= 0 && GetKeyState(VK_XBUTTON2) >= 0);
  }

  bool WorkspaceGesturesAllowed() const {
    return !(tab_switcher_ && tab_switcher_->OwnsInput()) &&
           !BlocksChromeInput() && !BrowserToolsOwnInput() &&
           !url_drag_active_ &&
           !(boost_editor_ && boost_editor_->OwnsInput()) && !composing_ &&
           layout_.sidebar_visible && !menu_.OwnsInput() &&
           !command_bar_.OwnsInput() && !theme_editor_.IsOpen() &&
           !library_.OwnsInput() && !HasOpenFlyouts() &&
           GetAncestor(GetForegroundWindow(), GA_ROOTOWNER) ==
               GetAncestor(parent_, GA_ROOTOWNER);
  }

  void SetPresented(bool presented) override {
    if (presented_ == presented)
      return;
    presented_ = presented;
    sidebar_.SetMediaPresented(presented && !horizontal_deactivated_);
    ++input_interaction_;
    ++download_input_serial_;
    ++caption_hover_serial_;
    ++outside_hover_serial_;
    caption_hover_pending_ = outside_hover_pending_ = outside_hover_expired_ =
        false;
    CancelHorizontalHide();
    horizontal_toolbar_press_ = false;
    delegate_.OnTabRenameInteractionChanged();
    input_.SetEnabled(presented);
    if (!presented) {
      sidebar_.CloseSpaceCreation();
      space_creation_focus_.reset();
      pending_folder_rename_.reset();
      menu_close_task_ = {};
      header_.CancelExtensionDrag();
      menu_.CancelExtensionDrag();
      UpdateJoinedCaptionOwner(false);
      sdk_move_size_ = false;
      HideDragHandles();
      drag_handle_bands_ = {};
      frame_.ClearDragHandles();
      PublishCaptionInput(false);
      if (auto* row = context_.download_press)
        row->CancelPress();
      // A profile switch removes the drag's source surface.
      CancelFileDrag();
      // The Shell has already dismissed its transient state. Close native
      // popups now and release pointer/focus bookkeeping like a deactivation.
      menu_.Close();
      ++tab_rename_request_;
      tabs_.CloseTabRenameEditor();
      command_bar_.Close();
      theme_editor_.Close();
      library_.Close();
      if (glance_prompt_)
        glance_prompt_->Hide();
      if (quick_window_cards_)
        quick_window_cards_->Hide();
      if (download_arrival_)
        download_arrival_->Stop();
      if (agent_)
        agent_->Close();
      if (tab_switcher_)
        tab_switcher_->Close();
      sidebar_.DismissHoverPopups();
      pending_focus_.reset();
      composing_ = false;
      pointer_down_ = false;
      tabs_.ResetPointerState();
      return_focus_ = nullptr;
    } else if (hosted_) {
      if (const auto metrics = NativeTitleBar::Current(parent_))
        delegate_.OnNativeTitleBarChanged(*metrics);
    }
    // Re-place both islands and anchors on the next render.
    rendered_ = false;
    anchors_dirty_ = true;
  }

  void OnActivationChanged(bool active) {
    ++input_interaction_;
    ++download_input_serial_;
    QueueHoverRefresh();
    delegate_.OnTabRenameInteractionChanged();
    focus_.SetActive(active);
    horizontal_deactivated_ = !active;
    sidebar_.SetMediaPresented(presented_ && active);
    trace_.Record(InputTraceEvent::kActivation, GetFocus(), focus_.generation(),
                  active);
    if (active) {
      // Win32 may restore the island that held pointer focus before Alt+Tab.
      if (GetFocus())
        QueueFocusReturn();
      return;
    }
    header_.SetCaptionPointer(std::nullopt, false);
    header_.CancelExtensionDrag();
    menu_.CancelExtensionDrag();
    sdk_move_size_ = false;
    HideDragHandles();
    // The target can activate during a drop. WinUI owns a running drag.
    if (auto* row = context_.download_press)
      row->CancelPress();
    CancelHorizontalHide();
    horizontal_toolbar_press_ = false;
    if (layout_.horizontal_compact()) {
      toolbar_hovered_ = false;
      delegate_.OnToolbarRevealChanged(false);
    }
    switcher_keys_ = false;
    ++tab_rename_request_;
    tabs_.CloseTabRenameEditor();
    if (tab_switcher_)
      tab_switcher_->Close();
    delegate_.OnTabSwitcherDismissed();
    url_drag_active_ = false;
    pending_focus_.reset();
    composing_ = false;
    pointer_down_ = false;
    tabs_.ResetPointerState();
  }

  void WirePointerSource(bool toolbar, RootEvents& events) {
    WirePointer(toolbar ? toolbar_root_ : root_,
                WindowOf(toolbar ? toolbar_source_ : source_), events);
  }

  void WirePointer(const Grid& root, HWND window, RootEvents& events) {
    if (events.pointer)
      return;
    if (!root.XamlRoot())
      return;
    const auto island = root.XamlRoot().ContentIsland();
    if (!island)
      return;
    events.pointer =
        winrt::Microsoft::UI::Input::InputPointerSource::GetForIsland(island);
    // A root's Loaded can precede the island's input-source connection.
    if (!events.pointer)
      return;
    events.pressed = events.pointer.PointerPressed([this](auto&&, auto&&) {
      // Lifted islands deliver this press directly, outside the host message
      // hook. XAML may already have armed a row's rename gesture.
      ++input_interaction_;
      pointer_down_ = true;
    });
    events.released =
        events.pointer.PointerReleased([this, window](auto&&, auto&&) {
          pointer_down_ = false;
          if (std::exchange(horizontal_toolbar_press_, false))
            QueueHoverRefresh();
          trace_.Record(InputTraceEvent::kRelease, window, focus_.generation());
          QueueFocusReturn();
        });
    events.capture_lost =
        events.pointer.PointerCaptureLost([this, window](auto&&, auto&&) {
          pointer_down_ = false;
          horizontal_toolbar_press_ = false;
          trace_.Record(InputTraceEvent::kCaptureLost, window,
                        focus_.generation());
          const int primary =
              GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
          tabs_.CancelPointerInteraction(GetAsyncKeyState(primary) < 0);
          QueueHoverRefresh();
          QueueFocusReturn();
        });
    events.routed_away =
        events.pointer.PointerRoutedAway([this, window](auto&&, auto&&) {
          trace_.Record(InputTraceEvent::kPointerRoute, window,
                        focus_.generation(), 0);
          pointer_down_ = false;
          horizontal_toolbar_press_ = false;
          tabs_.CancelPointerInteraction();
          if (auto* row = context_.download_press)
            row->CancelPress();
          QueueHoverRefresh();
          QueueFocusReturn();
        });
    events.routed_released =
        events.pointer.PointerRoutedReleased([this, window](auto&&, auto&&) {
          trace_.Record(InputTraceEvent::kPointerRoute, window,
                        focus_.generation(), 1);
          pointer_down_ = false;
          horizontal_toolbar_press_ = false;
          tabs_.CancelPointerInteraction(false);
          QueueHoverRefresh();
          QueueFocusReturn();
        });
  }

  void InitializeIsland(hosting::DesktopWindowXamlSource& target_source,
                        const Grid& root,
                        NativeInputTarget& target) {
    hosting::DesktopWindowXamlSource source;
    const auto island_parent = target.IslandParent(parent_);
    winrt::check_bool(island_parent.has_value());
    source.Initialize(
        winrt::Microsoft::UI::GetWindowIdFromWindow(*island_parent));
    // A new bridge has no placed bounds. It must not receive client input
    // until PlaceIsland has published a layout for it.
    source.SiteBridge().Hide();
    source.ShouldConstrainPopupsToWorkArea(true);
    source.Content(root);
    if (!target.Initialize(WindowOf(source), root)) {
      source.Content(nullptr);
      source.Close();
      throw winrt::hresult_error(E_FAIL);
    }
    target_source = std::move(source);
  }

  void LayoutSeamlessToolbar() {
    if (!layout_.seamless_toolbar || !toolbar_root_)
      return;
    if (!seamless_visual_) {
      Grid layer;
      layer.IsHitTestVisible(false);
      Grid::SetRowSpan(layer, 3);
      const auto visual =
          hosting::ElementCompositionPreview::GetElementVisual(layer);
      const auto compositor = visual.Compositor();
      seamless_visual_ = compositor.CreateSpriteVisual();
      seamless_visual_.IsVisible(false);
      seamless_brush_ = compositor.CreateColorBrush();
      seamless_visual_.Brush(seamless_brush_);
      seamless_clip_ = compositor.CreateRectangleClip();
      seamless_visual_.Clip(seamless_clip_);
      hosting::ElementCompositionPreview::SetElementChildVisual(
          layer, seamless_visual_);
      toolbar_root_.Children().InsertAt(0, layer);
    }
    const auto& band = layout_.seamless_band;
    // Clip to the placed physical row shared with the page at fractional DPI.
    const auto edge = [this](float from, float to) {
      return static_cast<float>(std::lround(to * scale_) -
                                std::lround(from * scale_)) /
             scale_;
    };
    const float width = edge(band.x, band.right());
    const float height = edge(band.y, band.bottom());
    const winrt::Windows::Foundation::Numerics::float2 size{width, height};
    if (seamless_visual_.Size() != size)
      seamless_visual_.Size(size);
    const winrt::Windows::Foundation::Numerics::float3 offset{
        edge(layout_.toolbar.x, band.x), edge(layout_.toolbar.y, band.y), 0};
    if (seamless_visual_.Offset() != offset)
      seamless_visual_.Offset(offset);
    const float radius =
        std::min({layout_.card_radius, band.width / 2, band.height});
    if (seamless_clip_.Right() != width)
      seamless_clip_.Right(width);
    if (seamless_clip_.Bottom() != height)
      seamless_clip_.Bottom(height);
    const winrt::Windows::Foundation::Numerics::float2 corner{radius, radius};
    if (seamless_clip_.TopLeftRadius() != corner) {
      seamless_clip_.TopLeftRadius(corner);
      seamless_clip_.TopRightRadius(corner);
    }
  }

  void UpdateSeamlessToolbarColor(const ShellViewModel& vm) {
    const Color color = !layout_.seamless_toolbar || !seamless_visual_ ? Color{}
                        : vm.toolbar_page_color.argb
                            ? vm.toolbar_page_color
                            : Color{vm.theme.palette->page_background};
    if (color == seamless_color_) {
      if (!color.argb && vm.changed.Has(Dirty::kTheme))
        header_.ApplyPagePalette(std::nullopt);
      return;
    }
    const auto next =
        color.argb ? std::optional{PageToolbarPalette(color)} : std::nullopt;
    if (seamless_palette_ != next) {
      seamless_palette_ = next;
      header_.ApplyPagePalette(seamless_palette_);
    }
    icons_.SetToolbarAccent(color, next ? &*next : nullptr);

    const auto previous = std::exchange(seamless_color_, color);
    if (!seamless_visual_)
      return;
    if (!previous.argb || !color.argb)
      seamless_visual_.IsVisible(color.argb != 0);
    if (color.argb && previous.argb && presented_ && vm.header.window_active &&
        motion_.Enabled(brushes_.high_contrast())) {
      if (!seamless_fade_) {
        seamless_fade_ =
            seamless_brush_.Compositor().CreateColorKeyFrameAnimation();
        seamless_fade_.InterpolationColorSpace(
            composition::CompositionColorSpace::Rgb);
        seamless_fade_.InsertExpressionKeyFrame(0, L"this.StartingValue");
        seamless_fade_.StopBehavior(
            composition::AnimationStopBehavior::SetToFinalValue);
      }
      seamless_fade_.InsertKeyFrame(1, NativeColor(color));
      seamless_fade_.Duration(
          Ms(motion_.Duration(kTokens.motion.seamless_toolbar_ms)));
      seamless_brush_.StartAnimation(L"Color", seamless_fade_);
    } else {
      seamless_brush_.StopAnimation(L"Color");
      if (color.argb)
        seamless_brush_.Color(NativeColor(color));
    }
  }

  void EnsureToolbarRoot() {
    if (toolbar_root_)
      return;
    Grid root;
    AddRow(root, 0, xaml::GridUnitType::Pixel);
    AddRow(root, 0, xaml::GridUnitType::Pixel);
    AddRow(root, 1, xaml::GridUnitType::Star);
    root.RequestedTheme(root_.RequestedTheme());
    root.FlowDirection(root_.FlowDirection());
    root.Background(brushes_.toolbar_gradient);
    toolbar_root_ = std::move(root);
  }

  void EnsureToolbarIsland() {
    if (toolbar_source_)
      return;
    EnsureToolbarRoot();
    if (!toolbar_backdrop_) {
      toolbar_backdrop_.emplace();
      Grid::SetRowSpan(toolbar_backdrop_->Root(), 3);
      toolbar_root_.Children().InsertAt(0, toolbar_backdrop_->Root());
    }
    if (!toolbar_surface_) {
      toolbar_surface_.emplace();
      toolbar_surface_->Initialize(toolbar_root_);
      toolbar_surface_->DragHandle().SetBrush(HandleBrush());
    }
    brushes_.Install(toolbar_root_);
    menu_.InstallStyle(toolbar_root_);
    InitializeIsland(toolbar_source_, toolbar_surface_->Root(),
                     input_targets_[1]);
    try {
      if (auto result = frame_.AttachIsland(WindowOf(toolbar_source_)); !result)
        throw winrt::hresult_error(E_FAIL,
                                   winrt::to_hstring(result.error().message));
      WireRoot(true, events_[1]);
      toolbar_drop_ = std::make_unique<UrlDropTarget>(context_, toolbar_root_);
    } catch (...) {
      events_[1].Reset();
      input_targets_[1].Reset();
      toolbar_source_.Content(nullptr);
      toolbar_source_.Close();
      toolbar_source_ = nullptr;
      throw;
    }
  }

  void WireRoot(bool toolbar, RootEvents& events) {
    const auto& root = toolbar ? toolbar_root_ : root_;
    const auto& source = toolbar ? toolbar_source_ : source_;
    events.native_focus = source.GotFocus(
        winrt::auto_revoke, [this](auto&&, auto&&) { QueueFocusReturn(); });
    events.depart =
        source.TakeFocusRequested(winrt::auto_revoke, [this](auto&&, auto&&) {
          // Keep page traversal and text focus under host control.
          trace_.Record(InputTraceEvent::kNavigationExit, GetFocus(),
                        focus_.generation());
          focus_.Enter(FocusOwner::kPage);
          return_focus_ = parent_;
          delegate_.OnFocusPageRequested();
        });
    events.layout =
        root.LayoutUpdated(winrt::auto_revoke, [this](auto&&, auto&&) {
          glass_.Layout();
          // LayoutUpdated is raised for every tree's pass. While the placed
          // roots settle, publish once after both have been laid out.
          if (!settling_layout_)
            PublishAnchors();
          TryNativeFocus();
          // A popup can close without changing the focused XAML element.
          // Revisit an explicit page request on that layout notification.
          if (focus_.owner() == FocusOwner::kPage && return_focus_ &&
              NativeInputTarget::Contains(GetFocus()))
            QueueFocusReturn();
        });
    // XAML restores focus here when a local flyout, such as a folder menu,
    // closes.
    events.focused =
        root.GotFocus(winrt::auto_revoke, [this, toolbar](auto&&, auto&&) {
          const auto xaml_root = (toolbar ? toolbar_root_ : root_).XamlRoot();
          const auto focused =
              xaml_root
                  ? xaml::Input::FocusManager::GetFocusedElement(xaml_root)
                  : nullptr;
          if (AcceptsText(focused)) {
            tabs_.CancelArmedRename();
            if (!menu_.OwnsInput() && !menu_source_closing_)
              delegate_.OnTabRenameInteractionChanged();
            focus_.Enter(FocusOwner::kText);
          }
          QueueFocusReturn();
        });
    events.key = root.KeyDown(
        winrt::auto_revoke,
        [this](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
          HandleChromeKey(args);
        });
    events.fallback = root.ProcessKeyboardAccelerators(
        winrt::auto_revoke,
        [this](auto&&,
               const xaml::Input::ProcessKeyboardAcceleratorEventArgs& args) {
          if (!args.Handled() && input_.ForwardUnhandledKey(
                                     static_cast<std::uint32_t>(args.Key())))
            args.Handled(true);
        });
    events.entered = root.PointerEntered(
        winrt::auto_revoke, [this](auto&&, auto&&) { QueueHoverRefresh(); });
    events.exited =
        root.PointerExited(winrt::auto_revoke, [this](auto&&, auto&&) {
          QueueHoverRefresh();
          QueueFocusReturn();
        });
    events.loaded =
        root.Loaded(winrt::auto_revoke, [this, toolbar](auto&&, auto&&) {
          AttachFrameIslands();
          WirePointerSource(toolbar, events_[toolbar ? 1 : 0]);
          const std::weak_ptr<int> weak = lifetime_;
          PostTask([this, toolbar, weak] {
            if (!weak.expired())
              WirePointerSource(toolbar, events_[toolbar ? 1 : 0]);
          });
        });
    if (root.IsLoaded())
      WirePointerSource(toolbar, events);
    events.context = root.RightTapped(
        winrt::auto_revoke,
        [this, toolbar](auto&&,
                        const xaml::Input::RightTappedRoutedEventArgs& args) {
          const auto point = args.GetPosition(toolbar ? toolbar_root_ : root_);
          const auto region = toolbar ? layout_.toolbar : layout_.sidebar;
          delegate_.OnMenuRequested(
              MenuKind::kSidebar, 0,
              {point.X + region.x, point.Y + region.y, 0, 0});
          args.Handled(true);
        });
    events.keyboard_context = root.ContextRequested(
        winrt::auto_revoke,
        [this, toolbar](auto&&,
                        const xaml::Input::ContextRequestedEventArgs& args) {
          foundation::Point pointer;
          if (toolbar || !FullContextMenuRequested() ||
              !CanHandleDeferredMenuInput() || menu_.OwnsInput() ||
              HasOpenFlyouts() || AcceptsText(args.OriginalSource()) ||
              args.TryGetPosition(nullptr, pointer))
            return;
          const auto target =
              args.OriginalSource().try_as<xaml::FrameworkElement>();
          const auto anchor = target ? Bounds(target) : Rect{};
          if (anchor.empty())
            return;
          args.Handled(true);
          context_.request_menu(MenuKind::kSidebar, 0, anchor);
        });
  }

  void HandleChromeKey(const xaml::Input::KeyRoutedEventArgs& args) {
    using Keys = winrt::Windows::UI::Core::CoreVirtualKeyStates;
    const auto down = [](VirtualKey key) {
      return (winrt::Microsoft::UI::Input::InputKeyboardSource::
                  GetKeyStateForCurrentThread(key) &
              Keys::Down) != Keys::None;
    };
    const bool primary = down(VirtualKey::Control) &&
                         !down(VirtualKey::Shift) && !down(VirtualKey::Menu);
    if (primary &&
        (args.Key() == VirtualKey::L || args.Key() == VirtualKey::T) &&
        input_.ForwardUnhandledKey(static_cast<std::uint32_t>(args.Key()))) {
      args.Handled(true);
      return;
    }
    if (primary && args.Key() == VirtualKey::L)
      delegate_.OnCommandBarRequested();
    else if (primary && args.Key() == VirtualKey::T)
      delegate_.OnNewTab();
    else if (args.Key() == VirtualKey::Escape)
      delegate_.OnFocusPageRequested();
    else
      return;
    args.Handled(true);
  }

  // The Agent panel's islands are steady chrome: pointer loans, text fields,
  // shortcuts and the page hand-back follow the sidebar's rules.
  void WireAgentRoot(std::size_t island) {
    auto& events = agent_events_[island];
    const auto& root = agent_->Root(island);
    const auto& source = agent_->Source(island);
    events.native_focus = source.GotFocus(
        winrt::auto_revoke, [this](auto&&, auto&&) { QueueFocusReturn(); });
    events.depart =
        source.TakeFocusRequested(winrt::auto_revoke, [this](auto&&, auto&&) {
          trace_.Record(InputTraceEvent::kNavigationExit, GetFocus(),
                        focus_.generation());
          focus_.Enter(FocusOwner::kPage);
          return_focus_ = parent_;
          delegate_.OnFocusPageRequested();
        });
    events.focused = root.GotFocus(
        winrt::auto_revoke, [this](auto&&, const xaml::RoutedEventArgs& args) {
          if (AcceptsText(args.OriginalSource())) {
            focus_.Enter(FocusOwner::kText);
            return_focus_ = nullptr;
          }
          QueueFocusReturn();
        });
    events.key = root.KeyDown(
        winrt::auto_revoke,
        [this](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
          HandleChromeKey(args);
        });
    events.fallback = root.ProcessKeyboardAccelerators(
        winrt::auto_revoke,
        [this](auto&&,
               const xaml::Input::ProcessKeyboardAcceleratorEventArgs& args) {
          if (!args.Handled() && input_.ForwardUnhandledKey(
                                     static_cast<std::uint32_t>(args.Key())))
            args.Handled(true);
        });
    events.entered = root.PointerEntered(
        winrt::auto_revoke, [this](auto&&, auto&&) { QueueHoverRefresh(); });
    events.exited =
        root.PointerExited(winrt::auto_revoke, [this](auto&&, auto&&) {
          QueueHoverRefresh();
          QueueFocusReturn();
        });
    events.loaded =
        root.Loaded(winrt::auto_revoke, [this, island](auto&&, auto&&) {
          WireAgentPointer(island);
          const std::weak_ptr<int> weak = lifetime_;
          PostTask([this, island, weak] {
            if (!weak.expired())
              WireAgentPointer(island);
          });
        });
    if (root.IsLoaded())
      WireAgentPointer(island);
  }

  void WireAgentPointer(std::size_t island) {
    if (agent_)
      WirePointer(agent_->Root(island), agent_->Window(island),
                  agent_events_[island]);
  }

  void ReleaseReveals() {
    HideMenuSource();
    if (pending_tab_rename_ && !menu_source_closing_)
      TraceTabRename(TabRenameTrace::kMenuClosed);
    QueueTabRenameEditor();
    QueueHoverRefresh();
  }

  void HideMenuSource() {
    if (!menu_source_ || !std::exchange(menu_source_request_, 0u))
      return;
    menu_source_closing_ = true;
    const auto bridge = menu_source_.SiteBridge();
    island_hide_[2].Hide(
        WindowOf(menu_source_), menu_root_.DispatcherQueue(),
        [this, weak = std::weak_ptr<int>(lifetime_), bridge] {
          if (weak.expired())
            return;
          // Settle the close even if the native hide fails;
          // a closing state left set would keep the menu's
          // input ownership and block the rename editor.
          {
            hiding_menu_island_ = true;
            struct EndMenuHide {
              bool& hiding;
              ~EndMenuHide() { hiding = false; }
            } end{hiding_menu_island_};
            try {
              bridge.Hide();
            } catch (const winrt::hresult_error&) {
              platform::WriteDefaultLog(LogLevel::kWarning,
                                        "Menu island could not hide");
            }
          }
          menu_source_closing_ = false;
          DispatchMenuCloseTask();
          if (space_creation_focus_)
            PostNativeTask([this] { TryFocusSpaceCreation(); });
          if (pending_tab_rename_)
            TraceTabRename(TabRenameTrace::kMenuClosed);
          QueueTabRenameEditor();
          QueueFolderRenameEditor();
          QueueFocusReturn();
        });
    // Neither run nor queued: the dispatcher is shutting down, and no later
    // turn will finish this close.
    if (menu_source_closing_ && !island_hide_[2].IsPending())
      menu_source_closing_ = false;
  }

  void DismissCommandBarAt(POINT screen_point) {
    if (!ScreenToClient(parent_, &screen_point))
      return;
    const Point point{static_cast<float>(screen_point.x) / scale_,
                      static_cast<float>(screen_point.y) / scale_};
    if (!command_bar_.Contains(point))
      command_bar_.Dismiss();
  }

  // Steady chrome borrows Win32 keyboard focus while the pointer uses it and
  // while a menu is open over the host. Keep it until the pointer leaves, so
  // focus loss cannot reset hover or cancel a control's pending click. Win32
  // never hands focus back from a child window; return it on that crossing,
  // unless the user is typing in a chrome field or using a flyout. A press on
  // host content takes it back at once, before the host handles the press.
  void OnPointerPress(HWND target, POINT point) {
    header_.CancelExtensionDrag();
    menu_.CancelExtensionDrag();
    horizontal_toolbar_press_ = layout_.horizontal_compact() &&
                                layout_.toolbar_visible &&
                                input_targets_[1].Owns(target);
    ++input_interaction_;
    delegate_.OnTabRenameInteractionChanged();
    if (settings_)
      settings_->OnPointerPress(target);
    if (command_bar_.IsOpen())
      DismissCommandBarAt(point);
    const HWND focus = GetFocus();
    trace_.Record(InputTraceEvent::kPress, target, focus_.generation(),
                  reinterpret_cast<std::uintptr_t>(focus));
    pending_focus_.reset();
    const bool registered = NativeInputTarget::Contains(target);
    const bool chrome = registered || PointerWithinChrome(point);
    trace_.Record(InputTraceEvent::kPointerTarget, target, focus_.generation(),
                  (registered ? 1u : 0u) | (chrome ? 2u : 0u) |
                      (menu_.IsOpen() ? 4u : 0u));
    if (chrome) {
      focus_.Enter(FocusOwner::kPointerChrome);
      if (const HWND host = HostFocus(focus))
        return_focus_ = host;
      else if (!return_focus_)
        return_focus_ = parent_;
    } else if (target == parent_ || IsChild(parent_, target)) {
      focus_.Enter(FocusOwner::kPage);
      if (const auto page = HostFocus(focus))
        return_focus_ = page;
      else if (!HostFocus(return_focus_) || !IsWindowVisible(return_focus_))
        return_focus_ = HostFocus(target) ? target : parent_;
      if (focus && NativeInputTarget::Contains(focus) && input_.Owns(focus) &&
          !GetCapture())
        SetFocus(return_focus_);
    }
  }

  // The host window, or its own child, that holds keyboard focus.
  HWND HostFocus(HWND focus) const noexcept {
    return focus && (focus == parent_ || IsChild(parent_, focus)) &&
                   !NativeInputTarget::Contains(focus)
               ? focus
               : nullptr;
  }

  bool PointerWithinChrome(
      std::optional<POINT> screen_point = std::nullopt) const {
    POINT cursor{};
    if (screen_point)
      cursor = *screen_point;
    else if (!GetCursorPos(&cursor))
      return false;
    const HWND under = WindowFromPoint(cursor);
    if (!input_.Owns(under))
      return false;
    if (NativeInputTarget::Contains(under))
      return true;
    if (!ScreenToClient(parent_, &cursor))
      return false;
    const Point point{static_cast<float>(cursor.x) / scale_,
                      static_cast<float>(cursor.y) / scale_};
    // Desktop popup input HWNDs can be owned by the host rather than by the
    // registered island. Use live popup bounds before treating their press as
    // a page click; stealing Win32 focus here cancels WinUI's pending Click.
    if (menu_.Contains(point))
      return true;
    for (const auto& target : NativeInputTarget::Roots())
      if (input_.Owns(target.window) && !HiddenTopLevel(target.window))
        if (const auto root = target.XamlRoot()) {
          for (const auto& popup :
               media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root)) {
            const auto child = popup.Child().try_as<xaml::FrameworkElement>();
            if (!child)
              continue;
            if (Bounds(child).Contains(point))
              return true;
          }
        }
    return (layout_.sidebar_visible && layout_.sidebar.Contains(point)) ||
           (layout_.toolbar_visible && layout_.toolbar.Contains(point));
  }

  bool FocusWithinSteadyRoot() const {
    const HWND focus = GetFocus();
    std::size_t index = 0;
    for (const auto& [source, root] :
         {std::pair{source_, root_}, std::pair{toolbar_source_, toolbar_root_},
          std::pair{menu_source_, menu_root_}}) {
      const HWND window = WindowOf(source);
      const bool owns = input_targets_[index++].Owns(focus);
      if (!window || !owns)
        continue;
      const auto xaml_root = root ? root.XamlRoot() : nullptr;
      const auto element =
          xaml_root ? xaml::Input::FocusManager::GetFocusedElement(xaml_root)
                    : nullptr;
      return WithinRoot(element, root);
    }
    foundation::IInspectable element{nullptr};
    return agent_ && agent_->FocusInRoot(focus, element);
  }

  bool FocusWithinVisibleIsland(HWND focus) const {
    const std::array sources{source_, toolbar_source_, menu_source_};
    for (std::size_t index = 0; index < sources.size(); ++index)
      if (input_targets_[index].Owns(focus) &&
          !island_hide_[index].IsParked() &&
          IsWindowVisible(WindowOf(sources[index])))
        return true;
    return agent_ && agent_->ShowsFocus(focus);
  }

  void QueueFocusReturn() {
    if (!return_focus_ || focus_return_queued_ || url_drag_active_ ||
        download_drag_source_ || pending_tab_rename_)
      return;
    SyncFocusSurfaces();
    focus_return_queued_ = true;
    const auto generation = focus_.generation();
    const std::weak_ptr<int> weak = lifetime_;
    // Low priority runs after XAML restores focus from a closing flyout.
    if (!root_.DispatcherQueue().TryEnqueue(
            winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
            [this, weak, generation] {
              if (weak.expired())
                return;
              focus_return_queued_ = false;
              try {
                SyncFocusSurfaces();
                if (generation != focus_.generation()) {
                  QueueFocusReturn();
                  return;
                }
                if (!pending_tab_rename_ && focus_.CanReturn(generation))
                  ReturnFocus();
              } catch (...) {
                platform::WriteDefaultLog(LogLevel::kWarning,
                                          "Keyboard focus could not return");
              }
            }))
      focus_return_queued_ = false;
  }

  void ReturnFocus(bool keyboard = false) {
    if (!presented_ || !input_.Owns(GetForegroundWindow()))
      return;
    HWND target = return_focus_;
    if (target && (!HostFocus(target) || !IsWindowVisible(target)))
      target = return_focus_ = parent_;
    const HWND focus = GetFocus();
    // A drag or held press settles on its release.
    SyncFocusSurfaces();
    if (url_drag_active_ || sdk_move_size_ || frame_.InFrameLoop() ||
        !focus_.CanReturn(focus_.generation()) || composing_ || pointer_down_ ||
        !target || !focus || !HostFocus(target) || !IsWindow(target) ||
        !IsWindowVisible(target) || rendering_ || command_bar_.IsOpen() ||
        theme_editor_.IsOpen() || menu_.IsOpen() || GetCapture() ||
        GetKeyState(VK_LBUTTON) < 0 || GetKeyState(VK_RBUTTON) < 0 ||
        GetKeyState(VK_MBUTTON) < 0 || GetKeyState(VK_XBUTTON1) < 0 ||
        GetKeyState(VK_XBUTTON2) < 0)
      return;
    if (focus == target)
      return;
    returning_focus_ = true;
    struct ReturnScope {
      bool& returning;
      ~ReturnScope() { returning = false; }
    } scope{returning_focus_};
    // Hidden input-site HWNDs still belong to their visible island. Check the
    // pointer before the hidden-window fallback too, so it cannot bypass the
    // pointer loan and reset an in-progress chrome interaction.
    if (!keyboard && focus_.owner() == FocusOwner::kPointerChrome &&
        FocusWithinVisibleIsland(focus) && PointerWithinChrome())
      return;
    if (!IsWindowVisible(focus) && NativeInputTarget::Contains(focus) &&
        input_.Owns(focus)) {
      SetFocus(target);
      return;
    }
    std::size_t index = 0;
    for (const auto& [source, root] :
         {std::pair{source_, root_}, std::pair{toolbar_source_, toolbar_root_},
          std::pair{menu_source_, menu_root_}}) {
      const HWND window = WindowOf(source);
      const bool owns = input_targets_[index++].Owns(focus);
      if (!window || !owns)
        continue;
      const auto xaml_root = root ? root.XamlRoot() : nullptr;
      const auto element =
          xaml_root ? xaml::Input::FocusManager::GetFocusedElement(xaml_root)
                    : nullptr;
      if (WithinRoot(element, root)) {
        if (AcceptsText(element)) {
          focus_.Enter(FocusOwner::kText);
          return_focus_ = nullptr;
        } else {
          // Dispatcher priority alone does not mean that XAML has finished
          // its pointer interaction. Keep focus while the cursor is still
          // over native UI, including owned popups, even between presses.
          // Keep the destination through a late Win32 focus grab after exit.
          // Keyboard interaction and semantic focus requests end the loan.
          trace_.Record(InputTraceEvent::kReturn, target, focus_.generation());
          SetFocus(target);
        }
      }
      return;
    }
    if (glance_prompt_ && glance_prompt_->Owns(focus)) {
      if (focus_.owner() == FocusOwner::kPage || !PointerWithinChrome()) {
        trace_.Record(InputTraceEvent::kReturn, target, focus_.generation());
        SetFocus(target);
      }
      return;
    }
    // The docked panel's islands follow the same rules; its popups keep
    // focus until they close.
    if (foundation::IInspectable element{nullptr};
        agent_ && agent_->FocusInRoot(focus, element)) {
      if (AcceptsText(element)) {
        focus_.Enter(FocusOwner::kText);
        return_focus_ = nullptr;
      } else {
        trace_.Record(InputTraceEvent::kReturn, target, focus_.generation());
        SetFocus(target);
      }
    }
  }

  bool UrlDragChanged(Point point, bool active) override {
    if (!active && ((sidebar_drop_ && sidebar_drop_->IsReadingDrop()) ||
                    (toolbar_drop_ && toolbar_drop_->IsReadingDrop())))
      return false;
    url_drag_active_ = active;
    url_drag_point_ = point;
    if (active)
      tabs_.DismissHover();
    QueueHoverRefresh();
    if (!active)
      QueueFocusReturn();
    return active &&
           ((layout_.sidebar_visible && layout_.sidebar.Contains(point)) ||
            (layout_.toolbar_visible && layout_.toolbar.Contains(point)) ||
            layout_.sidebar_hover.Contains(point) ||
            layout_.toolbar_hover.Contains(point));
  }
  void QueueContextMenuScrollDismissal(POINT screen) {
    if (scroll_dismiss_queued_ || !CanHandleDeferredMenuInput())
      return;
    const auto generation = menu_.ContextMenuGeneration();
    const auto folder = tabs_.OpenFolderMenu();
    if (!generation && !folder)
      return;
    if (WheelInsideMenu(screen))
      return;
    scroll_dismiss_queued_ = true;
    const auto interaction = input_interaction_;
    const auto focus_generation = focus_.generation();
    PostTask([this, generation, folder, interaction, focus_generation, screen] {
      scroll_dismiss_queued_ = false;
      if (interaction != input_interaction_ ||
          focus_generation != focus_.generation() ||
          !CanHandleDeferredMenuInput() || WheelInsideMenu(screen))
        return;
      if (generation)
        menu_.DismissContextMenu(*generation);
      if (interaction == input_interaction_ &&
          focus_generation == focus_.generation() &&
          CanHandleDeferredMenuInput() && folder &&
          tabs_.OpenFolderMenu() == folder)
        folder.Hide();
    });
  }

  bool CanHandleDeferredMenuInput() const noexcept {
    return presented_ && input_.Owns(GetForegroundWindow()) && !composing_ &&
           !sdk_move_size_ && !frame_.InFrameLoop() && !url_drag_active_ &&
           !pointer_down_ && !GetCapture() && GetKeyState(VK_LBUTTON) >= 0 &&
           GetKeyState(VK_RBUTTON) >= 0 && GetKeyState(VK_MBUTTON) >= 0 &&
           GetKeyState(VK_XBUTTON1) >= 0 && GetKeyState(VK_XBUTTON2) >= 0;
  }

  bool BlocksChromeInput() const noexcept {
    return modal_open_ || sidebar_.SpaceCreationOwnsInput();
  }

  bool CanFocusDeferredEditor() const {
    return CanHandleDeferredMenuInput() && !BrowserToolsOwnInput() &&
           !theme_editor_.IsOpen() && !library_.OwnsInput() &&
           !menu_.OwnsInput() && !shown_menu_request_ &&
           !menu_source_closing_ && !tabs_.TabRenameOwnsInput() &&
           !HasOpenFlyouts();
  }

  std::optional<std::uint64_t> AutomaticAddressFocusGeneration(
      bool check_eligibility) const override {
    if (check_eligibility && (BlocksChromeInput() || !CanFocusDeferredEditor()))
      return std::nullopt;
    return input_interaction_;
  }

  bool WheelInsideMenu(POINT screen) {
    const auto roots = NativeInputTarget::Roots();
    const HWND hit = WindowFromPoint(screen);
    const HWND hit_root = GetAncestor(hit, GA_ROOT);
    // A windowed menu can sit above its XAML owner before it has usable
    // presenter bounds. Protect its native target without exempting the
    // whole steady island or another registered window.
    if (hit_root && hit_root != parent_ && input_.Owns(hit_root) &&
        GetWindow(hit_root, GW_OWNER) &&
        std::ranges::none_of(roots, [hit_root](const auto& target) {
          return GetAncestor(target.window, GA_ROOT) == hit_root;
        }))
      return true;
    if (!ScreenToClient(parent_, &screen))
      return true;
    const Point point{static_cast<float>(screen.x) / scale_,
                      static_cast<float>(screen.y) / scale_};
    if (menu_.Contains(point))
      return true;
    for (const auto& target : roots) {
      if (!input_.Owns(target.window) || HiddenTopLevel(target.window))
        continue;
      if (const auto root = target.XamlRoot())
        for (const auto& popup :
             media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root))
          if (const auto presenter = FindMenuPresenter(popup.Child());
              presenter && context_.bounds(presenter).Contains(point))
            return true;
    }
    return false;
  }

  void QueueHoverRefresh() {
    if (hover_refresh_queued_)
      return;
    hover_refresh_queued_ = true;
    const std::weak_ptr<int> weak = lifetime_;
    PostTask([this, weak] {
      if (weak.expired())
        return;
      {
        struct ResetQueued {
          bool& queued;
          ~ResetQueued() { queued = false; }
        } reset{hover_refresh_queued_};
        if (placement_anchors_pending_) {
          SettlePlacedLayout();
          PublishAnchors();
        }
      }
      if (tab_previews_.IsPointerPreview()) {
        const auto target = tab_previews_.PointerTarget();
        if (!target || !PointerOver(target)) {
          tab_previews_.NoteExit();
          tabs_.DismissHover(tab_previews_.RequestId());
        }
      }
      RefreshJoinedCaptionPointer();
      tabs_.RefreshPointerHover();
      if (menu_.OwnsInput() || (tab_switcher_ && tab_switcher_->OwnsInput()))
        tabs_.DismissHover();
      sidebar_.RefreshHoverPopups();
      library_.RefreshDownloadHover();
      command_bar_.RefreshSuggestionHover();
      QueueFolderRenameEditor();
      RefreshReveals();
    });
  }

  void WatchWindowTransparency() {
    try {
      effects_settings_ = winrt::Windows::UI::ViewManagement::UISettings();
      const auto queue = root_.DispatcherQueue();
      const std::weak_ptr<int> weak = lifetime_;
      effects_changed_ = effects_settings_.AdvancedEffectsEnabledChanged(
          winrt::auto_revoke, [this, queue, weak](auto&&, auto&&) {
            queue.TryEnqueue([this, weak] {
              if (!weak.expired())
                RefreshWindowTransparency();
            });
          });
      RefreshWindowTransparency();
    } catch (...) {
      delegate_.OnWindowTransparencyChanged(false);
    }
    // Colour changes arrive off the UI thread; the Store ignores repeats.
    if (!effects_settings_) {
      delegate_.OnSystemAccentChanged({});
      return;
    }
    try {
      const auto queue = root_.DispatcherQueue();
      const std::weak_ptr<int> weak = lifetime_;
      accent_changed_ = effects_settings_.ColorValuesChanged(
          winrt::auto_revoke, [this, queue, weak](auto&&, auto&&) {
            queue.TryEnqueue([this, weak] {
              if (!weak.expired())
                RefreshSystemAccent();
            });
          });
      RefreshSystemAccent();
    } catch (...) {
      delegate_.OnSystemAccentChanged({});
    }
  }

  void RefreshSystemAccent() noexcept {
    try {
      const auto color = effects_settings_.GetColorValue(
          winrt::Windows::UI::ViewManagement::UIColorType::Accent);
      delegate_.OnSystemAccentChanged(
          Color::FromArgb(color.A, color.R, color.G, color.B));
    } catch (...) {
      delegate_.OnSystemAccentChanged({});
    }
  }

  void RefreshWindowTransparency() noexcept {
    try {
      delegate_.OnWindowTransparencyChanged(
          effects_settings_.AdvancedEffectsEnabled());
    } catch (...) {
      delegate_.OnWindowTransparencyChanged(false);
    }
  }

  enum class HorizontalLeave { kNone, kInside, kOutside };

  void CancelHorizontalHide() noexcept {
    if (std::exchange(horizontal_leave_, HorizontalLeave::kNone) !=
        HorizontalLeave::kNone)
      ++horizontal_hide_generation_;
  }

  void RefreshHorizontalReveal(Point point,
                               bool owns_pointer,
                               HorizontalLeave elapsed) {
    const auto& tokens = kTokens.compact;
    const bool active =
        !horizontal_deactivated_ && input_.Owns(GetForegroundWindow());
    const bool visible = layout_.toolbar_visible;
    const auto set_revealed = [&](bool reveal) {
      CancelHorizontalHide();
      if (toolbar_hovered_ != reveal || visible != reveal) {
        toolbar_hovered_ = reveal;
        delegate_.OnToolbarRevealChanged(reveal);
      }
    };
    if (!active) {
      set_revealed(false);
      return;
    }
    const bool over_bar =
        layout_.toolbar_hover.Contains(point) &&
        (owns_pointer || (visible && !client_.Contains(point)));
    const auto toolbar_root = visible && toolbar_root_
                                  ? toolbar_root_.XamlRoot()
                                  : xaml::XamlRoot{nullptr};
    const bool address_input =
        toolbar_root && input_targets_[1].Owns(GetFocus()) &&
        AcceptsText(xaml::Input::FocusManager::GetFocusedElement(toolbar_root));
    const bool keep_open =
        visible &&
        (sdk_move_size_ || frame_.InFrameLoop() || command_bar_.OwnsInput() ||
         address_input || composing_ || download_drag_source_ ||
         (horizontal_toolbar_menu_ &&
          (menu_.OwnsInput() || shown_menu_request_ || menu_source_closing_)) ||
         sidebar_.HasActiveHoverPopup() || HasOpenFlyouts(nullptr, true) ||
         tabs_.IsDragging() || url_drag_active_ || horizontal_toolbar_press_ ||
         input_targets_[1].Owns(GetCapture()));
    if (over_bar || keep_open) {
      set_revealed(true);
      return;
    }
    if (!visible) {
      set_revealed(false);
      return;
    }
    const bool near_window =
        client_
            .Inset(-tokens.top_reveal_trigger, 0, -tokens.top_reveal_trigger, 0)
            .Contains(point);
    const auto leave =
        near_window ? HorizontalLeave::kInside : HorizontalLeave::kOutside;
    if (elapsed == leave) {
      set_revealed(false);
      return;
    }
    if (horizontal_leave_ == leave)
      return;
    horizontal_leave_ = leave;
    const auto generation = ++horizontal_hide_generation_;
    const auto interaction = input_interaction_;
    PostDelayedTask(
        [this, weak = std::weak_ptr<int>(lifetime_), generation, interaction,
         leave] {
          if (weak.expired() || generation != horizontal_hide_generation_ ||
              !presented_ || !layout_.horizontal_compact() ||
              !layout_.toolbar_visible)
            return;
          horizontal_leave_ = HorizontalLeave::kNone;
          RefreshReveals(false, false,
                         interaction == input_interaction_
                             ? leave
                             : HorizontalLeave::kNone);
        },
        std::chrono::milliseconds(
            static_cast<int>(near_window ? tokens.top_hover_leave_ms
                                         : tokens.top_window_leave_ms)));
  }

  bool CaptionInputBlocked(bool flyouts_open) const {
    return command_bar_.OwnsInput() || menu_.OwnsInput() ||
           menu_source_closing_ || shown_menu_request_ ||
           library_.OwnsInput() || theme_editor_.IsOpen() ||
           (tab_switcher_ && tab_switcher_->OwnsInput()) ||
           (boost_editor_ && boost_editor_->OwnsInput()) || flyouts_open;
  }

  Rect FloatingSidebarClientBand() const {
    if (!layout_.sidebar_visible || !layout_.sidebar_overlays ||
        layout_.toolbar_layout != ToolbarLayout::kSingle)
      return {};
    const auto sidebar = layout_.sidebar;
    // The single-sidebar header starts below its top margin. Leave that
    // margin available to the window frame, and protect the whole control
    // row even before XAML has arranged its individual controls.
    const float top = sidebar.y + kTokens.spacing.sidebar_padding / 2;
    const float bottom =
        std::min(sidebar.bottom(),
                 std::max({top + layout_.chrome_row_height,
                           client_.y + layout_.native_titlebar.height,
                           sidebar.y + kTokens.window_handles.top_hit_height}));
    return {sidebar.x, top, sidebar.width, bottom - top};
  }

  std::array<Rect, 2> TopControlRows() const noexcept {
    if (!layout_.toolbar_visible)
      return {};
    if (layout_.tabs == TabLayout::kVertical)
      return {layout_.toolbar, Rect{}};
    return {layout_.navigation,
            layout_.tab_strip_visible && layout_.tabs != TabLayout::kCompact
                ? layout_.tab_strip
                : Rect{}};
  }

  void PublishCaptionInput(bool blocked) {
    auto* title_bar = hosted_ ? NativeTitleBar::ForWindow(parent_) : &titlebar_;
    if (!title_bar || !title_bar->Enabled() ||
        (title_bar->HasJoinedOwner() && !joined_caption_owner_) ||
        (hosted_ && !joined_caption_owner_))
      return;
    caption_candidates_.clear();
    caption_regions_.clear();
    caption_input_blocked_ = blocked;
    const bool chrome_input =
        presented_ && !fullscreen_ && !layout_.quick && !onboarding_;
    const bool caption_input =
        chrome_input && !placement_anchors_pending_ && !blocked;
    const auto inside = frame_.InsideResizeBorder(client_);
    const auto intersect = [](Rect a, Rect b) {
      const auto left = std::max(a.x, b.x), top = std::max(a.y, b.y);
      return Rect{left, top, std::min(a.right(), b.right()) - left,
                  std::min(a.bottom(), b.bottom()) - top};
    };
    // The floating Only Sidebar control row stays in passthrough.
    // AppWindow can reset its caption regions to the
    // default title band, and only passthrough then keeps the buttons in
    // client input. NativeTitleBar removes the settled caption regions from
    // passthrough, so the grab bar keeps the measured gaps between controls.
    const auto sidebar_client =
        chrome_input ? intersect(FloatingSidebarClientBand(), inside) : Rect{};
    const auto top_rows =
        chrome_input ? TopControlRows() : std::array<Rect, 2>{};
    const auto native_bands =
        joined_caption_owner_ ? std::array<Rect, 2>{} : NativeCaptionBands();
    std::array<Rect, 8> exclusions{};
    std::ranges::copy(native_bands, exclusions.begin());
    auto next = exclusions.begin() + native_bands.size();
    for (const auto& button : joined_caption_targets_)
      next = std::ranges::copy(button, next).out;
    if (caption_input) {
      const auto add = [&](Rect region) {
        const auto fit = intersect(region, inside);
        if (!fit.empty())
          caption_candidates_.push_back(fit);
      };
      for (std::size_t i = 0; i < drag_handle_bands_.size(); ++i)
        for (const auto& region : frame_.DragHandleRegions(i))
          add(region);
      for (const auto& region : frame_.DraggableRegions())
        add(region);
      caption_exclusions_.assign(exclusions.begin(), exclusions.end());
      // Keep overlapping caption regions out of the SDK's input list.
      for (const auto& region : caption_candidates_) {
        const auto parts = caption_partition_.Update(std::span(&region, 1),
                                                     caption_exclusions_);
        caption_regions_.insert(caption_regions_.end(), parts.begin(),
                                parts.end());
        caption_exclusions_.insert(caption_exclusions_.end(), parts.begin(),
                                   parts.end());
      }
    }
    if (chrome_input) {
      // Keep the layout's control rows in the client path even while the
      // islands are moving or a popup owns input. After anchor publication
      // the title bar subtracts only the measured, control-free drag regions.
      const std::array passthrough{
          intersect(top_rows[0], inside), intersect(top_rows[1], inside),
          caption_input && caption_bar_
              ? intersect(layout_.caption_strip, inside)
              : Rect{},
          caption_input ? intersect(drag_handle_bands_[1], inside) : Rect{},
          !sidebar_client.empty() ? sidebar_client
          : caption_input         ? intersect(drag_handle_bands_[0], inside)
                                  : Rect{}};
      const auto pass = caption_partition_.Update(passthrough, exclusions);
      TraceCaptionRegionUpdate(title_bar->SetCaptionRegions(
          caption_regions_, pass, joined_caption_targets_));
    } else {
      TraceCaptionRegionUpdate(title_bar->SetCaptionRegions({}, {}));
    }
  }

  void TraceCaptionRegionUpdate(NativeTitleBar::RegionUpdate update) {
    if (update != NativeTitleBar::RegionUpdate::kUnchanged)
      TraceCaption(update == NativeTitleBar::RegionUpdate::kSet
                       ? CaptionTrace::kSdkRegionsSet
                       : CaptionTrace::kSdkRegionsCleared);
  }

  void ConfigureDragHandles() {
    std::array<Rect, 2> bands{};
    if (presented_ && !fullscreen_ && !layout_.quick && !onboarding_) {
      const std::array surfaces{
          layout_.sidebar_visible && !layout_.vertical_top_toolbar()
              ? layout_.sidebar
              : Rect{},
          caption_bar_              ? layout_.caption_strip
          : layout_.toolbar_visible ? layout_.toolbar
                                    : Rect{}};
      const auto& style = kTokens.window_handles;
      const auto caption = NativeCaptionBands();
      const auto inside = frame_.InsideResizeBorder(client_);
      for (std::size_t i = 0; i < bands.size(); ++i) {
        const auto surface = surfaces[i];
        if (surface.empty() || !placed_chrome_[i])
          continue;
        float top = std::max(surface.y, inside.y);
        if (i == 0 && layout_.sidebar_overlays &&
            layout_.toolbar_layout == ToolbarLayout::kSingle &&
            layout_.caption_overlay)
          top = std::max(top, client_.y + kTokens.compact.edge_distance);
        float left = std::max(surface.x, inside.x);
        float right = std::min(surface.right(), inside.right());
        if (top < caption[0].bottom()) {
          left = std::max(left, caption[0].right());
          right = std::min(right, caption[1].x);
        }
        if (i == 0 && splitter_.Resizable()) {
          if (layout_.sidebar_on_right)
            left = std::max(left, surface.x + kTokens.spacing.splitter_width);
          else
            right = std::min(right,
                             surface.right() - kTokens.spacing.splitter_width);
        }
        bands[i] = {
            left, top, right - left,
            std::min(style.top_hit_height,
                     std::min(surface.bottom(), inside.bottom()) - top)};
      }
    }
    if (drag_handle_bands_ == bands &&
        drag_handle_exclusions_ == drag_exclusions_)
      return;
    const bool changed = frame_.SetDragHandles(bands, drag_exclusions_);
    drag_handle_bands_ = bands;
    drag_handle_exclusions_ = drag_exclusions_;
    if (changed)
      QueueHoverRefresh();
  }

  media::SolidColorBrush HandleBrush() {
    const auto& style = kTokens.window_handles;
    return brushes_.high_contrast()
               ? brushes_.icon
               : brushes_.For(
                     Color{brushes_.dark() ? style.dark : style.light});
  }

  void HideDragHandles() {
    top_handle_hovered_ = false;
    sidebar_surface_.DragHandle().Show(false, false);
    if (toolbar_surface_)
      toolbar_surface_->DragHandle().Show(false, false);
    splitter_.CancelInteraction();
  }

  void RefreshDragHandles(Point point, bool owns_pointer) {
    const bool active = presented_ && !horizontal_deactivated_ && !fullscreen_;
    const bool animate = active && motion_.Enabled(brushes_.high_contrast());
    const auto refresh = [&](std::size_t index, HoverHandle& handle,
                             bool eligible) {
      const auto regions = frame_.DragHandleRegions(index);
      const auto region = std::ranges::find_if(
          regions, [point](Rect part) { return part.Contains(point); });
      const bool over =
          eligible && placed_chrome_[index] && region != regions.end();
      const auto& style = kTokens.window_handles;
      const bool show = over && region->height >= style.thickness &&
                        region->width >= 2 * style.inset + style.thickness;
      if (show) {
        const auto island = placed_chrome_[index]->island;
        const auto bounds = region->Offset(-island.x, -island.y);
        if (auto& placed = placed_drag_handles_[index]; placed != bounds) {
          handle.Place(bounds);
          placed = bounds;
        }
      }
      handle.Show(show, animate, motion_.Duration(1.0f));
      return over;
    };
    const bool eligible = active && owns_pointer;
    const bool over_toolbar =
        toolbar_surface_ &&
        refresh(1, toolbar_surface_->DragHandle(), eligible);
    const bool over_sidebar =
        refresh(0, sidebar_surface_.DragHandle(), eligible && !over_toolbar);
    top_handle_hovered_ = over_sidebar || over_toolbar;
    splitter_.RefreshHover(active);
  }

  void RefreshReveals(
      bool caption_delay_elapsed = false,
      bool outside_deadline_elapsed = false,
      HorizontalLeave horizontal_elapsed = HorizontalLeave::kNone) {
    POINT cursor{};
    if (!presented_ || !GetCursorPos(&cursor))
      return;
    const bool single = layout_.toolbar_layout == ToolbarLayout::kSingle;
    const bool owns_pointer = input_.Owns(WindowFromPoint(cursor));
    if (!ScreenToClient(parent_, &cursor))
      return;
    Point point{static_cast<float>(cursor.x) / scale_,
                static_cast<float>(cursor.y) / scale_};
    const bool flyouts_open = HasOpenFlyouts();
    if (!hosted_) {
      const bool blocked = CaptionInputBlocked(flyouts_open);
      if (caption_input_blocked_ != blocked)
        PublishCaptionInput(blocked);
    }
    RefreshDragHandles(point, owns_pointer);
    const auto& reveal = kTokens.compact;
    const bool outside = !client_.Contains(point);
    const bool outside_nearby =
        outside && input_.Owns(GetForegroundWindow()) &&
        client_
            .Inset(-reveal.outside_horizontal, -reveal.outside_vertical,
                   -reveal.outside_horizontal, -reveal.outside_vertical)
            .Contains(point);
    if (url_drag_active_) {
      point = url_drag_point_;
    } else if (owns_pointer && !client_.empty() && IsZoomed(parent_)) {
      // The maximized native frame can extend beyond the client rectangle.
      point.x = std::clamp(point.x, client_.x,
                           std::nextafter(client_.right(), client_.x));
      point.y = std::clamp(point.y, client_.y,
                           std::nextafter(client_.bottom(), client_.y));
    }
    if (layout_.horizontal_compact()) {
      RefreshHorizontalReveal(point, owns_pointer, horizontal_elapsed);
      return;
    }
    const bool sidebar_revealable =
        !layout_.sidebar_visibility_overridden && !layout_.sidebar.empty() &&
        (!layout_.sidebar_visible || layout_.sidebar_overlays);
    const bool toolbar_revealable =
        !layout_.toolbar.empty() &&
        (!layout_.toolbar_visible || layout_.toolbar_overlays);
    const bool hold_outside =
        !owns_pointer && outside_nearby &&
        (layout_.caption_visible ||
         (toolbar_revealable && layout_.toolbar_visible) ||
         (sidebar_revealable && layout_.sidebar_visible));
    if (hold_outside && !outside_deadline_elapsed && !outside_hover_expired_) {
      if (!outside_hover_pending_) {
        outside_hover_pending_ = true;
        const auto serial = ++outside_hover_serial_;
        PostDelayedTask(
            [this, weak = std::weak_ptr<int>(lifetime_), serial] {
              if (weak.expired() || serial != outside_hover_serial_ ||
                  !presented_)
                return;
              outside_hover_pending_ = false;
              outside_hover_expired_ = true;
              RefreshReveals(false, true);
            },
            std::chrono::milliseconds(
                static_cast<int>(reveal.outside_fallback_ms)));
      }
      return;
    }
    if (!hold_outside) {
      if (std::exchange(outside_hover_pending_, false))
        ++outside_hover_serial_;
      outside_hover_expired_ = false;
    }

    const bool keep_open =
        sdk_move_size_ || frame_.InFrameLoop() || BrowserToolsOwnInput() ||
        menu_.OwnsInput() || command_bar_.OwnsInput() ||
        tabs_.IsPreviewOpen() || theme_editor_.IsOpen() ||
        library_.OwnsInput() || (boost_editor_ && boost_editor_->OwnsInput()) ||
        flyouts_open || shown_menu_request_ || menu_source_closing_ ||
        tabs_.TabRenameOwnsInput() || tabs_.IsDragging() || url_drag_active_ ||
        pointer_down_ || composing_ || download_drag_source_ ||
        input_.Owns(GetCapture());
    bool on_native_caption = false;
    if (owns_pointer && layout_.caption_visible &&
        (hosted_ || titlebar_.CaptionVisible())) {
      const auto bands = NativeCaptionBands();
      on_native_caption = bands[0].Contains(point) || bands[1].Contains(point);
    }
    auto caption_edge = layout_.caption_reveal;
    auto toolbar_hover = layout_.toolbar_hover;
    auto sidebar_hover = layout_.sidebar_hover;
    const auto widen_top = [&](Rect& hover, bool visible) {
      if (hover.empty())
        return;
      const float left = std::max(client_.x, hover.x - reveal.edge_leeway);
      const float right =
          std::min(client_.right(), hover.right() + reveal.edge_leeway);
      hover.x = left;
      hover.width = right - left;
      if (!visible)
        hover.height = std::min(client_.height,
                                std::max(hover.height, reveal.edge_distance));
    };
    widen_top(caption_edge, layout_.caption_visible);
    widen_top(toolbar_hover, layout_.toolbar_visible);
    if (!sidebar_hover.empty() && !layout_.sidebar_visible) {
      const float width = std::min(
          client_.width, std::max(sidebar_hover.width, reveal.edge_distance));
      if (layout_.sidebar_on_right)
        sidebar_hover.x = client_.right() - width;
      sidebar_hover.width = width;
      // The docked toolbar owns its entire top row, including the corner
      // toggle and the blank caption area. A trigger above the toolbar seam
      // would open the sidebar where its revealed hover area cannot hold it.
      const float top_leeway =
          layout_.vertical_top_toolbar() && layout_.toolbar_visible &&
                  !layout_.toolbar_overlays
              ? std::clamp(sidebar_hover.y - layout_.toolbar_island.bottom(),
                           0.0f, reveal.edge_leeway)
              : reveal.edge_leeway;
      sidebar_hover =
          sidebar_hover.Inset(0, -top_leeway, 0, -reveal.edge_leeway);
    }
    const bool on_caption_edge = owns_pointer && caption_edge.Contains(point);
    // In Only Sidebar the top edge wins, even over an open floating sidebar:
    // the sidebar closes and the caption strip opens.
    const bool on_sidebar = owns_pointer && !on_native_caption &&
                            sidebar_hover.Contains(point) &&
                            (!single || !on_caption_edge);
    const bool sidebar =
        sidebar_revealable &&
        (on_sidebar || ((keep_open || sidebar_.SpaceCreationOwnsInput()) &&
                        layout_.sidebar_visible));
    const bool toolbar = (toolbar_revealable &&
                          ((owns_pointer && toolbar_hover.Contains(point)) ||
                           (keep_open && layout_.toolbar_visible))) ||
                         on_native_caption ||
                         (on_caption_edge && (!single || !on_sidebar)) ||
                         (keep_open && layout_.caption_visible);
    if (sidebar_hovered_ != sidebar || (sidebar && !layout_.sidebar_visible)) {
      if (single && !sidebar && sidebar_hovered_ && on_caption_edge)
        trace_.Record(
            InputTraceEvent::kCaption, GetFocus(), focus_.generation(),
            static_cast<std::uint64_t>(CaptionTrace::kSidebarYielded));
      sidebar_hovered_ = sidebar;
      delegate_.OnSidebarRevealChanged(sidebar);
    }
    const bool delay_caption = single && layout_.caption_overlay &&
                               motion_.Enabled(brushes_.high_contrast());
    if (caption_hover_pending_ && toolbar_hovered_ == toolbar &&
        delay_caption && !caption_delay_elapsed)
      return;
    if (toolbar_hovered_ == toolbar &&
        !(layout_.caption_overlay && toolbar != layout_.caption_visible) &&
        !caption_delay_elapsed)
      return;
    toolbar_hovered_ = toolbar;
    const auto serial = ++caption_hover_serial_;
    caption_hover_pending_ =
        delay_caption && toolbar != layout_.caption_visible &&
        !caption_delay_elapsed && !outside_deadline_elapsed;
    if (caption_hover_pending_) {
      PostDelayedTask(
          [this, weak = std::weak_ptr<int>(lifetime_), serial] {
            if (!weak.expired() && serial == caption_hover_serial_ &&
                presented_) {
              caption_hover_pending_ = false;
              RefreshReveals(true);
            }
          },
          std::chrono::milliseconds(
              static_cast<int>(reveal.single_caption_keep_hover_ms)));
    } else {
      delegate_.OnToolbarRevealChanged(toolbar);
    }
  }

  struct CaptionRegion {
    HWND window = nullptr;
    winrt::Windows::Graphics::RectInt32 bounds{}, left{}, right{};
    std::array<winrt::Windows::Graphics::RectInt32, 2> flares{};
    bool operator==(const CaptionRegion&) const = default;
  };
  struct ChromePlacement {
    HWND window;
    Rect island;
    winrt::Windows::Graphics::RectInt32 pixels;
    float scale;
    std::array<Rect, 2> flares;
  };

  std::optional<ThemeBackdrop::Placement> BackdropPlacement(
      std::size_t index,
      Rect region) const noexcept {
    const auto& placed = placed_chrome_[index];
    if (!placed)
      return std::nullopt;
    // Match MoveAndResize at the island boundary, then snap the wrapper's
    // local inset. Rounding the combined DIP position can differ by a pixel.
    const auto px = [&](float value) {
      return std::round(value * placed->scale);
    };
    return ThemeBackdrop::Placement{
        {static_cast<float>(placed->pixels.X) - px(client_.x) +
             px(region.x - placed->island.x),
         static_cast<float>(placed->pixels.Y) - px(client_.y) +
             px(region.y - placed->island.y)},
        placed->scale};
  }

  std::array<Rect, 2> ToolbarFlares(Rect bar) const noexcept {
    if (!(caption_bar_ || layout_.horizontal_compact()) || bar.empty())
      return {};
    const auto& card = layout_.card;
    const float radius = std::min(
        {layout_.card_radius, card.width / 2, client_.bottom() - bar.bottom()});
    if (radius <= 0)
      return {};
    return {card.x >= bar.x && card.x + radius <= bar.right()
                ? Rect{card.x, bar.bottom(), radius, radius}
                : Rect{},
            card.right() - radius >= bar.x && card.right() <= bar.right()
                ? Rect{card.right() - radius, bar.bottom(), radius, radius}
                : Rect{}};
  }

  Rect ToolbarIsland(const std::array<Rect, 2>& flares) const noexcept {
    auto island = caption_bar_ ? layout_.caption_strip : layout_.toolbar_island;
    for (const auto& flare : flares)
      if (!flare.empty())
        island.height = std::max(island.height, flare.bottom() - island.y);
    return island;
  }

  std::array<Rect, 2> NativeCaptionBands() const noexcept {
    const auto& caption = layout_.native_titlebar;
    const float height = std::clamp(caption.height, 0.0f, client_.height);
    const float left = std::clamp(caption.left_inset, 0.0f, client_.width);
    const float right = std::clamp(caption.right_inset, 0.0f, client_.width);
    return {Rect{client_.x, client_.y, left, height},
            Rect{client_.right() - right, client_.y, right, height}};
  }

  void QueueCaptionMetrics() {
    if (hosted_ || !titlebar_.Enabled() || caption_metrics_queued_)
      return;
    caption_metrics_queued_ = true;
    const std::weak_ptr<int> weak = lifetime_;
    PostTask([this, weak] {
      if (weak.expired())
        return;
      caption_metrics_queued_ = false;
      if (!presented_)
        return;
      SetNativeCaptionVisible(caption_requested_);
      titlebar_.RefreshMetrics();
      if (const HWND stacked = input_targets_[0].Raise())
        TraceCaption(CaptionTrace::kIslandStacked, stacked);
      if (!caption_first_presented_ && IsWindowVisible(parent_)) {
        caption_first_presented_ = true;
        const HWND controls = FindSdkCaptionControls(parent_);
        TraceCaption(controls && IsWindowVisible(controls)
                         ? CaptionTrace::kFirstPresentedControlsVisible
                         : CaptionTrace::kFirstPresentedControlsHidden,
                     controls);
      }
    });
  }

  void SetNativeCaptionVisible(bool visible) {
    if (hosted_ || !titlebar_.Enabled())
      return;
    caption_requested_ = visible;
    if (titlebar_.HasJoinedOwner())
      visible = false;
    ApplyNativeCaptionVisible(titlebar_, visible);
  }

  void ApplyNativeCaptionVisible(NativeTitleBar& title_bar, bool visible) {
    const bool was_visible = title_bar.CaptionVisible();
    frame_.SetCaptionMutation(true);
    const auto result = title_bar.SetCaptionVisible(visible);
    frame_.SetCaptionMutation(false);
    if (!result) {
      platform::WriteDefaultLog(LogLevel::kWarning, result.error().message);
      return;
    }
    SetFrameCaptionButtons(visible);
    if (was_visible != visible)
      TraceCaption(visible ? CaptionTrace::kButtonsShown
                           : CaptionTrace::kButtonsHidden);
  }

  void UpdateJoinedCaptionOwner(bool joined) {
    if (joined_caption_owner_ == joined)
      return;
    auto* title_bar = NativeTitleBar::ForWindow(parent_);
    if (!title_bar)
      return;
    joined_caption_owner_ = joined;
    frame_.SetJoinedCaption(joined);
    if (joined) {
      title_bar->SetJoinedOwner(this, [](void* self) {
        static_cast<WinUIShellView*>(self)->QueueHoverRefresh();
      });
      ApplyNativeCaptionVisible(*title_bar, false);
    } else {
      joined_caption_targets_ = {};
      header_.SetCaptionPointer(std::nullopt, false);
      title_bar->ClearJoinedOwner(this);
      if (hosted_ || !presented_)
        ApplyNativeCaptionVisible(*title_bar, true);
    }
  }

  void MeasureJoinedCaptionTargets() {
    joined_caption_targets_ = {};
    if (!joined_caption_owner_ || !presented_ || !placed_chrome_[1])
      return;
    const auto buttons = header_.CaptionBounds();
    // Keep adjacent buttons on one rounded pixel edge. Each rectangle grows
    // into the outer frame above the visible button without moving its ink.
    for (std::size_t i = 0; i < buttons.size(); ++i) {
      const auto& button = buttons[i];
      if (!button.empty())
        joined_caption_targets_[i][0] = {button.x, client_.y, button.width,
                                         button.bottom() - client_.y};
    }
    const auto& close = buttons.back();
    if (close.empty())
      return;
    const auto& furthest = *std::ranges::max_element(buttons, {}, &Rect::right);
    float right = furthest.right();
    const float pixel = 1 / scale_;
    if (&furthest != &close && right > client_.right() - pixel) {
      // A square, mirrored bar can put Minimize at the corner. Keep the
      // corner pixel for Close without changing the visible button.
      auto& [target, below] =
          joined_caption_targets_[&furthest - buttons.data()];
      below = target.Inset(0, pixel, 0, 0);
      right = client_.right() - pixel;
      target.width = right - target.x;
      target.height = pixel;
    }
    // Keep the extension above controls when the sidebar is on the right
    // or the toolbar order is mirrored.
    const bool strip_only = &furthest != &close;
    const float height = strip_only
                             ? std::max(layout_.toolbar.y - client_.y, pixel)
                             : close.bottom() - client_.y;
    if (right < client_.right())
      joined_caption_targets_.back()[1] = {right, client_.y,
                                           client_.right() - right, height};
  }

  void RefreshJoinedCaptionPointer() {
    if (!joined_caption_owner_)
      return;
    std::optional<std::size_t> hovered;
    POINT cursor{};
    if (presented_ && !horizontal_deactivated_ && !sdk_move_size_ &&
        !frame_.InFrameLoop() && GetCursorPos(&cursor) &&
        input_.Owns(WindowFromPoint(cursor)) &&
        ScreenToClient(parent_, &cursor)) {
      const Point point{cursor.x / scale_, cursor.y / scale_};
      for (std::size_t i = 0; i < joined_caption_targets_.size(); ++i)
        if (std::ranges::any_of(joined_caption_targets_[i], [point](Rect rect) {
              return rect.Contains(point);
            })) {
          hovered = i;
          break;
        }
    }
    const int primary =
        GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
    header_.SetCaptionPointer(hovered,
                              hovered && GetAsyncKeyState(primary) < 0);
  }

  void TraceCaption(CaptionTrace detail, HWND window = nullptr) noexcept {
    trace_.Record(InputTraceEvent::kCaption, window ? window : parent_,
                  focus_.generation(), static_cast<std::uint64_t>(detail));
  }

  void SetFrameCaptionButtons(bool visible) {
    frame_.SetCaptionButtons(visible && !fullscreen_ &&
                                     layout_.native_titlebar.enabled
                                 ? NativeCaptionBands()
                                 : std::array<Rect, 2>{});
  }

  // Match the floor of a revealed bar under the system caption controls.
  std::optional<Color> CaptionFloor(const ThemeVm& theme,
                                    bool native_reveals) const {
    if (hosted_ || brushes_.high_contrast() || !layout_.caption_overlay ||
        fullscreen_)
      return std::nullopt;
    const auto bands = NativeCaptionBands();
    const auto& band = bands[1].empty() ? bands[0] : bands[1];
    const auto floor =
        FloatingChrome::FloorColor(theme.dark, theme, native_reveals);
    if (native_reveals || band.empty())
      return floor;
    const auto top = ThemeBackdrop::ColorAt(
        theme, client_, {band.x + band.width / 2, band.y + band.height / 2});
    return Mix(floor, top.WithAlpha(255), top.a() / 255.0f);
  }

  void ClipCaption(HWND window,
                   Rect island,
                   float scale,
                   int width,
                   int height,
                   std::optional<CaptionRegion>& applied,
                   bool caption_visible,
                   const std::array<Rect, 2>& flares = {}) {
    const auto px = [scale](float value) {
      return static_cast<std::int32_t>(std::lround(value * scale));
    };
    const auto cutout = [&](Rect band) {
      const float left = std::max(band.x, island.x);
      const float top = std::max(band.y, island.y);
      const float right = std::min(band.right(), island.right());
      const float bottom = std::min(band.bottom(), island.bottom());
      if (right <= left || bottom <= top)
        return winrt::Windows::Graphics::RectInt32{};
      return winrt::Windows::Graphics::RectInt32{
          px(left) - px(island.x), px(top) - px(island.y), px(right) - px(left),
          px(bottom) - px(top)};
    };
    CaptionRegion geometry{window, {0, 0, width, height}};
    for (std::size_t i = 0; i < flares.size(); ++i)
      geometry.flares[i] = cutout(flares[i]);
    const auto& caption = layout_.native_titlebar;
    if (caption.enabled && !fullscreen_ && caption_visible) {
      const auto bands = NativeCaptionBands();
      geometry.left = cutout(bands[0]);
      geometry.right = cutout(bands[1]);
    }
    if (applied == geometry)
      return;
    const auto needs_region = [](const CaptionRegion& state) {
      return state.left.Width || state.right.Width || state.flares[0].Width ||
             state.flares[1].Width;
    };
    if (!needs_region(geometry)) {
      if (applied && applied->window == window && needs_region(*applied))
        winrt::check_bool(SetWindowRgn(geometry.window, nullptr, TRUE));
    } else {
      const auto delete_region = [](HRGN value) noexcept {
        DeleteObject(value);
      };
      using Region =
          std::unique_ptr<std::remove_pointer_t<HRGN>, decltype(delete_region)>;
      Region region(CreateRectRgn(0, 0, width, height));
      winrt::check_bool(region != nullptr);
      if (geometry.flares[0].Width || geometry.flares[1].Width) {
        const int bottom = geometry.flares[0].Width ? geometry.flares[0].Y
                                                    : geometry.flares[1].Y;
        winrt::check_bool(SetRectRgn(region.get(), 0, 0, width, bottom));
        for (std::size_t i = 0; i < geometry.flares.size(); ++i) {
          const auto& flare = geometry.flares[i];
          if (!flare.Width || !flare.Height)
            continue;
          const int edge = i == 0 ? flare.X : flare.X - flare.Width;
          Region square(CreateRectRgn(flare.X, flare.Y, flare.X + flare.Width,
                                      flare.Y + flare.Height));
          Region curve(CreateEllipticRgn(edge, flare.Y, edge + 2 * flare.Width,
                                         flare.Y + 2 * flare.Height));
          winrt::check_bool(square && curve);
          winrt::check_bool(CombineRgn(square.get(), square.get(), curve.get(),
                                       RGN_DIFF) != ERROR);
          winrt::check_bool(CombineRgn(region.get(), region.get(), square.get(),
                                       RGN_OR) != ERROR);
        }
      }
      for (const auto& rect : {geometry.left, geometry.right}) {
        if (!rect.Width || !rect.Height)
          continue;
        Region excluded(CreateRectRgn(rect.X, rect.Y, rect.X + rect.Width,
                                      rect.Y + rect.Height));
        winrt::check_bool(excluded != nullptr);
        winrt::check_bool(CombineRgn(region.get(), region.get(), excluded.get(),
                                     RGN_DIFF) != ERROR);
      }
      winrt::check_bool(SetWindowRgn(geometry.window, region.get(), TRUE));
      // The window owns the region after a successful SetWindowRgn.
      (void)region.release();
    }
    const bool cutout_active = geometry.left.Width || geometry.right.Width;
    const bool cutout_was_active =
        applied && applied->window == window &&
        (applied->left.Width || applied->right.Width);
    if (cutout_active != cutout_was_active)
      trace_.Record(InputTraceEvent::kCaption, window, focus_.generation(),
                    static_cast<std::uint64_t>(
                        cutout_active ? CaptionTrace::kCutoutApplied
                                      : CaptionTrace::kCutoutRemoved));
    applied = geometry;
  }

  // A revealed root becomes visible only for XAML's next layout pass, and this
  // placement task can run first. Its controls then report empty or
  // unarranged bounds, and the later pass would not publish again. Lay out the
  // placed roots now, so anchors and drag exclusions measure the revealed
  // layout. Only placement changes reach this; the pass would run anyway.
  void SettlePlacedLayout() {
    settling_layout_ = true;
    struct ResetSettling {
      bool& settling;
      ~ResetSettling() { settling = false; }
    } reset{settling_layout_};
    try {
      if (placed_chrome_[0])
        root_.UpdateLayout();
      if (placed_chrome_[1] && toolbar_root_)
        toolbar_root_.UpdateLayout();
    } catch (const winrt::hresult_error&) {
      // An island can be closing. Its own LayoutUpdated still publishes.
    }
  }

  void InvalidateChromePlacement() {
    anchors_dirty_ = true;
    if (placement_anchors_pending_)
      return;
    placement_anchors_pending_ = true;
    joined_caption_targets_ = {};
    // Until both islands have settled, leave their input in the client path.
    // The native resize and system caption hits remain available.
    frame_.Update({}, {}, fullscreen_);
    frame_.ClearDragHandles();
    drag_handle_bands_ = {};
    PublishCaptionInput(caption_input_blocked_);
    QueueHoverRefresh();
  }

  void PlaceIsland(const hosting::DesktopWindowXamlSource& source,
                   const Grid& root,
                   const media::LinearGradientBrush& gradient,
                   IslandHide& hide,
                   const NativeInputTarget& input_target,
                   Rect region,
                   Rect island,
                   bool visible,
                   float scale,
                   bool instant = false,
                   const std::array<Rect, 2>& flares = {},
                   bool sync_captions = false) {
    // A transparent XAML root still leaves the native child surface present.
    // Hide that surface too; host messages already drive edge-hover reveals.
    const auto index = source == source_ ? 0u : 1u;
    const bool sidebar_toggled = index == 0 && presented_ && !fullscreen_ &&
                                 layout_.sidebar_visibility_overridden;
    if (!visible || region.empty()) {
      if (placed_chrome_[index]) {
        placed_chrome_[index].reset();
        InvalidateChromePlacement();
      }
      const bool animate_reveal = reveal_animated_[index] || sidebar_toggled;
      const bool hold_focus = animate_reveal || reveal_closing_[index];
      if (!hold_focus)
        ReleaseFocus(WindowOf(source), return_focus_, parent_);
      if (root.Visibility() == xaml::Visibility::Collapsed)
        return;
      if (hold_focus) {
        reveal_closing_[index] = true;
        focus_.SetSurface(index == 0 ? FocusSurface::kSidebarReveal
                                     : FocusSurface::kToolbarReveal,
                          true);
      }
      const auto bridge = source.SiteBridge();
      root.IsHitTestVisible(false);
      reveals_[index].Hide(
          !instant && animate_reveal &&
              motion_.Enabled(brushes_.high_contrast()),
          [this, weak = std::weak_ptr<int>(lifetime_), index, root, bridge,
           hold_focus, window = WindowOf(source)] {
            if (weak.expired())
              return;
            island_hide_[index].Hide(
                window, root.DispatcherQueue(),
                [this, weak, bridge, index, hold_focus] {
                  if (weak.expired())
                    return;
                  bridge.Hide();
                  if (index == 1 && !caption_bar_ &&
                      layout_.toolbar_layout == ToolbarLayout::kSingle)
                    trace_.Record(
                        InputTraceEvent::kCaption, parent_, focus_.generation(),
                        static_cast<std::uint64_t>(CaptionTrace::kStripHidden));
                  if (hold_focus) {
                    reveal_closing_[index] = false;
                    QueueHoverRefresh();
                    QueueFocusReturn();
                  }
                });
            root.Visibility(xaml::Visibility::Collapsed);
          });
      return;
    }
    const HWND window = WindowOf(source);
    const auto& previous = placed_chrome_[index];
    const bool showing = !previous || previous->window != window ||
                         reveal_closing_[index] ||
                         root.Visibility() != xaml::Visibility::Visible;
    if (showing) {
      InvalidateChromePlacement();
      hide.BeforeShow();
      root.Visibility(xaml::Visibility::Visible);
      root.IsHitTestVisible(true);
    }
    reveal_closing_[index] = false;
    if (gradient.MappingMode() != media::BrushMappingMode::Absolute)
      gradient.MappingMode(media::BrushMappingMode::Absolute);
    const winrt::Windows::Foundation::Point gradient_start{
        client_.x - region.x, client_.y - region.y};
    const winrt::Windows::Foundation::Point gradient_end{
        client_.right() - region.x, client_.bottom() - region.y};
    if (gradient.StartPoint() != gradient_start)
      gradient.StartPoint(gradient_start);
    if (gradient.EndPoint() != gradient_end)
      gradient.EndPoint(gradient_end);
    const auto px = [scale](float value) {
      return static_cast<std::int32_t>(std::lround(value * scale));
    };
    const auto left = px(island.x), top = px(island.y);
    const auto width = std::max(1, px(island.right()) - left);
    // Round the client-space edge, not the height. The joined toolbar's
    // bottom uses the same integral DIP row and lround as the page top.
    const auto height = std::max(1, px(island.bottom()) - top);
    reveal_animated_[index] = source == source_
                                  ? layout_.sidebar_overlays || sidebar_toggled
                                  : layout_.toolbar_overlays || caption_bar_;
    const auto distance =
        source == source_ ? winrt::Windows::Foundation::Numerics::
                                float3{layout_.sidebar_on_right ? island.width
                                                                : -island.width,
                                       0, 0}
                          : winrt::Windows::Foundation::Numerics::float3{
                                0, -island.height, 0};
    // The wrapper owns the opaque floor and shadow as well as the XAML chrome.
    // Moving only its content leaves a stationary duplicate behind it.
    const auto& reveal_root =
        source == source_ ? sidebar_surface_.Root() : toolbar_surface_->Root();
    const winrt::Windows::Graphics::RectInt32 pixels{left, top, width, height};
    const auto bridge = source.SiteBridge();
    if (showing || previous->pixels != pixels) {
      InvalidateChromePlacement();
      bridge.MoveAndResize(pixels);
      if (sync_captions)
        trace_.Record(InputTraceEvent::kCaption, window, focus_.generation(),
                      static_cast<std::uint64_t>(CaptionTrace::kStripPlaced));
    }
    if (index == 1)
      ClipCaption(window, island, scale, width, height, toolbar_caption_region_,
                  false, flares);
    std::move_only_function<void()> complete;
    const bool reveal_captions =
        !hosted_ && sync_captions && !caption_reveal_ready_;
    if (showing || reveal_captions)
      complete = [this, weak = std::weak_ptr<int>(lifetime_), index,
                  reveal_captions] {
        if (weak.expired())
          return;
        if (reveal_captions && presented_ && !fullscreen_ &&
            layout_.caption_visible &&
            (caption_bar_ || layout_.horizontal_compact())) {
          SetNativeCaptionVisible(true);
          caption_reveal_ready_ = titlebar_.CaptionVisible();
        }
        // The slide has ended where the controls stay. Measure them again,
        // so caption gaps a publication during the slide missed come back
        // without waiting for another layout change.
        if (placed_chrome_[index]) {
          anchors_dirty_ = true;
          if (!rendering_)
            PublishAnchors();
        }
      };
    reveals_[index].Show(
        reveal_root, distance,
        !instant && reveal_animated_[index] &&
            motion_.Enabled(brushes_.high_contrast()),
        index == 0                     ? ChromeReveal::Motion::kSidebar
        : layout_.horizontal_compact() ? ChromeReveal::Motion::kTopSlide
                                       : ChromeReveal::Motion::kClip,
        std::max(0.0f, island.height - collapsed_chrome_height_),
        motion_.Duration(1), std::move(complete));
    if (const HWND stacked = input_target.Raise())
      TraceCaption(CaptionTrace::kIslandStacked, stacked);
    if (showing) {
      bridge.Show();
      if (sync_captions)
        trace_.Record(
            InputTraceEvent::kCaption, window, focus_.generation(),
            static_cast<std::uint64_t>(CaptionTrace::kStripPresented));
    }
    placed_chrome_[index] =
        ChromePlacement{window, island, pixels, scale, flares};
  }

  Rect Bounds(const xaml::FrameworkElement& element) const {
    if (!element)
      return {};
    const auto root = element.XamlRoot();
    if (!root)
      return {};
    for (const auto& target : NativeInputTarget::Roots()) {
      if (!input_.Owns(target.window) || target.XamlRoot() != root)
        continue;
      for (std::size_t i = 0; i < placed_chrome_.size(); ++i)
        if (target.window == input_targets_[i].Window() &&
            (!presented_ || !placed_chrome_[i] || island_hide_[i].IsParked()))
          return {};
      POINT origin{};
      if (!ClientToScreen(target.window, &origin) ||
          !ScreenToClient(parent_, &origin))
        return {};
      // A transient island is not a child of the sidebar's visual tree.
      // Map from its own XamlRoot through its native client origin, including
      // the floating chrome wrapper and the root's rasterization scale.
      const auto rect = element.TransformToVisual(nullptr).TransformBounds(
          {0, 0, static_cast<float>(element.ActualWidth()),
           static_cast<float>(element.ActualHeight())});
      const auto ratio = static_cast<float>(root.RasterizationScale()) / scale_;
      return {static_cast<float>(origin.x) / scale_ + rect.X * ratio,
              static_cast<float>(origin.y) / scale_ + rect.Y * ratio,
              rect.Width * ratio, rect.Height * ratio};
    }
    return {};
  }

  // A cursor over another app's window above this one is not over the element,
  // even inside its rectangle.
  bool PointerOver(const xaml::FrameworkElement& element) const noexcept try {
    POINT cursor{};
    if (!GetCursorPos(&cursor))
      return false;
    const HWND under = WindowFromPoint(cursor);
    // WinUI input windows may be owned top-level windows, rather than children
    // of the browser HWND. Use the same ownership rules as message routing.
    if (!input_.Owns(under) || !ScreenToClient(parent_, &cursor))
      return false;
    return Bounds(element).Contains({static_cast<float>(cursor.x) / scale_,
                                     static_cast<float>(cursor.y) / scale_});
  } catch (...) {
    // The element can leave the tree while a pointer event is delivered.
    return false;
  }

  void PublishAnchors() {
    if (!anchors_dirty_ || rendering_ || !rendered_)
      return;
    // RTL can move the address slot without changing its size. Apply its
    // placement after native layout, then publish bounds on the next pass.
    if (header_.RefreshPlacement())
      return;
    // A first reveal may precede the root's initial XAML measure. Leave the
    // client path in place until its existing LayoutUpdated handler runs.
    if (placement_anchors_pending_ &&
        ((placed_chrome_[0] && root_.ActualWidth() <= 0) ||
         (placed_chrome_[1] && toolbar_root_.ActualWidth() <= 0) ||
         (layout_.toolbar_visible &&
          (!placed_chrome_[1] || header_.Toolbar().ActualHeight() <= 0))))
      return;
    anchors_dirty_ = false;
    drag_exclusions_.clear();
    header_.AppendDragExclusions(drag_exclusions_, layout_);
    // Control rows fail closed: a row becomes caption only in the gaps its
    // measured controls leave. A row measured with no control in it has not
    // been laid out on screen, so the whole row stays client input, and a
    // missed measurement can't turn its buttons, field or tabs into a grab
    // bar.
    const auto keep_client = [this](Rect row) {
      if (!row.empty() &&
          std::ranges::none_of(drag_exclusions_, [&row](const Rect& control) {
            return !control.empty() && control.x < row.right() &&
                   row.x < control.right() && control.y < row.bottom() &&
                   row.y < control.bottom();
          }))
        drag_exclusions_.push_back(row);
    };
    keep_client(FloatingSidebarClientBand());
    anchors_.clear();
    header_.AppendAnchors(anchors_,
                          layout_.toolbar_layout == ToolbarLayout::kSingle
                              ? layout_.sidebar_visible
                              : layout_.toolbar_visible,
                          layout_.sidebar_visible);
    Rect address_anchor;
    for (const auto& anchor : anchors_)
      if (anchor.kind == AnchorKind::kElement &&
          anchor.id == static_cast<std::uint64_t>(Element::kAddress) &&
          anchor.visible && !anchor.bounds.empty())
        address_anchor = anchor.bounds;
    command_bar_.SetAddressAnchor(address_anchor);
    for (const auto& anchor : anchors_)
      if (anchor.kind == AnchorKind::kElement &&
          anchor.id == static_cast<std::uint64_t>(Element::kAppMenu) &&
          anchor.visible && !anchor.bounds.empty())
        menu_.Reanchor(anchor.bounds);
    if (layout_.tabs == TabLayout::kVertical)
      sidebar_.AppendAnchors(anchors_, layout_.sidebar_visible);
    else
      sidebar_.AppendLibraryAnchor(anchors_, layout_.toolbar_visible);
    if (top_chrome_)
      top_chrome_->AppendAnchors(anchors_, layout_.toolbar_visible);
    tabs_.AppendAnchors(anchors_, layout_);
    if (layout_.tabs != TabLayout::kVertical)
      for (const auto& anchor : anchors_)
        if (anchor.kind == AnchorKind::kTab && anchor.visible)
          drag_exclusions_.push_back(anchor.bounds);
    if (top_chrome_)
      top_chrome_->AppendDragExclusions(drag_exclusions_,
                                        layout_.toolbar_visible);
    // Before the joined caption targets, which lie in the top row too.
    for (const auto& row : TopControlRows())
      keep_client(row);
    MeasureJoinedCaptionTargets();
    for (const auto& button : joined_caption_targets_)
      for (const auto& target : button)
        if (!target.empty())
          drag_exclusions_.push_back(target);
    // Keep partially covered device pixels on the control side when the SDK
    // converts these client DIP regions back to pixels.
    for (auto& control : drag_exclusions_) {
      if (control.empty())
        continue;
      const float left = std::floor(control.x * scale_) / scale_;
      const float top = std::floor(control.y * scale_) / scale_;
      const float right = std::ceil(control.right() * scale_) / scale_;
      const float bottom = std::ceil(control.bottom() * scale_) / scale_;
      control = {left, top, right - left, bottom - top};
    }
    if (onboarding_) {
      // Onboarding owns input over the chrome under this strip.
      const auto card = onboarding_->CardBounds();
      const auto controls =
          card ? std::span<const Rect>(&*card, 1) : std::span<const Rect>();
      const Rect strip{client_.x, client_.y, client_.width,
                       std::min(client_.height,
                                std::max(layout_.native_titlebar.height,
                                         kTokens.spacing.drag_strip_height))};
      frame_.Update(std::span(&strip, 1), controls, fullscreen_);
    } else {
      frame_.Update(layout_.drag_area(), drag_exclusions_, fullscreen_,
                    presented_ ? layout_.caption_strip : Rect{});
    }

    placement_anchors_pending_ = false;
    ConfigureDragHandles();
    PublishCaptionInput(CaptionInputBlocked(HasOpenFlyouts()));
    for (auto& anchor : anchors_)
      if (anchor.bounds.empty())
        anchor.visible = false;
    anchors_.push_back({AnchorKind::kElement,
                        static_cast<std::uint64_t>(Element::kSidebar),
                        layout_.sidebar, placed_chrome_[0].has_value()});
    anchors_.push_back(
        {AnchorKind::kElement, static_cast<std::uint64_t>(Element::kToolbar),
         layout_.toolbar, layout_.toolbar_visible && placed_chrome_[1]});
    delegate_.OnAnchorsChanged(anchors_);
  }

  void AttachFrameIslands() {
    for (const auto& source : {source_, toolbar_source_}) {
      if (!source)
        continue;
      if (auto result =
              frame_.AttachIsland(winrt::Microsoft::UI::GetWindowFromWindowId(
                  source.SiteBridge().WindowId()));
          !result)
        throw winrt::hresult_error(E_FAIL,
                                   winrt::to_hstring(result.error().message));
    }
  }

  HWND parent_;
  ShellViewDelegate& delegate_;
  const bool hosted_;
  bool presented_;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  bool anchors_dirty_ = true;
  bool settling_layout_ = false;
  const bool trace_menus_ = EnvFlag("KR_UI_MENU_TRACE");
  bool rendering_ = false, rendered_ = false;
  bool sidebar_hovered_ = false, toolbar_hovered_ = false;
  HorizontalLeave horizontal_leave_ = HorizontalLeave::kNone;
  std::uint64_t horizontal_hide_generation_ = 0;
  bool horizontal_toolbar_press_ = false, horizontal_toolbar_menu_ = false;
  bool horizontal_deactivated_ = false;
  std::uint64_t caption_hover_serial_ = 0, outside_hover_serial_ = 0;
  bool caption_hover_pending_ = false;
  bool outside_hover_pending_ = false, outside_hover_expired_ = false;
  HWND reveal_leave_window_ = nullptr;
  bool hover_refresh_queued_ = false;
  bool scroll_dismiss_queued_ = false;
  std::uint64_t input_interaction_ = 0;
  std::uint64_t download_input_serial_ = 0;
  bool focus_return_queued_ = false;
  bool modal_open_ = false, composing_ = false, pointer_down_ = false;
  FocusOwnership focus_;
  InputTrace trace_;
  bool workspace_gesture_active_ = false;
  SpaceId traced_space_;
  // The host window that had keyboard focus before chrome borrowed it.
  HWND return_focus_ = nullptr;
  bool fullscreen_ = false;
  ShellLayout layout_;
  Rect client_;
  float scale_ = 1;
  Brushes brushes_;
  DelayedTasks delayed_tasks_;
  NativeTitleBar titlebar_;
  NativeFrame frame_;
  NativeInput input_;
  NativeTypography typography_{input_};
  NativeAppearance appearance_{input_, typography_};
  std::array<NativeInputTarget, 3> input_targets_;
  std::array<IslandHide, 3> island_hide_;
  std::optional<CaptionRegion> toolbar_caption_region_;
  std::array<std::optional<ChromePlacement>, 2> placed_chrome_;
  bool placement_anchors_pending_ = false;
  std::array<Rect, 2> drag_handle_bands_{};
  std::vector<Rect> drag_handle_exclusions_;
  std::array<Rect, 2> placed_drag_handles_{};
  bool top_handle_hovered_ = false;
  float collapsed_chrome_height_ = 0;
  bool caption_bar_ = false;
  bool caption_requested_ = true;
  bool joined_caption_owner_ = false;
  NativeTitleBar::CaptionTargets joined_caption_targets_{};
  bool caption_metrics_queued_ = false;
  bool caption_first_presented_ = false;
  bool sdk_move_size_ = false;
  bool caption_input_blocked_ = false;
  std::vector<Rect> caption_exclusions_, caption_candidates_, caption_regions_;
  DragRegions caption_partition_;
  bool caption_reveal_ready_ = false;
  std::optional<Color> caption_floor_;
  WindowMaterialKind rendered_window_material_ = WindowMaterialKind::kSolid;
  winrt::Windows::UI::ViewManagement::UISettings effects_settings_{nullptr};
  winrt::Windows::UI::ViewManagement::UISettings::
      AdvancedEffectsEnabledChanged_revoker effects_changed_;
  winrt::Windows::UI::ViewManagement::UISettings::ColorValuesChanged_revoker
      accent_changed_;
  std::array<bool, 2> reveal_closing_{};
  xaml::FrameworkElement download_drag_source_{nullptr};
  std::move_only_function<void()> cancel_download_drag_;
  std::optional<CaptionRegion> onboarding_caption_region_;
  ImageCache images_;
  NativeMotion motion_;
  TabPreviewSurface tab_previews_;
  IconSet icons_{motion_, brushes_};
  GlassMaterials glass_;
  ViewContext context_;
  bool switcher_keys_ = false;
  std::unique_ptr<TabSwitcher> tab_switcher_;
  std::unique_ptr<SettingsWindow> settings_;
  std::unique_ptr<OnboardingView> onboarding_;
  std::unique_ptr<BrowserToolWindow> task_manager_, permission_manager_;
  std::unique_ptr<PermissionPromptView> permission_prompt_;
  std::unique_ptr<WorkspaceEditor> workspace_editor_;
  std::optional<std::pair<std::uint32_t, std::uint64_t>> space_creation_focus_;
  std::unique_ptr<BoostEditor> boost_editor_;
  std::unique_ptr<SplitChooser> split_chooser_;
  std::uint32_t shown_menu_request_ = 0;
  std::uint32_t menu_source_request_ = 0;
  bool menu_source_closing_ = false;
  Task menu_close_task_;
  bool closing_menu_ = false;
  bool returning_focus_ = false;
  bool hiding_menu_island_ = false;
  struct PendingTabRename {
    TabId tab;
    TabId anchor;
    std::string title;
  };
  std::optional<PendingTabRename> pending_tab_rename_;
  std::uint64_t tab_rename_request_ = 0;
  struct PendingFolderRename {
    SpaceId space;
    FolderId folder;
    std::uint64_t interaction;
    bool from_library;
  };
  std::optional<PendingFolderRename> pending_folder_rename_;
  bool folder_rename_queued_ = false;
  std::unique_ptr<DownloadArrival> download_arrival_;
  std::unique_ptr<QuickWindowCards> quick_window_cards_;
  std::unique_ptr<GlancePromptCard> glance_prompt_;
  std::optional<std::uint64_t> glance_return_generation_;
  std::uint64_t download_start_serial_ = 0;
  std::optional<Anchor> pending_focus_;
  ChromeHeader header_;
  TabList tabs_;
  SidebarChrome sidebar_;
  std::unique_ptr<TopChrome> top_chrome_;
  SidebarSplitter splitter_;
  CommandBar command_bar_;
  ThemeEditor theme_editor_;
  MenuPresenter menu_;
  LibraryPanel library_;
  TransientSurface notification_;
  std::unique_ptr<ThemeBackdrop> notification_backdrop_;
  controls::Border notification_surface_{nullptr};
  controls::TextBlock notification_label_{nullptr};
  ContentFade notification_fade_;
  std::uint64_t notification_serial_ = 0;
  ThemeBackdrop sidebar_backdrop_;
  std::optional<ThemeBackdrop> toolbar_backdrop_;
  Color seamless_color_;
  std::optional<SeamlessToolbarPalette> seamless_palette_;
  composition::SpriteVisual seamless_visual_{nullptr};
  composition::RectangleClip seamless_clip_{nullptr};
  composition::CompositionColorBrush seamless_brush_{nullptr};
  composition::ColorKeyFrameAnimation seamless_fade_{nullptr};
  Grid root_, toolbar_root_{nullptr};
  std::unique_ptr<UrlDropTarget> sidebar_drop_, toolbar_drop_;
  bool url_drag_active_ = false;
  Point url_drag_point_;
  FloatingChrome sidebar_surface_;
  std::optional<FloatingChrome> toolbar_surface_;
  std::array<ChromeReveal, 2> reveals_;
  std::array<bool, 2> reveal_animated_{};
  hosting::DesktopWindowXamlSource source_{nullptr}, toolbar_source_{nullptr};
  hosting::DesktopWindowXamlSource menu_source_{nullptr};
  Grid menu_root_{nullptr};
  xaml::FrameworkElement::Loaded_revoker menu_loaded_;
  std::vector<Anchor> anchors_;
  std::vector<Rect> drag_exclusions_;
  std::array<RootEvents, 2> events_;
  // Created on first open; its root handlers are revoked before it closes.
  std::unique_ptr<AgentPanel> agent_;
  std::array<RootEvents, AgentPanel::kIslands> agent_events_;
};

}  // namespace

namespace platform {

std::string_view Name() noexcept {
  return "windows-winui3";
}

Result<void> ShutdownRuntime() noexcept {
  return windows::ShutdownRuntime();
}

Result<void> CheckSupport() noexcept {
  return windows::CheckRuntimeSupport();
}

Result<std::unique_ptr<ShellView>> CreateShellView(
    const ShellViewParams& params,
    ShellViewDelegate& delegate) noexcept {
  if (!params.parent_window ||
      !IsWindow(static_cast<HWND>(params.parent_window)))
    return Fail(ErrorCode::kInvalidArgument, "A valid parent HWND is required");
  if (auto result = windows::EnsureRuntime(); !result) {
    WriteDefaultLog(LogLevel::kError, result.error().message);
    return std::unexpected(result.error());
  }
  try {
    return std::make_unique<WinUIShellView>(
        static_cast<HWND>(params.parent_window), delegate, params.theme,
        params.hosted);
  } catch (const winrt::hresult_error& error) {
    WriteDefaultLog(LogLevel::kError, winrt::to_string(error.message()));
    return Fail(ErrorCode::kPlatform,
                std::format("WinUI shell: {} (0x{:08x})",
                            winrt::to_string(error.message()),
                            static_cast<std::uint32_t>(error.code().value)));
  } catch (...) {
    return Fail(ErrorCode::kPlatform, "Could not create WinUI shell");
  }
}

void WriteDefaultLog(LogLevel level, std::string_view text) noexcept {
  try {
    const auto line =
        std::format("[krypton-ui {}] {}\n", static_cast<int>(level), text);
    OutputDebugStringA(line.c_str());
    std::fwrite(line.data(), 1, line.size(), stderr);
  } catch (...) {
  }
}

}  // namespace platform

}  // namespace kr
