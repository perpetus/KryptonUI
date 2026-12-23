#include "chrome_header.hpp"

#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <array>
#include <cmath>
#include <limits>

#include "icon_view.hpp"
#include "krypton/ui/layout/horizontal_layout.hpp"
#include "krypton/ui/presentation/chrome_layout.hpp"
#include "krypton/ui/presentation/menu_glyph_roles.hpp"
#include "native_appearance.hpp"

namespace kr::win {
using namespace controls;
using xaml::Thickness;
using xaml::Visibility;

namespace {
constexpr auto& kQuick = kTokens.quick_window;

void QuickButtonStyle(const Button& button,
                      double height,
                      Thickness padding,
                      double radius) {
  button.MinHeight(0);
  button.MinWidth(0);
  button.Height(height);
  button.Padding(padding);
  button.BorderThickness(UniformThickness(0));
  SetChromeCorners(button, UniformCorners(radius));
  button.VerticalAlignment(xaml::VerticalAlignment::Center);
}

void ButtonPalette(const Button& button,
                   const Brushes& brushes,
                   const media::Brush& hover,
                   const media::Brush& pressed) {
  button.Background(brushes.transparent);
  const auto resources = button.Resources();
  resources.Insert(winrt::box_value(L"ButtonBackgroundPointerOver"), hover);
  resources.Insert(winrt::box_value(L"ButtonBackgroundPressed"), pressed);
}
}  // namespace

bool ChromeHeader::FocusNative(Anchor target) {
  const auto focus = [](const controls::Control& control) {
    return control && control.IsEnabled() &&
           control.Visibility() == Visibility::Visible &&
           control.Focus(xaml::FocusState::Programmatic);
  };
  if (target.kind == AnchorKind::kAction) {
    for (auto* buttons : {&page_buttons_, &toolbar_buttons_}) {
      if (address_hidden_for_creation_ && buttons == &page_buttons_)
        continue;
      const auto found = buttons->find(ActionId{target.id});
      if (found != buttons->end())
        return focus(found->second->control);
    }
    return false;
  }
  if (target.kind != AnchorKind::kElement)
    return false;
  auto element = static_cast<Element>(target.id);
  if (element == Element::kAddress)
    return !address_hidden_for_creation_ && focus(address_);
  if (element == Element::kToolbar) {
    if (single_ && focus(app_menu_->control))
      return true;
    if (toggle_in_toolbar_ &&
        toggle_->control.Parent() == toolbar_navigation_ &&
        focus(toggle_->control))
      return true;
    return (quick_spaces_ && focus(quick_spaces_->control)) ||
           focus(promote_quick_) || focus(back_->control) ||
           focus(forward_->control) || focus(reload_->control) ||
           (!address_hidden_for_creation_ && focus(address_));
  }
  const NativeButton* button = nullptr;
  switch (element) {
    case Element::kBack:
      button = back_.get();
      break;
    case Element::kForward:
      button = forward_.get();
      break;
    case Element::kReload:
      button = reload_.get();
      break;
    case Element::kSecurityChip:
      if (address_hidden_for_creation_)
        return false;
      button = security_button_.get();
      break;
    case Element::kAppMenu:
      button = app_menu_.get();
      break;
    case Element::kCompactMode:
      button = toggle_.get();
      break;
    default:
      break;
  }
  return button && focus(button->control);
}

ChromeHeader::ChromeHeader(ViewContext& context, bool& anchors_dirty)
    : context_(context),
      anchors_dirty_(anchors_dirty),
      progress_(progress_layer_, context.motion) {
  for (const auto& panel : {leading_, navigation_, window_controls_, end_group_,
                            toolbar_, page_actions_}) {
    panel.Orientation(Orientation::Horizontal);
    panel.VerticalAlignment(xaml::VerticalAlignment::Center);
  }
  AddColumn(sidebar_top_, 0, xaml::GridUnitType::Auto);
  AddColumn(sidebar_top_, 1, xaml::GridUnitType::Star);
  AddColumn(sidebar_top_, 0, xaml::GridUnitType::Auto);
  AddColumn(toolbar_root_, 0, xaml::GridUnitType::Auto);
  AddColumn(toolbar_root_, 1, xaml::GridUnitType::Star);
  AddColumn(toolbar_root_, 0, xaml::GridUnitType::Auto);
  AddColumn(toolbar_root_, 0, xaml::GridUnitType::Auto);
  AddColumn(toolbar_navigation_, 0, xaml::GridUnitType::Auto);
  AddColumn(toolbar_navigation_, 1, xaml::GridUnitType::Star);
  toolbar_navigation_.VerticalAlignment(xaml::VerticalAlignment::Center);
  Grid::SetColumn(navigation_, 1);
  toolbar_navigation_.Children().Append(navigation_);
  toolbar_root_.Children().Append(toolbar_navigation_);
  Grid::SetColumn(tab_slot_, 2);
  toolbar_root_.Children().Append(tab_slot_);
  address_slot_.Children().Append(address_host_);
  toolbar_sized_ =
      toolbar_root_.SizeChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (quick_bar_)
          PlaceQuickAddress();
        else
          PlaceAddress();
      });
  slot_sized_ = address_slot_.SizeChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) { PlaceAddress(); });
  end_sized_ = end_group_.SizeChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) { PlaceAddress(); });

  const auto resources = toolbar_root_.Resources();
  resources.Insert(winrt::box_value(L"ButtonBackgroundPointerOver"),
                   toolbar_hover_);
  resources.Insert(winrt::box_value(L"ButtonBackgroundPressed"),
                   toolbar_pressed_);
  resources.Insert(winrt::box_value(L"ButtonForegroundPointerOver"),
                   toolbar_button_text_);
  resources.Insert(winrt::box_value(L"ButtonForegroundPressed"),
                   toolbar_button_text_);
  // Toolbar icons follow the chosen icon pack.
  const auto button = [&](IconRole role, std::wstring_view name, Task task,
                          IconArtwork artwork = IconArtwork::kSelectedPack) {
    auto item = PackButton(context_.icons, context_.brushes, role, name,
                           std::move(task), kTokens.spacing.icon_size, artwork);
    item->icon->SetBrush(toolbar_chrome_ink_);
    item->icon->SetAccentSurface(IconSurface::kToolbar);
    return item;
  };
  back_ = button(IconRole::kBack, NativeText(UiText::kBack),
                 [this] { context_.delegate.OnNavCommand(NavCommand::kBack); });
  forward_ = button(IconRole::kForward, NativeText(UiText::kForward), [this] {
    context_.delegate.OnNavCommand(NavCommand::kForward);
  });
  reload_ = button(
      IconRole::kReload, NativeText(UiText::kReload),
      [this] {
        context_.delegate.OnNavCommand(loading_ ? NavCommand::kStop
                                                : NavCommand::kReload);
      },
      IconArtwork::kFixedFluent);
  ContextFor(*back_, MenuKind::kBackHistory);
  ContextFor(*forward_, MenuKind::kForwardHistory);
  ContextFor(*reload_, MenuKind::kReload);
  const auto navigation_resources = navigation_.Resources();
  for (const auto* key :
       {L"ButtonBackground", L"ButtonBackgroundDisabled", L"ButtonBorderBrush",
        L"ButtonBorderBrushPointerOver", L"ButtonBorderBrushPressed",
        L"ButtonBorderBrushDisabled"})
    navigation_resources.Insert(winrt::box_value(winrt::hstring(key)),
                                context_.brushes.transparent);
  navigation_resources.Insert(winrt::box_value(L"ButtonForegroundDisabled"),
                              toolbar_muted_);
  for (const auto* item : {back_.get(), forward_.get(), reload_.get()}) {
    // Navigation moves between the toolbar and sidebar roots. Keep the
    // Pressed and PointerOver brushes local to the button template.
    const auto resources = item->control.Resources();
    resources.Insert(winrt::box_value(L"ButtonBackgroundPointerOver"),
                     toolbar_hover_);
    resources.Insert(winrt::box_value(L"ButtonBackgroundPressed"),
                     toolbar_pressed_);
    item->control.Background(context_.brushes.transparent);
    navigation_.Children().Append(item->control);
  }

  const auto caption = [&](std::wstring_view glyph, std::wstring_view name,
                           WindowCommand command) {
    return CaptionButton(context_.brushes, glyph, name, [this, command] {
      context_.delegate.OnWindowCommand(command);
    });
  };
  minimize_ = caption(glyphs::kMinimize, NativeText(UiText::kMinimize),
                      WindowCommand::kMinimize);
  maximize_ = caption(glyphs::kMaximize, NativeText(UiText::kMaximize),
                      WindowCommand::kToggleMaximize);
  close_ = caption(glyphs::kClose, NativeText(UiText::kCloseWindow),
                   WindowCommand::kClose);
  const auto close_resources = close_->control.Resources();
  close_resources.Insert(winrt::box_value(L"ButtonBackgroundPointerOver"),
                         context_.brushes.close_hover);
  close_resources.Insert(winrt::box_value(L"ButtonBackgroundPressed"),
                         context_.brushes.close_pressed);
  close_resources.Insert(winrt::box_value(L"ButtonForegroundPointerOver"),
                         context_.brushes.close_glyph);
  close_resources.Insert(winrt::box_value(L"ButtonForegroundPressed"),
                         context_.brushes.close_glyph);
  for (const auto* item : {minimize_.get(), maximize_.get(), close_.get()}) {
    item->control.Foreground(toolbar_ink_);
    window_controls_.Children().Append(item->control);
  }

  toggle_ = PackButton(
      context_.icons, context_.brushes, IconRole::kSidebar,
      NativeText(UiText::kCompactMode),
      [this] { context_.delegate.OnSidebarToggled(SidebarToggle::kCompact); });
  toggle_->control.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  toggle_->control.Background(context_.brushes.transparent);
  toggle_->control.AllowFocusOnInteraction(false);
  leading_.Children().Append(toggle_->control);
  ContextFor(*toggle_, MenuKind::kSidebarLayout);
  // The agent's chat button: in the actions row without a top bar,
  // otherwise the top bar's last button before the caption buttons.
  chat_ = PackButton(
      context_.icons, context_.brushes, IconRole::kChat,
      NativeText(UiText::kAgentTitle),
      [this] {
        context_.delegate.OnAgentAction(
            {.kind = AgentActionKind::kTogglePanel});
      },
      kTokens.agent.chat_glyph_size);
  chat_->control.Background(context_.brushes.transparent);
  chat_->control.Foreground(toolbar_ink_);
  chat_->icon->SetBrush(toolbar_ink_);
  chat_->control.Visibility(Visibility::Collapsed);
  sidebar_top_.Children().Append(leading_);

  app_menu_ = button(
      IconRole::kMore, NativeText(UiText::kAppMenu),
      [this] {
        context_.request_menu(MenuKind::kApp, 0,
                              context_.bounds(app_menu_->control));
      },
      IconArtwork::kFixedFluent);
  app_menu_->icon->Root().RenderTransformOrigin({0.5f, 0.5f});
  app_menu_->icon->Root().RenderTransform(app_menu_rotation_);
  end_group_.Children().Append(toolbar_);
  end_group_.Children().Append(media_slot_);
  end_group_.Children().Append(library_slot_);
  end_group_.Children().Append(app_menu_->control);
  end_group_.Children().Append(window_controls_);

  AddColumn(address_content_, 0, xaml::GridUnitType::Auto);
  AddColumn(address_content_, 1, xaml::GridUnitType::Star);
  AddColumn(address_content_, 0, xaml::GridUnitType::Auto);
  address_host_.VerticalAlignment(xaml::VerticalAlignment::Center);
  address_host_.Children().Append(progress_layer_);
  address_host_.Children().Append(address_content_);
  security_button_ = button(
      IconRole::kSearch, NativeText(UiText::kSecurity),
      [this] {
        context_.request_menu(MenuKind::kSecurity, 0,
                              context_.bounds(security_button_->control));
      },
      IconArtwork::kFixedFluent);
  const auto security_margin = security_button_->control.Margin();
  security_button_->control.Margin(
      {security_margin.Left, 0, security_margin.Right, 0});
  address_content_.Children().Append(security_button_->control);
  address_text_ = Label(NativeText(UiText::kAddress), kTokens.type.size);
  address_text_.FontWeight(kMedium);
  address_text_.Foreground(toolbar_text_);
  progress_.AttachText(address_text_, toolbar_text_, toolbar_muted_);
  Grid::SetColumn(address_, 1);
  Grid::SetColumn(page_actions_, 2);
  address_content_.Children().Append(address_);
  address_content_.Children().Append(page_actions_);
  address_.Content(address_text_);
  address_.AllowFocusOnInteraction(false);
  address_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  address_.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
  address_.Height(kTokens.spacing.pill_height);
  address_.MinWidth(0);
  address_.MinHeight(0);
  address_.Padding(UniformThickness(0));
  address_content_.Padding(Thickness{kTokens.spacing.field_padding, 0,
                                     kTokens.spacing.field_padding, 0});
  address_host_.Margin(Thickness{kTokens.spacing.urlbar_margin, 0,
                                 kTokens.spacing.urlbar_margin, 0});
  address_.BorderThickness(UniformThickness(0));
  SetChromeCorners(address_, UniformCorners(kTokens.radius.pill));
  address_.Background(context_.brushes.transparent);
  address_host_.Background(context_.brushes.chrome_pill);
  SetChromeCorners(address_host_, UniformCorners(kTokens.radius.pill));
  Accessible(address_, NativeText(UiText::kAddress));
  address_click_ = address_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
    if (address_.FocusState() == xaml::FocusState::Keyboard)
      context_.delegate.OnCommandBarRequested();
    else
      context_.delegate.OnAddressPointerRequested();
  });
  address_sized_ =
      address_host_.SizeChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
        anchors_dirty_ = true;
        if (quick_bar_)
          PlaceQuickAddress();
        else
          PlaceAddressActions();
      });
  ApplyPagePalette(std::nullopt);
  address_focused_ =
      address_host_.GotFocus(winrt::auto_revoke, [this](auto&&, auto&&) {
        context_.delegate.OnAddressFocusChanged(true);
      });
  address_blurred_ =
      address_host_.LostFocus(winrt::auto_revoke, [this](auto&&, auto&&) {
        const auto root = address_host_.XamlRoot();
        auto element = root ? xaml::Input::FocusManager::GetFocusedElement(root)
                                  .try_as<xaml::DependencyObject>()
                            : xaml::DependencyObject{nullptr};
        bool inside = false;
        while (element) {
          if (element == address_host_) {
            inside = true;
            break;
          }
          element = media::VisualTreeHelper::GetParent(element);
        }
        context_.delegate.OnAddressFocusChanged(inside);
      });
  SetSingleToolbar(false);
}

void ChromeHeader::ContextFor(NativeButton& button, MenuKind kind) {
  button.right_tapped = button.control.RightTapped(
      winrt::auto_revoke,
      [this, native = &button, kind](
          auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
        context_.request_menu(kind, 0, context_.bounds(native->control));
        args.Handled(true);
      });
}

void ChromeHeader::SetSingleToolbar(bool single) {
  if (initialized_ && single_ == single)
    return;
  single_ = single;
  initialized_ = true;
  const auto attach = [&](const xaml::FrameworkElement& element,
                          const Grid& parent, int column) {
    for (const auto& old : {sidebar_top_, address_row_, actions_row_,
                            toolbar_root_, address_host_}) {
      std::uint32_t index;
      if (old.Children().IndexOf(element, index))
        old.Children().RemoveAt(index);
    }
    Grid::SetColumn(element, column);
    parent.Children().Append(element);
  };
  std::uint32_t menu_index;
  for (const auto& panel : {leading_, end_group_})
    if (panel.Children().IndexOf(app_menu_->control, menu_index))
      panel.Children().RemoveAt(menu_index);
  app_menu_->control.AllowFocusOnInteraction(!single);
  if (single)
    leading_.Children().InsertAt(0, app_menu_->control);
  else {
    (void)end_group_.Children().IndexOf(library_slot_, menu_index);
    end_group_.Children().InsertAt(menu_index + 1, app_menu_->control);
  }
  anchors_dirty_ = true;
  std::uint32_t chat_index;
  for (const auto& panel : {leading_, end_group_})
    if (panel.Children().IndexOf(chat_->control, chat_index))
      panel.Children().RemoveAt(chat_index);
  if (single) {
    end_group_.Children().Append(chat_->control);
  } else {
    (void)end_group_.Children().IndexOf(app_menu_->control, chat_index);
    end_group_.Children().InsertAt(chat_index + 1, chat_->control);
  }
  std::uint32_t caption_index;
  if (end_group_.Children().IndexOf(window_controls_, caption_index))
    end_group_.Children().RemoveAt(caption_index);
  attach(end_group_, single ? actions_row_ : toolbar_root_, single ? 0 : 3);
  if (single) {
    attach(window_controls_, sidebar_top_, 2);
  } else {
    if (sidebar_top_.Children().IndexOf(window_controls_, caption_index))
      sidebar_top_.Children().RemoveAt(caption_index);
    end_group_.Children().Append(window_controls_);
  }
  attach(address_slot_, single ? address_row_ : toolbar_root_, single ? 0 : 1);
  address_row_.Height(single ? kTokens.spacing.pill_height : 0);
  actions_row_.Height(single ? std::numeric_limits<double>::quiet_NaN() : 0);
  const auto height = single ? kTokens.spacing.single_header_height
                             : kTokens.spacing.header_height;
  sidebar_top_.Height(height);
  const double margin = single ? kTokens.spacing.sidebar_padding / 2 : 0;
  sidebar_top_.Margin({0, margin, 0, margin});
  sidebar_top_.Padding(
      {0, 0, 0, single ? kTokens.spacing.separator_thickness : 0});
  const double outer = single ? kTokens.single_sidebar.address_outer_padding
                              : kTokens.spacing.field_padding;
  address_content_.Padding(
      {outer, single ? outer : 0, outer, single ? outer : 0});
  const auto radius = UniformCorners(kTokens.radius.button);
  SetChromeCorners(address_, radius);
  SetChromeCorners(address_host_, radius);
  address_.Height(single ? kTokens.spacing.pill_height
                         : kTokens.spacing.field_height);
  address_host_.Height(address_.Height());
  for (const auto* button : {minimize_.get(), maximize_.get(), close_.get()})
    button->control.Height(height);
}

void ChromeHeader::PlaceNavigation(bool neutral_ink) {
  const auto alignment = single_ ? xaml::HorizontalAlignment::Right
                                 : xaml::HorizontalAlignment::Left;
  if (navigation_.HorizontalAlignment() != alignment)
    navigation_.HorizontalAlignment(alignment);
  if (navigation_in_sidebar_ != single_) {
    auto children = (single_ ? toolbar_navigation_ : sidebar_top_).Children();
    std::uint32_t index;
    if (children.IndexOf(navigation_, index))
      children.RemoveAt(index);
    if (single_)
      sidebar_top_.Children().InsertAt(1, navigation_);
    else
      toolbar_navigation_.Children().Append(navigation_);
    navigation_in_sidebar_ = single_;
    anchors_dirty_ = true;
  }
  if (neutral_navigation_ == neutral_ink)
    return;
  neutral_navigation_ = neutral_ink;
  const auto& brushes = context_.brushes;
  const auto& ink = neutral_ink ? brushes.chrome_icon : toolbar_chrome_ink_;
  const auto& muted = neutral_ink ? brushes.chrome_muted : toolbar_muted_;
  navigation_.Resources().Insert(winrt::box_value(L"ButtonForegroundDisabled"),
                                 muted);
  for (const auto* button : {back_.get(), forward_.get(), reload_.get()}) {
    button->icon->SetAccentSurface(neutral_ink ? IconSurface::kChrome
                                               : IconSurface::kToolbar);
    button->icon->SetBrush(
        !button->control.IsEnabled() && brushes.high_contrast() ? muted : ink);
    ButtonPalette(button->control, brushes,
                  neutral_ink ? brushes.hover : toolbar_hover_,
                  neutral_ink ? brushes.pressed : toolbar_pressed_);
  }
}

void ChromeHeader::SetLayout(const ShellLayout& layout) {
  SetSingleToolbar(layout.toolbar_layout == ToolbarLayout::kSingle);
  if (toggle_->control.IsEnabled() == layout.sidebar_creating_space)
    toggle_->control.IsEnabled(!layout.sidebar_creating_space);
  SetSpaceCreationAddressHidden(single_ && layout.sidebar_creating_space,
                                single_ && layout.sidebar_visible);
  const bool toggle_in_toolbar = layout.vertical_top_toolbar();
  const bool docked_sidebar =
      layout.sidebar_visible && !layout.sidebar_overlays;
  const auto toggle_parent = !toggle_in_toolbar ? leading_.Children()
                             : layout.sidebar_on_right
                                 ? end_group_.Children()
                                 : toolbar_navigation_.Children();
  std::uint32_t toggle_index;
  if (!toggle_parent.IndexOf(toggle_->control, toggle_index)) {
    for (const auto& children :
         {leading_.Children(), toolbar_navigation_.Children(),
          end_group_.Children()})
      if (children.IndexOf(toggle_->control, toggle_index))
        children.RemoveAt(toggle_index);
    if (single_)
      toggle_parent.InsertAt(1, toggle_->control);
    else if (toggle_in_toolbar && layout.sidebar_on_right &&
             toggle_parent.IndexOf(window_controls_, toggle_index))
      toggle_parent.InsertAt(toggle_index, toggle_->control);
    else
      toggle_parent.InsertAt(0, toggle_->control);
    anchors_dirty_ = true;
  }
  const auto& brushes = context_.brushes;
  const bool neutral_toggle =
      !toggle_in_toolbar || (layout.seamless_toolbar && docked_sidebar);
  if (neutral_corner_toggle_ != neutral_toggle ||
      toggle_in_toolbar_ != toggle_in_toolbar) {
    neutral_corner_toggle_ = neutral_toggle;
    toggle_->icon->SetBrush(neutral_toggle ? brushes.chrome_icon
                                           : toolbar_chrome_ink_);
    toggle_->icon->SetAccentSurface(neutral_toggle ? IconSurface::kChrome
                                                   : IconSurface::kToolbar);
    ButtonPalette(toggle_->control, brushes,
                  neutral_toggle ? brushes.hover : toolbar_hover_,
                  neutral_toggle ? brushes.pressed : toolbar_pressed_);
  }
  toggle_in_toolbar_ = toggle_in_toolbar;
  const xaml::GridLength toggle_slot{layout.toolbar_sidebar_slot_width,
                                     layout.toolbar_sidebar_slot_width > 0
                                         ? xaml::GridUnitType::Pixel
                                         : xaml::GridUnitType::Auto};
  const auto toggle_column = toolbar_navigation_.ColumnDefinitions().GetAt(0);
  if (toggle_column.Width() != toggle_slot) {
    toggle_column.Width(toggle_slot);
    toolbar_sidebar_slot_width_ = layout.toolbar_sidebar_slot_width;
    anchors_dirty_ = true;
  }
  const auto toggle_alignment =
      layout.sidebar_icon_only && layout.toolbar_sidebar_slot_width > 0
          ? xaml::HorizontalAlignment::Center
          : xaml::HorizontalAlignment::Left;
  if (toggle_->control.HorizontalAlignment() != toggle_alignment)
    toggle_->control.HorizontalAlignment(toggle_alignment);
  PlaceNavigation(single_);
  const bool neutral_captions =
      layout.joined_captions && docked_sidebar && layout.sidebar_on_right;
  if (neutral_captions_ != neutral_captions) {
    neutral_captions_ = neutral_captions;
    const auto& ink = neutral_captions ? brushes.icon : toolbar_ink_;
    const auto& text = neutral_captions ? brushes.text : toolbar_button_text_;
    for (const auto* button : {minimize_.get(), maximize_.get(), close_.get()})
      button->control.Foreground(ink);
    for (const auto* button : {minimize_.get(), maximize_.get()}) {
      const auto resources = button->control.Resources();
      resources.Insert(winrt::box_value(L"ButtonForegroundPointerOver"), text);
      resources.Insert(winrt::box_value(L"ButtonForegroundPressed"), text);
      ButtonPalette(button->control, brushes,
                    neutral_captions ? brushes.hover : toolbar_hover_,
                    neutral_captions ? brushes.pressed : toolbar_pressed_);
    }
  }
  const bool caption_mode_changed = joined_captions_ != layout.joined_captions;
  if (caption_mode_changed) {
    SetCaptionPointer(std::nullopt, false);
    joined_captions_ = layout.joined_captions;
    for (const auto* button :
         {minimize_.get(), maximize_.get(), close_.get()}) {
      button->control.AllowFocusOnInteraction(!joined_captions_);
      if (joined_captions_)
        button->control.Background(context_.brushes.transparent);
      else
        button->control.ClearValue(controls::Control::BackgroundProperty());
    }
  }
  if (joined_captions_) {
    for (const auto* button : {minimize_.get(), maximize_.get(), close_.get()})
      if (button->control.Height() != layout.toolbar_controls.height)
        button->control.Height(layout.toolbar_controls.height);
    const xaml::CornerRadius corner{
        0, neutral_captions ? 0 : layout.card_radius, 0, 0};
    SetResolvedCorners(close_->control, corner);
  } else if (caption_mode_changed) {
    SetChromeCorners(close_->control, UniformCorners(0));
    for (const auto* button : {minimize_.get(), maximize_.get(), close_.get()})
      button->control.Height(single_ ? kTokens.spacing.single_header_height
                                     : kTokens.spacing.header_height);
  }
  if (layout.quick)
    EnsureQuickBar();
  chrome_visible_ = single_ ? layout.sidebar_visible : layout.toolbar_visible;
  row_height_ = layout.chrome_row_height;
  const double sidebar_row_height = single_ ? row_height_ : 0;
  if (sidebar_top_.Height() != sidebar_row_height)
    sidebar_top_.Height(sidebar_row_height);
  const double address_row_height = single_ ? row_height_ : 0;
  if (address_row_.Height() != address_row_height)
    address_row_.Height(address_row_height);
  const auto& spacing = kTokens.spacing;
  const double field_height =
      layout.quick
          ? std::min<double>(layout.address_only ? kQuick.launcher_field_height
                                                 : kQuick.field_height,
                             row_height_)
          : std::min<double>(
                spacing.button_size,
                std::max(0.0, row_height_ - 2 * spacing.button_margin));
  if (address_.Height() != field_height)
    address_.Height(field_height);
  if (address_host_.Height() != field_height)
    address_host_.Height(field_height);
  const double menu_angle = layout.tabs == TabLayout::kVertical ? 0 : 90;
  if (app_menu_rotation_.Angle() != menu_angle)
    app_menu_rotation_.Angle(menu_angle);
  compact_tabs_ = layout.tabs == TabLayout::kCompact;
  centered_address_ = layout.centered_address && !single_ && !compact_tabs_;
  toolbar_root_.ColumnDefinitions().GetAt(2).Width(
      {compact_tabs_ ? 1.0 : 0.0,
       compact_tabs_ ? xaml::GridUnitType::Star : xaml::GridUnitType::Auto});
  PlaceAddress();
}

std::array<Rect, 3> ChromeHeader::CaptionBounds() const {
  if (!joined_captions_ || !window_controls_visible_)
    return {};
  return {context_.bounds(minimize_->control),
          context_.bounds(maximize_->control),
          context_.bounds(close_->control)};
}

void ChromeHeader::SetCaptionPointer(std::optional<std::size_t> button,
                                     bool pressed) {
  if (caption_hover_ == button && caption_pressed_ == pressed)
    return;
  const std::array buttons{minimize_.get(), maximize_.get(), close_.get()};
  if (caption_hover_ && caption_hover_ != button)
    xaml::VisualStateManager::GoToState(buttons[*caption_hover_]->control,
                                        L"Normal", true);
  caption_hover_ = button;
  caption_pressed_ = pressed;
  if (button)
    xaml::VisualStateManager::GoToState(
        buttons[*button]->control, pressed ? L"Pressed" : L"PointerOver", true);
}

void ChromeHeader::EnsureQuickBar() {
  if (quick_bar_)
    return;
  quick_bar_ = true;
  for (const xaml::UIElement& element : std::array<xaml::UIElement, 7>{
           toolbar_, media_slot_, library_slot_, app_menu_->control,
           chat_->control, forward_->control, reload_->control})
    element.Visibility(Visibility::Collapsed);
  quick_actions_sized_ = page_actions_.SizeChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) { PlaceQuickAddress(); });
  navigation_.Spacing(kQuick.gap);
  navigation_.Margin({0, 0, kQuick.gap, 0});
  for (const auto* button : {minimize_.get(), maximize_.get(), close_.get()})
    button->control.Height(kQuick.bar_height);
  back_->control.Visibility(Visibility::Collapsed);
  window_controls_.Visibility(Visibility::Visible);
  address_host_.VerticalAlignment(xaml::VerticalAlignment::Center);
  SetChromeCorners(address_host_, UniformCorners(kQuick.radius));
  address_content_.Padding(UniformThickness(0));
  SetChromeCorners(address_, UniformCorners(kQuick.radius));
  address_text_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  address_text_.TextAlignment(xaml::TextAlignment::Center);
  address_text_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  address_content_.Children().RemoveAt(1);
  Grid::SetColumn(address_, 0);
  Grid::SetColumnSpan(address_, 3);
  quick_drag_.emplace(address_);
  address_content_.Children().RemoveAt(0);
  address_content_.Children().InsertAt(0, address_);
  quick_leading_ = StackPanel();
  quick_leading_.Orientation(Orientation::Horizontal);
  quick_leading_.VerticalAlignment(xaml::VerticalAlignment::Center);
  quick_leading_.Children().Append(security_button_->control);
  quick_leading_sized_ = quick_leading_.SizeChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) { PlaceQuickAddress(); });
  quick_profile_ = Button();
  QuickButtonStyle(
      quick_profile_, kQuick.field_height - 2 * kQuick.profile_inset,
      {kQuick.profile_padding_inline, 0, kQuick.profile_padding_inline, 0},
      kQuick.profile_radius);
  quick_profile_.MaxWidth(kQuick.profile_maximum_width);
  quick_profile_.Visibility(Visibility::Collapsed);
  Grid profile;
  AddColumn(profile, 0, xaml::GridUnitType::Auto);
  AddColumn(profile, 1, xaml::GridUnitType::Star);
  quick_profile_glyph_ = Glyph(L"", kQuick.profile_glyph_size);
  quick_profile_glyph_.Margin({0, 0, kQuick.profile_gap, 0});
  quick_profile_name_ =
      Label(L"", kTokens.type.size * kQuick.profile_text_scale);
  quick_profile_name_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  Grid::SetColumn(quick_profile_name_, 1);
  profile.Children().Append(quick_profile_glyph_);
  profile.Children().Append(quick_profile_name_);
  quick_profile_.Content(profile);
  quick_profile_clicked_ =
      quick_profile_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
        context_.request_menu(MenuKind::kQuickWindowProfiles, 0,
                              context_.bounds(quick_profile_));
      });
  quick_leading_.Children().Append(quick_profile_);
  address_content_.Children().InsertAt(1, quick_leading_);
  progress_layer_.Children().Clear();
  quick_progress_ = ProgressBar();
  quick_progress_.Height(kQuick.progress_height);
  quick_progress_.MinHeight(0);
  quick_progress_.Margin(
      {kQuick.radius, 0, kQuick.radius, kQuick.progress_inset});
  quick_progress_.VerticalAlignment(xaml::VerticalAlignment::Bottom);
  quick_progress_.IsHitTestVisible(false);
  quick_progress_.Maximum(1);
  quick_progress_.Visibility(Visibility::Collapsed);
  progress_layer_.Visibility(Visibility::Visible);
  progress_layer_.Children().Append(quick_progress_);
  address_host_.Children().RemoveAt(0);
  address_host_.Children().Append(progress_layer_);
  xaml::Hosting::ElementCompositionPreview::SetIsTranslationEnabled(
      address_text_, true);
  quick_address_visual_ =
      xaml::Hosting::ElementCompositionPreview::GetElementVisual(address_text_);

  anchors_dirty_ = true;
  if (!context_.delegate.CanPromoteQuickWindow())
    return;
  const auto split_height = kQuick.field_height + kQuick.open_extra_height;
  quick_split_ = Border();
  quick_split_.Height(split_height);
  quick_split_.VerticalAlignment(xaml::VerticalAlignment::Center);
  quick_split_.BorderThickness(UniformThickness(kQuick.open_stroke));
  SetChromeCorners(quick_split_, UniformCorners(kQuick.radius));
  Grid split;
  AddColumn(split, 0, xaml::GridUnitType::Auto);
  AddColumn(split, 0, xaml::GridUnitType::Auto);
  AddColumn(split, 1, xaml::GridUnitType::Star);
  quick_split_.Child(split);
  navigation_.Children().InsertAt(0, quick_split_);

  quick_spaces_ = PackButton(
      context_.icons, context_.brushes, IconRole::kChevronDown,
      NativeText(UiText::kQuickWindowChooseSpace),
      [this] {
        context_.request_menu(MenuKind::kQuickWindowSpaces, 0,
                              context_.bounds(quick_spaces_->control));
      },
      kQuick.chevron_size);
  QuickButtonStyle(
      quick_spaces_->control, split_height - 2 * kQuick.open_stroke,
      {kQuick.chevron_padding, 0, kQuick.chevron_padding, 0}, kQuick.radius);
  quick_spaces_->control.Width(2 * kQuick.chevron_padding +
                               kQuick.chevron_size);
  quick_spaces_->control.Visibility(Visibility::Collapsed);
  split.Children().Append(quick_spaces_->control);
  quick_divider_ = Border();
  quick_divider_.Width(kQuick.open_stroke);
  quick_divider_.Visibility(Visibility::Collapsed);
  Grid::SetColumn(quick_divider_, 1);
  split.Children().Append(quick_divider_);

  promote_quick_ = Button();
  QuickButtonStyle(promote_quick_, split_height - 2 * kQuick.open_stroke,
                   {kQuick.gap, 0, kQuick.open_outer_padding, 0},
                   kQuick.radius);
  Grid label;
  AddColumn(label, 1, xaml::GridUnitType::Star);
  AddColumn(label, 0, xaml::GridUnitType::Auto);
  label.ColumnSpacing(kQuick.gap);
  promote_quick_.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
  quick_open_label_ = Label(L"", kTokens.type.size);
  quick_open_label_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  quick_space_prefix_ = xaml::Documents::Run();
  quick_space_ = xaml::Documents::Run();
  quick_space_.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
  quick_space_suffix_ = xaml::Documents::Run();
  quick_open_label_.Inlines().Append(quick_space_prefix_);
  quick_open_label_.Inlines().Append(quick_space_);
  quick_open_label_.Inlines().Append(quick_space_suffix_);
  label.Children().Append(quick_open_label_);
  quick_chip_ = Border();
  quick_chip_.Padding(
      {kQuick.shortcut_padding_inline, kQuick.shortcut_padding_block,
       kQuick.shortcut_padding_inline, kQuick.shortcut_padding_block});
  SetChromeCorners(quick_chip_, UniformCorners(kQuick.shortcut_radius));
  quick_chip_.VerticalAlignment(xaml::VerticalAlignment::Center);
  quick_shortcut_ = Label(L"", kTokens.type.size * kQuick.shortcut_scale);
  quick_chip_.Child(quick_shortcut_);
  quick_chip_.Visibility(Visibility::Collapsed);
  Grid::SetColumn(quick_chip_, 1);
  label.Children().Append(quick_chip_);
  promote_quick_.Content(label);
  promote_quick_clicked_ = promote_quick_.Click(
      winrt::auto_revoke,
      [this](auto&&, auto&&) { context_.delegate.OnQuickWindowPromoted(); });
  Grid::SetColumn(promote_quick_, 2);
  split.Children().Append(promote_quick_);
}

void ChromeHeader::PlaceQuickAddress() {
  if (quick_split_ && toolbar_root_.ActualWidth() > 0) {
    const double reserved_back =
        back_->control.Visibility() == Visibility::Visible
            ? back_->control.Width() + kQuick.gap
            : 0;
    const double max_width = std::max<double>(
        kQuick.open_minimum_width,
        toolbar_root_.ActualWidth() - 3 * kTokens.caption.button_width -
            kQuick.gap - reserved_back - kQuick.address_minimum_width);
    if (quick_split_.MaxWidth() != max_width)
      quick_split_.MaxWidth(max_width);
  }
  const auto width = address_host_.ActualWidth();
  const auto gutter =
      std::max({width * kQuick.address_inset, quick_leading_.ActualWidth(),
                page_actions_.Visibility() == Visibility::Visible
                    ? page_actions_.ActualWidth()
                    : 0});
  const auto pad = std::min(gutter, width / 2);
  const Thickness padding{pad, 0, pad, 0};
  if (address_.Padding() != padding) {
    address_.Padding(padding);
    // The padding bounds the field's drag gutters.
    anchors_dirty_ = true;
  }
}

void ChromeHeader::SetQuickBarPalette() {
  auto& brushes = context_.brushes;
  const auto foreground = brushes.chrome_text.Color();
  // Chrome resolves tinted text near black or white against the Space theme.
  const bool light_foreground =
      2 * (foreground.R + foreground.G + foreground.B) >
      3 * std::numeric_limits<std::uint8_t>::max();
  const auto& palette = light_foreground ? kQuick.dark : kQuick.light;
  const bool contrast = brushes.high_contrast();
  const auto surface =
      contrast ? brushes.menu_background : brushes.For(Color{palette.surface});
  const auto ink = contrast ? brushes.text : brushes.For(Color{palette.ink});
  const auto line =
      contrast ? brushes.separator : brushes.For(Color{palette.line});
  const auto hover =
      contrast ? brushes.hover : brushes.For(Color{palette.hover});
  const auto pressed =
      contrast ? brushes.pressed : brushes.For(Color{palette.pressed});
  ButtonPalette(quick_profile_, brushes, hover, pressed);
  quick_profile_.Background(
      contrast ? brushes.pill : brushes.For(Color{palette.shortcut_surface}));
  quick_profile_name_.Foreground(ink);
  quick_profile_glyph_.Foreground(ink);
  if (!promote_quick_)
    return;
  quick_split_.Background(surface);
  quick_split_.BorderBrush(line);
  quick_divider_.Background(line);
  quick_spaces_->icon->SetBrush(ink);
  quick_spaces_->icon->Root().Opacity(contrast ? 1 : kQuick.chevron_opacity);
  quick_open_label_.Foreground(contrast ? ink
                                        : brushes.For(Color{palette.muted}));
  quick_space_.Foreground(contrast ? ink : brushes.For(Color{palette.space}));
  quick_chip_.Background(
      contrast ? brushes.pill : brushes.For(Color{palette.shortcut_surface}));
  quick_shortcut_.Foreground(
      contrast ? ink : brushes.For(Color{palette.shortcut_ink}));
  ButtonPalette(quick_spaces_->control, brushes, hover, pressed);
  ButtonPalette(promote_quick_, brushes, hover, pressed);
}

void ChromeHeader::SetQuickLoading(bool loading) {
  const bool animated =
      context_.motion.Enabled(context_.brushes.high_contrast());
  if (loading == quick_loading_ && animated == quick_motion_)
    return;
  using winrt::Windows::Foundation::Numerics::float3;
  const float3 target{0, loading ? -kQuick.loading_lift : 0, 0};
  if (loading != quick_loading_ && animated) {
    const auto compositor = quick_address_visual_.Compositor();
    const auto& curve = kQuick.loading_easing;
    const auto easing = compositor.CreateCubicBezierEasingFunction(
        {curve[0], curve[1]}, {curve[2], curve[3]});
    const auto slide = compositor.CreateVector3KeyFrameAnimation();
    slide.Duration(Ms(context_.motion.Duration(kQuick.loading_motion_ms)));
    slide.InsertKeyFrame(1, target, easing);
    quick_address_visual_.StartAnimation(L"Translation", slide);
  } else {
    quick_address_visual_.StopAnimation(L"Translation");
    quick_address_visual_.Properties().InsertVector3(L"Translation", target);
  }
  quick_loading_ = loading;
  quick_motion_ = animated;
}

void ChromeHeader::RenderQuickBar(const ShellViewModel& vm) {
  if (!rendered_ || address_value_ != vm.header.address_text ||
      vm.changed.Has(Dirty::kText)) {
    address_value_ = vm.header.address_text;
    const auto text = address_value_.empty()
                          ? address_placeholder_
                          : winrt::to_hstring(address_value_);
    address_text_.Text(text);
    SetToolTip(address_, text);
  }
  const auto* info = vm.quick_window.info;
  const bool launcher = vm.layout.address_only;
  const auto set_visible = [](const xaml::UIElement& element, bool shown) {
    const auto visible = shown ? Visibility::Visible : Visibility::Collapsed;
    if (element.Visibility() != visible)
      element.Visibility(visible);
  };
  const auto profile =
      info ? std::string_view(info->profile_name) : std::string_view{};
  const auto glyph =
      info ? std::string_view(info->profile_glyph) : std::string_view{};
  if (quick_profile_value_ != profile || quick_profile_icon_ != glyph) {
    quick_profile_value_ = profile;
    quick_profile_icon_ = glyph;
    const auto label = winrt::to_hstring(profile);
    quick_profile_name_.Text(label);
    quick_profile_glyph_.Text(winrt::to_hstring(glyph));
    set_visible(quick_profile_glyph_, !glyph.empty());
    Accessible(quick_profile_, label);
    SetToolTip(quick_profile_, label);
  }
  set_visible(quick_profile_, !launcher && !profile.empty());
  set_visible(security_button_->control,
              !launcher && profile.empty() && vm.header.show_site_security);
  set_visible(window_controls_, !launcher);
  set_visible(page_actions_, !launcher);
  const auto back = !launcher && vm.header.can_go_back ? Visibility::Visible
                                                       : Visibility::Collapsed;
  if (back_->control.Visibility() != back) {
    back_->control.Visibility(back);
    PlaceQuickAddress();
    anchors_dirty_ = true;
  }
  if (!rendered_ || maximized_ != vm.header.maximized) {
    maximized_ = vm.header.maximized;
    SetButtonText(*maximize_, maximized_ ? restore_text_ : maximize_text_);
    maximize_->glyph.Text(
        winrt::hstring(maximized_ ? glyphs::kRestore : glyphs::kMaximize));
  }
  if (promote_quick_) {
    const auto shortened =
        info ? std::string_view(info->space_short_name) : std::string_view{};
    const auto name = vm.quick_window.space_name.empty()
                          ? shortened
                          : vm.quick_window.space_name;
    const auto binding =
        info ? std::string_view(info->promote_shortcut) : std::string_view{};
    if (!rendered_ || vm.changed.Has(Dirty::kText) ||
        quick_space_name_ != name || quick_space_short_ != shortened ||
        quick_binding_ != binding) {
      quick_space_name_ = name;
      quick_space_short_ = shortened;
      quick_binding_ = binding;
      std::wstring prefix{quick_open_pattern_.c_str()}, suffix;
      const auto marker = prefix.find(L"{0}");
      if (marker != std::wstring::npos) {
        suffix = prefix.substr(marker + 3);
        prefix.resize(marker);
      } else if (!prefix.empty()) {
        prefix += L" ";
      }
      const auto full =
          name.empty() ? quick_open_fallback_
                       : winrt::hstring(
                             prefix + winrt::to_hstring(name).c_str() + suffix);
      quick_space_prefix_.Text(name.empty() ? quick_open_fallback_
                                            : winrt::hstring(prefix));
      quick_space_.Text(
          name.empty()
              ? winrt::hstring{}
              : winrt::to_hstring(shortened.empty() ? name : shortened));
      quick_space_suffix_.Text(name.empty() ? winrt::hstring{}
                                            : winrt::hstring(suffix));
      quick_shortcut_.Text(winrt::to_hstring(binding));
      quick_chip_.Visibility(binding.empty() ? Visibility::Collapsed
                                             : Visibility::Visible);
      SetToolTip(promote_quick_, full);
      Accessible(promote_quick_, full);
      anchors_dirty_ = true;
    }
    const auto chooser = info ? Visibility::Visible : Visibility::Collapsed;
    if (quick_spaces_->control.Visibility() != chooser) {
      quick_spaces_->control.Visibility(chooser);
      quick_divider_.Visibility(chooser);
      anchors_dirty_ = true;
    }
  }
  const auto nav_visibility =
      !launcher && (promote_quick_ || vm.header.can_go_back)
          ? Visibility::Visible
          : Visibility::Collapsed;
  if (navigation_.Visibility() != nav_visibility)
    navigation_.Visibility(nav_visibility);
  if (!rendered_ || vm.changed.Has(Dirty::kTheme))
    SetQuickBarPalette();
  if (!rendered_ ||
      vm.changed.HasAny(Dirty::kActions | Dirty::kImages | Dirty::kLayout)) {
    images_ = vm.images;
    struct BorrowScope {
      const ImageStore*& images;
      ~BorrowScope() { images = nullptr; }
    } scope{images_};
    ReconcileActions(vm.page_actions, page_actions_, page_buttons_);
    PlaceQuickAddress();
  }
  const bool loading = !launcher && vm.loading_progress.visible &&
                       !vm.header.fullscreen && vm.header.is_loading;
  const auto progress_visibility =
      loading ? Visibility::Visible : Visibility::Collapsed;
  if (quick_progress_.Visibility() != progress_visibility)
    quick_progress_.Visibility(progress_visibility);
  if (loading && quick_progress_.Value() != vm.loading_progress.state.progress)
    quick_progress_.Value(vm.loading_progress.state.progress);
  SetQuickLoading(loading);
  security_button_->icon->SetRole(
      vm.header.security == SecurityLevel::kNone     ? IconRole::kSearch
      : vm.header.security == SecurityLevel::kSecure ? IconRole::kLock
                                                     : IconRole::kInfo);
  rendered_ = true;
}

bool ChromeHeader::PlaceAddress() {
  if (placing_address_)
    return false;
  placing_address_ = true;
  struct Reset {
    bool& flag;
    ~Reset() { flag = false; }
  } reset{placing_address_};
  const float width = static_cast<float>(toolbar_root_.ActualWidth());
  bool changed = PlaceToolbarExtensions(width);
  xaml::GridLength address_column{1, xaml::GridUnitType::Star};
  if (compact_tabs_) {
    const float available =
        std::max(0.0f, width - static_cast<float>(navigation_.ActualWidth() +
                                                  end_group_.ActualWidth()));
    const float minimum_address =
        2 * (kTokens.spacing.button_size + kTokens.spacing.field_padding);
    const float minimum_tabs =
        kTokens.spacing.tab_padding + kTokens.spacing.icon_size +
        kTokens.spacing.tab_icon_gap + kTokens.spacing.close_button_size +
        kTokens.spacing.button_size;
    address_column = {
        CompactAddressWidth(available, minimum_address, minimum_tabs),
        xaml::GridUnitType::Pixel};
  }
  const auto column = toolbar_root_.ColumnDefinitions().GetAt(1);
  if (column.Width() != address_column) {
    column.Width(address_column);
    changed = true;
  }
  const float inset =
      quick_bar_ ? kQuick.field_margin : kTokens.spacing.urlbar_margin;
  double desired_width = std::numeric_limits<double>::quiet_NaN();
  auto alignment = xaml::HorizontalAlignment::Stretch;
  xaml::Thickness margin{inset, 0, inset, 0};
  if (centered_address_) {
    const float slot_width = static_cast<float>(address_slot_.ActualWidth());
    const float slot_x =
        address_slot_.TransformToVisual(toolbar_root_).TransformPoint({0, 0}).X;
    const Rect slot{slot_x + inset, 0, std::max(0.0f, slot_width - 2 * inset),
                    static_cast<float>(address_host_.ActualHeight())};
    const auto bounds = CenteredAddressBounds(
        slot, width,
        2 * (kTokens.spacing.button_size + kTokens.spacing.field_padding));
    desired_width = bounds.width;
    if (extensions_in_toolbar_) {
      alignment = xaml::HorizontalAlignment::Center;
    } else {
      alignment = xaml::HorizontalAlignment::Left;
      margin = {bounds.x - slot_x, 0, 0, 0};
    }
  }
  const auto current_width = address_host_.Width();
  if (std::isnan(desired_width) ? !std::isnan(current_width)
                                : current_width != desired_width) {
    address_host_.Width(desired_width);
    changed = true;
  }
  if (address_host_.HorizontalAlignment() != alignment) {
    address_host_.HorizontalAlignment(alignment);
    changed = true;
  }
  if (address_host_.Margin() != margin) {
    address_host_.Margin(margin);
    changed = true;
  }
  if (changed)
    anchors_dirty_ = true;
  return changed;
}

void ChromeHeader::ApplyPagePalette(
    const std::optional<SeamlessToolbarPalette>& palette) {
  const auto set = [](const media::SolidColorBrush& brush, const auto& color) {
    if (brush.Color() != color)
      brush.Color(color);
  };
  const auto& normal = context_.brushes;
  const auto ink = palette ? NativeColor(palette->ink) : normal.icon.Color();
  set(toolbar_ink_, ink);
  set(toolbar_chrome_ink_, palette ? ink : normal.chrome_icon.Color());
  const auto text = palette ? ink : normal.chrome_text.Color();
  // The rasterized Boost indicator follows the bar's text ink. Redraw it only
  // when that ink changes (a polarity switch), not on every page sample.
  const bool text_changed = toolbar_text_.Color() != text;
  set(toolbar_text_, text);
  set(toolbar_button_text_, palette ? ink : normal.text.Color());
  set(toolbar_muted_, palette ? ink : normal.chrome_muted.Color());
  set(toolbar_hover_,
      palette ? NativeColor(palette->hover) : normal.hover.Color());
  set(toolbar_pressed_,
      palette ? NativeColor(palette->pressed) : normal.pressed.Color());
  set(toolbar_field_,
      palette ? NativeColor(palette->field) : normal.chrome_pill.Color());
  set(toolbar_active_,
      palette ? NativeColor(palette->pressed) : normal.active.Color());
  page_palette_active_ = palette.has_value();
  if (text_changed)
    RefreshToolsVisuals();
}

void ChromeHeader::Render(const ShellViewModel& vm, bool native_captions) {
  window_active_ = vm.header.window_active;
  const auto field =
      page_palette_active_
          ? media::Brush(toolbar_field_)
          : context_.glass.For(
                address_host_, GlassRole::kAddress,
                context_.brushes.chrome_pill,
                vm.layout.quick ? kQuick.radius : kTokens.radius.button);
  if (address_host_.Background() != field)
    address_host_.Background(field);
  if (show_site_security_ != vm.header.show_site_security) {
    show_site_security_ = vm.header.show_site_security;
    security_button_->control.Visibility(
        show_site_security_ ? Visibility::Visible : Visibility::Collapsed);
    anchors_dirty_ = true;
  }
  if (vm.layout.quick) {
    RenderQuickBar(vm);
    return;
  }
  progress_.Render(vm.loading_progress, vm.text.right_to_left,
                   context_.brushes.high_contrast(),
                   vm.changed.Has(Dirty::kTheme));
  const auto toggle_visibility =
      (navigation_in_sidebar_ || toggle_in_toolbar_) &&
              vm.header.show_compact_toggle
          ? Visibility::Visible
          : Visibility::Collapsed;
  if (toggle_->control.Visibility() != toggle_visibility) {
    toggle_->control.Visibility(toggle_visibility);
    anchors_dirty_ = true;
  }
  const bool sidebar_hidden = toggle_in_toolbar_ &&
                              vm.layout.sidebar_visibility_overridden &&
                              !vm.layout.sidebar_visible;
  SetButtonText(*toggle_,
                sidebar_hidden ? sidebar_toggle_text_ : compact_toggle_text_);
  if (chat_visible_ != vm.agent.button) {
    chat_visible_ = vm.agent.button;
    chat_->control.Visibility(chat_visible_ ? Visibility::Visible
                                            : Visibility::Collapsed);
    anchors_dirty_ = true;
  }
  const bool show_captions =
      joined_captions_ || (vm.header.show_window_controls && !native_captions);
  if (window_controls_visible_ != show_captions) {
    window_controls_visible_ = show_captions;
    window_controls_.Visibility(
        window_controls_visible_ ? Visibility::Visible : Visibility::Collapsed);
    anchors_dirty_ = true;
  }
  if (vm.changed.HasAny(Dirty::kNav | Dirty::kWindow | Dirty::kTheme) ||
      !rendered_) {
    const auto& brushes = context_.brushes;
    const bool high_contrast = brushes.high_contrast();
    const auto& ink =
        neutral_navigation_ ? brushes.chrome_icon : toolbar_chrome_ink_;
    const auto& muted =
        neutral_navigation_ ? brushes.chrome_muted : toolbar_muted_;
    const auto render_nav = [&](NativeButton& button, bool available) {
      button.control.IsEnabled(available);
      button.control.Opacity(
          available || high_contrast
              ? 1.0
              : kTokens.address_controls.navigation_disabled_opacity);
      button.icon->SetBrush(!available && high_contrast ? muted : ink);
    };
    render_nav(*back_, vm.header.can_go_back);
    render_nav(*forward_, vm.header.can_go_forward);
    if (loading_ != vm.header.is_loading || !rendered_) {
      loading_ = vm.header.is_loading;
      SetButtonText(*reload_, loading_ ? stop_text_ : reload_text_);
    }
    if (maximized_ != vm.header.maximized || !rendered_) {
      maximized_ = vm.header.maximized;
      SetButtonText(*maximize_, maximized_ ? restore_text_ : maximize_text_);
    }
    reload_->icon->SetRole(loading_ ? IconRole::kStop : IconRole::kReload);
    maximize_->glyph.Text(winrt::hstring(
        vm.header.maximized ? glyphs::kRestore : glyphs::kMaximize));
    security_button_->icon->SetRole(
        vm.header.security == SecurityLevel::kNone     ? IconRole::kSearch
        : vm.header.security == SecurityLevel::kSecure ? IconRole::kLock
                                                       : IconRole::kInfo);
  }
  const float text_inset = single_ && !vm.header.address_text.empty()
                               ? kTokens.single_sidebar.address_input_padding
                               : 0;
  const Thickness text_margin{text_inset, 0, text_inset, 0};
  if (address_text_.Margin() != text_margin)
    address_text_.Margin(text_margin);
  if (address_value_ != vm.header.address_text) {
    address_value_ = vm.header.address_text;
    address_text_.Text(address_value_.empty()
                           ? address_placeholder_
                           : winrt::to_hstring(address_value_));
  }
  if (vm.changed.Has(Dirty::kActions) || vm.changed.Has(Dirty::kImages) ||
      vm.changed.Has(Dirty::kLayout) || !rendered_) {
    images_ = vm.images;
    struct BorrowScope {
      const ImageStore*& images;
      ~BorrowScope() { images = nullptr; }
    } scope{images_};
    ReconcileHeaderActions(vm);
  }
  const double actions_height =
      single_ && (!vm.toolbar_actions.empty() || chat_visible_) ? row_height_
                                                                : 0;
  if (actions_row_.Height() != actions_height)
    actions_row_.Height(actions_height);
  RefreshToolsVisuals();
  rendered_ = true;
}

void ChromeHeader::SetText(UiTextView text) {
  quick_open_pattern_ = NativeText(UiText::kQuickWindowOpenIn, text);
  quick_open_fallback_ = NativeText(UiText::kQuickWindowOpenInKrypton, text);
  if (quick_spaces_)
    SetButtonText(*quick_spaces_,
                  NativeText(UiText::kQuickWindowChooseSpace, text));
  const auto set = [&](NativeButton& button, UiText id) {
    SetButtonText(button, NativeText(id, text));
  };
  set(*back_, UiText::kBack);
  set(*forward_, UiText::kForward);
  set(*minimize_, UiText::kMinimize);
  set(*close_, UiText::kCloseWindow);
  compact_toggle_text_ = NativeText(UiText::kCompactMode, text);
  sidebar_toggle_text_ = NativeText(UiText::kToggleSidebar, text);
  set(*security_button_, UiText::kSecurity);
  set(*app_menu_, UiText::kAppMenu);
  set(*chat_, UiText::kAgentTitle);
  reload_text_ = NativeText(UiText::kReload, text);
  stop_text_ = NativeText(UiText::kStop, text);
  maximize_text_ = NativeText(UiText::kMaximize, text);
  restore_text_ = NativeText(UiText::kRestore, text);
  SetButtonText(*reload_, loading_ ? stop_text_ : reload_text_);
  SetButtonText(*maximize_, maximized_ ? restore_text_ : maximize_text_);
  address_placeholder_ = NativeText(UiText::kAddress, text);
  Accessible(address_, address_placeholder_);
  SetToolTip(address_, address_placeholder_);
  if (address_value_.empty())
    address_text_.Text(address_placeholder_);
}

void ChromeHeader::AppendAnchors(std::vector<Anchor>& anchors,
                                 bool visible,
                                 bool sidebar_visible) const {
  const auto add = [&](Element id, const xaml::FrameworkElement& native,
                       bool on_screen) {
    anchors.push_back(
        {AnchorKind::kElement, static_cast<std::uint64_t>(id),
         on_screen ? context_.bounds(native) : Rect{},
         on_screen && native.Visibility() == Visibility::Visible});
  };
  const bool navigation_visible =
      navigation_in_sidebar_ ? sidebar_visible : visible;
  const bool address_visible = visible && !address_hidden_for_creation_;
  add(Element::kAddress, address_host_, address_visible);
  add(Element::kSecurityChip, security_button_->control, address_visible);
  add(Element::kBack, back_->control, navigation_visible);
  for (const auto& [id, button] : page_buttons_)
    anchors.push_back(
        {AnchorKind::kAction, id.value, context_.bounds(button->control),
         address_visible && page_actions_.Visibility() == Visibility::Visible &&
             button->control.Visibility() == Visibility::Visible});
  if (quick_bar_)
    return;
  add(Element::kForward, forward_->control, navigation_visible);
  add(Element::kReload, reload_->control, navigation_visible);
  add(Element::kAppMenu, app_menu_->control, visible);
  add(Element::kCompactMode, toggle_->control,
      toggle_in_toolbar_ ? visible : sidebar_visible);
  for (const auto& [id, button] : toolbar_buttons_)
    anchors.push_back(
        {AnchorKind::kAction, id.value, context_.bounds(button->control),
         visible && button->control.Visibility() == Visibility::Visible});
}

void ChromeHeader::AppendDragExclusions(std::vector<Rect>& controls,
                                        const ShellLayout& layout) const {
  const auto add = [&](const xaml::FrameworkElement& element) {
    if (element.Visibility() == Visibility::Visible)
      controls.push_back(context_.bounds(element));
  };
  if (navigation_in_sidebar_ ? layout.sidebar_visible : layout.toolbar_visible)
    add(navigation_);
  if (single_ ? layout.sidebar_visible : layout.toolbar_visible) {
    if (quick_bar_) {
      // The quick field's gutters are empty bar space and drag the window.
      // Its centred text, site and profile buttons and page tools take input.
      add(quick_leading_);
      add(page_actions_);
      if (address_host_.Visibility() == Visibility::Visible) {
        const auto field = context_.bounds(address_host_);
        const auto pad = static_cast<float>(address_.Padding().Left);
        controls.push_back({field.x + pad, field.y,
                            std::max(0.0f, field.width - 2 * pad),
                            field.height});
      }
    } else if (!address_hidden_for_creation_) {
      add(address_host_);
    }
    if (toggle_in_toolbar_)
      add(toggle_->control);
    if (single_) {
      add(app_menu_->control);
      add(toggle_->control);
    } else if (layout.sidebar_visible) {
      add(leading_);
    }
    if (!quick_bar_)
      add(end_group_);
    add(window_controls_);
  }
  if (layout.sidebar_visible && !single_)
    add(leading_);
}

void ChromeHeader::ReconcileHeaderActions(const ShellViewModel& vm) {
  const bool extensions_in_toolbar =
      vm.layout.tabs == TabLayout::kVertical && !single_ && !vm.layout.quick;
  if (extensions_in_toolbar_ != extensions_in_toolbar) {
    extension_reorder_.reset();
    page_action_order_.clear();
    toolbar_action_order_.clear();
    const auto& old_panel = extensions_in_toolbar ? page_actions_ : toolbar_;
    auto& from = extensions_in_toolbar ? page_buttons_ : toolbar_buttons_;
    auto& to = extensions_in_toolbar ? toolbar_buttons_ : page_buttons_;
    const auto actions =
        extensions_in_toolbar ? vm.toolbar_actions : vm.page_actions;
    for (const auto& action : actions) {
      if (action.kind != ActionKind::kExtension)
        continue;
      auto node = from.extract(action.id);
      if (!node)
        continue;
      std::uint32_t position;
      const auto& button = node.mapped()->control;
      if (old_panel.Children().IndexOf(button, position))
        old_panel.Children().RemoveAt(position);
      to.insert(std::move(node));
    }
    extensions_in_toolbar_ = extensions_in_toolbar;
    anchors_dirty_ = true;
  }
  toolbar_extensions_.clear();
  ReconcileActions(vm.toolbar_actions, toolbar_, toolbar_buttons_);
  ReconcileActions(vm.page_actions, page_actions_, page_buttons_);
  for (const auto& [id, button] : page_buttons_)
    if (button->control.IsTabStop() == address_hidden_for_creation_)
      button->control.IsTabStop(!address_hidden_for_creation_);
  page_action_kinds_.clear();
  for (const auto& action : vm.page_actions)
    page_action_kinds_.push_back(action.kind);
  page_action_visibility_.resize(page_action_order_.size());
  PlaceAddressActions();
  PlaceAddress();
}

bool ChromeHeader::PlaceToolbarExtensions(float toolbar_width) {
  if (toolbar_extensions_.empty() || toolbar_width <= 0)
    return false;
  const auto& spacing = kTokens.spacing;
  const float extent = spacing.button_size + 2 * spacing.button_margin;
  float fixed = extent * static_cast<float>(toolbar_action_order_.size() -
                                            toolbar_extensions_.size());
  for (const auto& child : end_group_.Children())
    if (child != toolbar_ && child.Visibility() == Visibility::Visible)
      fixed += child.DesiredSize().Width;
  if (toggle_in_toolbar_) {
    fixed += 3 * extent;
    if (toggle_->control.Parent() == toolbar_navigation_)
      fixed += std::max(extent, toolbar_sidebar_slot_width_);
    else
      fixed += toolbar_sidebar_slot_width_;
  }
  const auto capacity = ToolbarExtensionCapacity(toolbar_width, fixed,
                                                 toolbar_extensions_.size());
  bool changed = false;
  for (std::size_t i = 0; i < toolbar_extensions_.size(); ++i) {
    const auto visibility =
        i < capacity ? Visibility::Visible : Visibility::Collapsed;
    const auto& button = toolbar_extensions_[i];
    if (button.Visibility() != visibility) {
      button.Visibility(visibility);
      changed = true;
    }
  }
  if (changed)
    CancelExtensionDrag();
  return changed;
}

void ChromeHeader::PlaceAddressActions() {
  kr::PlaceAddressActions(
      page_action_kinds_,
      AddressActionCapacity(static_cast<float>(address_host_.ActualWidth()),
                            single_),
      page_action_visibility_, single_);
  for (std::size_t i = 0; i < page_action_order_.size(); ++i) {
    const auto found = page_buttons_.find(page_action_order_[i]);
    if (found == page_buttons_.end())
      continue;
    const auto visibility = page_action_visibility_[i] ? Visibility::Visible
                                                       : Visibility::Collapsed;
    if (found->second->control.Visibility() != visibility) {
      found->second->control.Visibility(visibility);
      anchors_dirty_ = true;
    }
  }
}

void ChromeHeader::ReconcileActions(
    std::span<const ActionVm> actions,
    StackPanel panel,
    std::unordered_map<ActionId, std::unique_ptr<NativeButton>>& buttons) {
  const auto seen = ++button_generation_;
  const bool in_field = panel == page_actions_;
  auto& order = in_field ? page_action_order_ : toolbar_action_order_;
  const bool reorderable = in_field != extensions_in_toolbar_ &&
                           context_.delegate.CanMoveExtensionAction();
  if (reorderable) {
    extension_tiles_.clear();
    // Recognize a single moved action before the ordinary keyed pass. This
    // moves just that child instead of detaching every shifted sibling.
    if (order.size() == actions.size()) {
      const auto mismatch =
          std::ranges::mismatch(order, actions, std::ranges::equal_to{},
                                std::identity{}, &ActionVm::id);
      if (mismatch.in1 != order.end()) {
        const auto first =
            static_cast<std::size_t>(mismatch.in1 - order.begin());
        const auto try_move = [&](std::size_t from, std::size_t to) {
          if (from == to || from >= actions.size() || to >= actions.size() ||
              order[from] != actions[to].id ||
              !actions[to].reorderable_extension)
            return false;
          for (auto i = first; i < actions.size(); ++i) {
            const auto old = i == to                            ? from
                             : from < to && i >= from && i < to ? i + 1
                             : to < from && i > to && i <= from ? i - 1
                                                                : i;
            if (order[old] != actions[i].id)
              return false;
          }
          const auto found = buttons.find(order[from]);
          if (found == buttons.end())
            return false;
          const auto& control = found->second->control;
          CancelExtensionDrag();
          std::uint32_t position;
          if (!panel.Children().IndexOf(control, position))
            return false;
          panel.Children().RemoveAt(position);
          panel.Children().InsertAt(static_cast<std::uint32_t>(to), control);
          return true;
        };
        const auto old = std::ranges::find(order, actions[first].id);
        const auto next = std::ranges::find(actions, page_action_order_[first],
                                            &ActionVm::id);
        if (!try_move(static_cast<std::size_t>(old - order.begin()), first))
          (void)try_move(first,
                         static_cast<std::size_t>(next - actions.begin()));
      }
    }
  }
  std::uint32_t index = 0;
  for (const auto& action : actions) {
    auto& button = buttons[action.id];
    if (!button) {
      button =
          IconButton(context_.brushes, L"", winrt::to_hstring(action.label),
                     [this, id = action.id] {
                       const auto find = [id](auto& map) -> NativeButton* {
                         auto it = map.find(id);
                         return it == map.end() ? nullptr : it->second.get();
                       };
                       auto* native = find(page_buttons_);
                       if (!native)
                         native = find(toolbar_buttons_);
                       if (native)
                         context_.delegate.OnActionInvoked(
                             id, context_.bounds(native->control));
                     });
      button->control.Foreground(toolbar_ink_);
      if (action.kind == ActionKind::kZoomReset) {
        button->glyph = Label({}, kTokens.type.size_small);
        button->control.Width(std::numeric_limits<double>::quiet_NaN());
        const auto padding = kTokens.address_controls.zoom_chip_padding;
        button->control.Padding({padding, 0, padding, 0});
      } else {
        button->right_tapped = button->control.RightTapped(
            winrt::auto_revoke,
            [this, id = action.id, native = button.get()](
                auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
              context_.request_menu(MenuKind::kAction, id.value,
                                    context_.bounds(native->control));
              args.Handled(true);
            });
      }
    }
    button->seen = seen;
    const auto inset = kTokens.spacing.button_margin;
    const auto block_inset = in_field ? 0 : inset;
    const Thickness margin{inset, block_inset, inset, block_inset};
    if (button->control.Margin() != margin)
      button->control.Margin(margin);
    const bool toolbar_extension = !in_field && extensions_in_toolbar_ &&
                                   action.kind == ActionKind::kExtension;
    if (toolbar_extension)
      toolbar_extensions_.push_back(button->control);
    else if (!in_field && button->control.Visibility() != Visibility::Visible)
      button->control.Visibility(Visibility::Visible);
    std::uint32_t position;
    if (!panel.Children().IndexOf(button->control, position)) {
      panel.Children().InsertAt(index, button->control);
      anchors_dirty_ = true;
    } else if (position != index) {
      panel.Children().RemoveAt(position);
      panel.Children().InsertAt(index, button->control);
      anchors_dirty_ = true;
    }
    const auto current = ActionIcon(*button, action.id);
    xaml::UIElement icon = button->glyph;
    if (action.kind == ActionKind::kSiteTools) {
      auto [entry, created] = tools_visuals_.try_emplace(action.id);
      auto& visual = entry->second;
      if (created) {
        visual.root = Grid();
        visual.root.Width(kTokens.spacing.action_icon_size);
        visual.root.Height(kTokens.spacing.action_icon_size);
        visual.root.IsHitTestVisible(false);
        visual.normal = SourceIcon(toolbar_ink_, design::icons::kSiteTools);
        visual.boosted =
            SourceIcon(toolbar_ink_, design::icons::kSiteToolsActive);
        visual.root.Children().Append(visual.normal);
        visual.root.Children().Append(visual.boosted);
        visual.loaded = visual.root.Loaded(
            winrt::auto_revoke,
            [this](auto&&, auto&&) { RefreshToolsVisuals(); });
        visual.unloaded = visual.root.Unloaded(
            winrt::auto_revoke, [this, id = action.id](auto&&, auto&&) {
              const auto found = tools_visuals_.find(id);
              if (found != tools_visuals_.end() && found->second.indicator)
                (void)found->second.indicator->Loop(false, 0);
            });
      }
      if (created || visual.active != action.active) {
        visual.active = action.active;
        visual.normal.Visibility(action.active ? Visibility::Collapsed
                                               : Visibility::Visible);
        visual.boosted.Visibility(action.active ? Visibility::Visible
                                                : Visibility::Collapsed);
      }
      icon = visual.root;
    } else if (auto bitmap = Bitmap(action.icon)) {
      auto image = current.try_as<controls::Image>();
      if (!image) {
        // Extension icons arrive as the host's toolbar image: the 16 DIP
        // icon centred in padding. Show the whole image unscaled so the icon
        // matches the glyphs beside it.
        image = controls::Image();
        image.Width(kTokens.spacing.action_icon_size);
        image.Height(kTokens.spacing.action_icon_size);
      }
      if (image.Source() != bitmap)
        image.Source(bitmap);
      icon = image;
    } else if (action.kind == ActionKind::kZoomReset) {
      const auto value = winrt::to_hstring(action.label);
      if (button->glyph.Text() != value)
        button->glyph.Text(value);
    } else {
      const auto role =
          action.kind == ActionKind::kDictation
              ? std::optional{MenuIcon{IconRole::kMicrophone}}
          : action.kind == ActionKind::kTranslate
              ? std::optional{MenuIcon{IconRole::kLocalLanguage}}
          : action.glyph.empty()
              ? std::optional{MenuIcon{action.kind == ActionKind::kExtension
                                           ? IconRole::kPlugPuzzle
                                           : IconRole::kSettings}}
              : HostMenuGlyphRole(action.glyph);
      if (role) {
        if (!button->icon) {
          button->icon.reset(new IconView(context_.icons, role->role,
                                          kTokens.spacing.action_icon_size,
                                          toolbar_ink_));
          button->icon->SetAccentSurface(IconSurface::kToolbar);
          button->icon->ObserveEnabled(button->control);
        } else {
          button->icon->SetRole(role->role);
        }
        icon = button->icon->Root();
      } else {
        const auto value = winrt::to_hstring(action.glyph);
        if (button->glyph.Text() != value)
          button->glyph.Text(value);
      }
    }
    ShowActionIcon(*button, action, icon);
    button->control.IsEnabled(action.enabled);
    button->control.Background(
        action.kind == ActionKind::kZoomReset ? toolbar_field_
        : action.active && action.kind != ActionKind::kSiteTools &&
                action.kind != ActionKind::kTranslate
            ? toolbar_active_
            : context_.brushes.transparent);
    const auto tooltip = action.tooltip.empty() ? action.label : action.tooltip;
    const auto name = winrt::to_hstring(
        action.kind == ActionKind::kZoomReset ? tooltip : action.label);
    if (button->accessible_name != name) {
      button->accessible_name = name;
      Accessible(button->control, name);
    }
    if (button->tooltip_text != tooltip) {
      button->tooltip_text = tooltip;
      SetToolTip(button->control, winrt::to_hstring(tooltip));
    }
    if (reorderable && action.reorderable_extension) {
      button->control.AllowFocusOnInteraction(false);
      extension_tiles_.push_back({action.id, button->control});
    }
    ++index;
  }
  if (reorderable) {
    if (!extension_reorder_ && extension_tiles_.size() > 1)
      extension_reorder_ =
          std::make_unique<ExtensionReorder>(context_, panel, true);
    if (extension_reorder_)
      extension_reorder_->SetTiles(extension_tiles_);
  }
  std::erase_if(buttons, [&](auto& entry) {
    if (entry.second->seen == seen)
      return false;
    std::uint32_t position;
    if (panel.Children().IndexOf(entry.second->control, position))
      panel.Children().RemoveAt(position);
    anchors_dirty_ = true;
    action_badges_.erase(entry.first);
    tools_visuals_.erase(entry.first);
    return true;
  });
  order.clear();
  for (const auto& action : actions)
    order.push_back(action.id);
}

void ChromeHeader::RefreshToolsVisuals() {
  const auto& tokens = kTokens.boost_tools;
  const bool animate =
      window_active_ && chrome_visible_ &&
      context_.motion.Enabled(context_.brushes.high_contrast());
  for (auto& [id, visual] : tools_visuals_) {
    const bool running = visual.active && animate && visual.root.IsLoaded();
    if (running && !visual.indicator) {
      visual.indicator = std::make_unique<SpriteIcon>(Sprite::kBoostIndicator,
                                                      tokens.indicator_size);
      visual.root.Children().Append(visual.indicator->Root());
    }
    if (!visual.indicator)
      continue;
    // The animated sprite is rasterized in the bar's current text ink, which
    // follows the page color while the bar is joined to the page.
    const auto ink = toolbar_text_.Color();
    const auto color = Color::FromArgb(ink.A, ink.R, ink.G, ink.B);
    const auto root = visual.root.XamlRoot();
    visual.indicator->SetColors(
        color, color, root ? static_cast<float>(root.RasterizationScale()) : 1);
    visual.indicator->Root().Visibility(running ? Visibility::Visible
                                                : Visibility::Collapsed);
    (void)visual.indicator->Loop(running, tokens.animation_ms);
  }
}
xaml::UIElement ChromeHeader::ActionIcon(const NativeButton& button,
                                         ActionId id) const {
  const auto content = button.control.Content().try_as<xaml::UIElement>();
  const auto found = action_badges_.find(id);
  if (found == action_badges_.end() || content != found->second.root)
    return content;
  return found->second.root.Children().GetAt(0);
}

void ChromeHeader::ShowActionIcon(NativeButton& button,
                                  const ActionVm& action,
                                  const xaml::UIElement& icon) {
  auto found = action_badges_.find(action.id);
  const bool translation = action.kind == ActionKind::kTranslate;
  if (found == action_badges_.end()) {
    if (action.badge.empty()) {
      if (button.control.Content() != icon)
        button.control.Content(icon);
      return;
    }
    const auto& t = kTokens.action_badge;
    ActionBadge created;
    created.text =
        Label({}, translation ? kTokens.type.size_small : t.font_size);
    created.text.FontWeight(kBold);
    if (!translation) {
      created.text.LineHeight(t.font_size);
      created.text.LineStackingStrategy(
          xaml::LineStackingStrategy::BlockLineHeight);
    }
    created.text.TextAlignment(xaml::TextAlignment::Center);
    created.text.TextTrimming(xaml::TextTrimming::None);
    created.badge = Border();
    created.badge.MinWidth(t.min_width);
    if (!translation)
      created.badge.MaxWidth(t.max_width);
    created.badge.Padding(
        {t.padding_inline, 0, t.padding_inline, t.padding_bottom});
    SetChromeCorners(created.badge, UniformCorners(t.radius));
    created.badge.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    created.badge.VerticalAlignment(xaml::VerticalAlignment::Top);
    // The offsets are from the 16 DIP icon, centred in the icon box.
    const float inset =
        (kTokens.spacing.action_icon_size - kTokens.spacing.icon_size) / 2;
    created.badge.Margin({0, t.offset_top + inset, t.offset_end + inset, 0});
    created.badge.Child(created.text);
    created.root = Grid();
    if (translation) {
      const auto& chip = kTokens.translation;
      AddColumn(created.root, 0, xaml::GridUnitType::Auto);
      AddColumn(created.root, 0, xaml::GridUnitType::Auto);
      Grid::SetColumn(created.badge, 1);
      created.badge.MinWidth(chip.chip_min_width);
      created.badge.Height(chip.chip_height);
      created.badge.Padding({chip.chip_padding, 0, chip.chip_padding, 0});
      created.badge.Margin({chip.chip_gap, 0, 0, 0});
      created.badge.VerticalAlignment(xaml::VerticalAlignment::Center);
      created.text.VerticalAlignment(xaml::VerticalAlignment::Center);
    } else {
      created.root.Width(kTokens.spacing.action_icon_size);
      created.root.Height(kTokens.spacing.action_icon_size);
    }
    // Detach the icon from the button before the grid adopts it.
    button.control.Content(nullptr);
    created.root.Children().Append(icon);
    created.root.Children().Append(created.badge);
    button.control.Content(created.root);
    found = action_badges_.emplace(action.id, std::move(created)).first;
  }
  auto& badge = found->second;
  if (translation) {
    button.control.Width(action.badge.empty()
                             ? kTokens.spacing.button_size
                             : std::numeric_limits<double>::quiet_NaN());
    const auto padding =
        action.badge.empty() ? 0 : kTokens.spacing.button_margin;
    button.control.Padding({padding, 0, padding, 0});
  }
  if (badge.root.Children().GetAt(0) != icon)
    badge.root.Children().SetAt(0, icon);
  badge.badge.Visibility(action.badge.empty() ? Visibility::Collapsed
                                              : Visibility::Visible);
  if (action.badge.empty())
    return;
  const auto text = winrt::to_hstring(action.badge);
  if (badge.text.Text() != text)
    badge.text.Text(text);
  const auto& t = kTokens.action_badge;
  auto& brushes = context_.brushes;
  const auto background =
      brushes.high_contrast() || translation
          ? brushes.text
          : brushes.For(action.badge_color.a() ? action.badge_color
                                               : Color{t.background});
  const auto foreground =
      brushes.high_contrast() || translation
          ? brushes.overlay
          : brushes.For(action.badge_text_color.a() ? action.badge_text_color
                                                    : Color{t.foreground});
  if (badge.badge.Background() != background)
    badge.badge.Background(background);
  if (badge.text.Foreground() != foreground)
    badge.text.Foreground(foreground);
}

}  // namespace kr::win
