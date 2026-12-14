#include "sidebar_chrome.hpp"

#include <windows.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

#include "krypton/ui/design/sprites.generated.hpp"
#include "krypton/ui/platform/platform.hpp"
#include "native_appearance.hpp"
#include "sidebar_space_creation.hpp"

namespace kr::win {
using namespace controls;
using xaml::Thickness;
using xaml::Visibility;

void SidebarChrome::RenderSpaceCreation(const WorkspaceEditorVm& vm,
                                        UiTextView text,
                                        bool text_changed) {
  if (!space_creation_) {
    space_creation_ = std::make_unique<SidebarSpaceCreation>(context_);
    Grid::SetRow(space_creation_->Root(),
                 Grid::GetRow(tabs_.as<xaml::FrameworkElement>()));
    root_.Children().Append(space_creation_->Root());
  }
  if (!space_creation_visible_) {
    space_creation_visible_ = true;
    tabs_.Visibility(Visibility::Collapsed);
    workspace_->control.Visibility(Visibility::Collapsed);
    new_tab_->control.IsEnabled(false);
    create_->control.IsEnabled(false);
    if (media_)
      media_->SetPresented(false);
  }
  space_creation_->Render(vm, text, text_changed);
}

void SidebarChrome::CloseSpaceCreation() {
  if (!space_creation_visible_)
    return;
  space_creation_->Interrupt();
  space_creation_visible_ = false;
  tabs_.Visibility(Visibility::Visible);
  workspace_->control.Visibility(Visibility::Visible);
  new_tab_->control.IsEnabled(true);
  create_->control.IsEnabled(true);
  if (media_)
    media_->SetPresented(media_presented_);
}

bool SidebarChrome::SpaceCreationOwnsInput() const noexcept {
  return space_creation_visible_;
}

bool SidebarChrome::FocusSpaceCreation(std::uint32_t serial) {
  return space_creation_visible_ && space_creation_->FocusName(serial);
}

std::optional<std::uint64_t> SidebarChrome::TakeSpaceCreationCompletion() {
  return space_creation_ ? space_creation_->TakeCompletedInteraction()
                         : std::nullopt;
}

bool SidebarChrome::FocusNative(Element target) {
  const NativeButton* button = nullptr;
  switch (target) {
    case Element::kNewTab:
      button = new_tab_.get();
      break;
    case Element::kWorkspace:
      button = workspace_.get();
      break;
    case Element::kLibrary:
      button = library_.get();
      break;
    case Element::kCreate:
      button = create_.get();
      break;
    default:
      break;
  }
  return button && button->control.IsEnabled() &&
         button->control.Visibility() == Visibility::Visible &&
         button->control.Focus(xaml::FocusState::Programmatic);
}

SidebarChrome::SidebarChrome(ViewContext& context,
                             ChromeHeader& header,
                             const xaml::UIElement& tabs)
    : context_(context),
      tabs_(tabs),
      media_slot_(header.MediaSlot()),
      gesture_(context, root_) {
  root_.Background(context_.brushes.transparent);
  root_.Padding(Thickness{kTokens.spacing.sidebar_padding, 0,
                          kTokens.spacing.sidebar_padding, 0});
  for (int index = 0; index < 5; ++index)
    AddRow(root_, 0, xaml::GridUnitType::Auto);
  AddRow(root_, 1, xaml::GridUnitType::Star);
  AddRow(root_, 0, xaml::GridUnitType::Auto);  // collapsed media cards
  AddRow(root_, kTokens.spacing.toolbar_height, xaml::GridUnitType::Pixel);
  const auto append = [&](const xaml::UIElement& element, int row) {
    Grid::SetRow(element.as<xaml::FrameworkElement>(), row);
    root_.Children().Append(element);
  };
  append(header.SidebarTop(), 0);
  append(header.AddressRow(), 1);
  append(header.ActionsRow(), 2);
  workspace_glyph_ = Glyph(L"");
  workspace_glyph_.IsColorFontEnabled(false);
  workspace_glyph_.Visibility(Visibility::Collapsed);
  // The default workspace mark follows the icon pack; incognito shows an eye.
  workspace_icon_ = std::make_unique<IconView>(context_.icons, IconRole::kHome,
                                               kTokens.spacing.icon_size,
                                               context_.brushes.chrome_icon);
  Grid workspace_lead;
  workspace_lead.Children().Append(workspace_glyph_);
  workspace_lead.Children().Append(workspace_icon_->Root());
  workspace_ = RowButton(
      context_.brushes, workspace_lead, NativeText(UiText::kWorkspace),
      NativeText(UiText::kSwitchWorkspace), [this] {
        context_.request_menu(MenuKind::kWorkspaces, active_space_.value,
                              context_.bounds(workspace_->control));
      });
  const auto workspace_content = workspace_->control.Content().as<Grid>();
  AddColumn(workspace_content, 0, xaml::GridUnitType::Auto);
  dropdown_icon_ = std::make_unique<IconView>(
      context_.icons, IconRole::kChevronDown, kTokens.spacing.icon_size,
      context_.brushes.chrome_muted);
  Grid::SetColumn(dropdown_icon_->Root(), 2);
  workspace_content.Children().Append(dropdown_icon_->Root());
  workspace_->label.Foreground(context_.brushes.chrome_muted);
  workspace_->label.FontWeight(kMedium);
  workspace_->control.Content().as<Grid>().ColumnSpacing(
      kTokens.spacing.workspace_gap);
  SetChromeFontSize(workspace_->label, kTokens.type.size_workspace);
  workspace_->control.Height(kTokens.spacing.workspace_height);
  workspace_->control.Padding(
      Thickness{kTokens.spacing.tab_padding + kTokens.spacing.workspace_inset,
                0, kTokens.spacing.tab_padding, 0});
  workspace_->right_tapped = workspace_->control.RightTapped(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
        context_.request_menu(MenuKind::kSpace, active_space_.value,
                              context_.bounds(workspace_->control));
        args.Handled(true);
      });
  append(workspace_->control, 3);
  auto new_tab_icon = std::make_unique<IconView>(context_.icons, IconRole::kAdd,
                                                 kTokens.spacing.icon_size,
                                                 context_.brushes.chrome_icon);
  new_tab_ = RowButton(context_.brushes, new_tab_icon->Root(),
                       NativeText(UiText::kNewTab), NativeText(UiText::kNewTab),
                       [this] { context_.delegate.OnNewTab(); });
  new_tab_->control.Padding(Thickness{kTokens.spacing.tab_padding, 0,
                                      kTokens.spacing.new_tab_padding_end, 0});
  new_tab_->label.Foreground(context_.brushes.chrome_muted);
  new_tab_->icon.reset(new_tab_icon.release());
  // The tab list places this stable control immediately below its separator.
  append(tabs, 5);
  AddColumn(footer_, 0, xaml::GridUnitType::Auto);
  AddColumn(footer_, 1, xaml::GridUnitType::Star);
  AddColumn(footer_, 0, xaml::GridUnitType::Auto);
  // Library button: an animated sprite that opens the library; the
  // right-click menu keeps the host's library commands.
  library_ =
      IconButton(context_.brushes, L"", NativeText(UiText::kLibrary), [this] {
        DismissHoverPopups();
        context_.delegate.OnLibraryToggled();
      });
  library_sprite_ = std::make_unique<SpriteIcon>(
      Sprite::kLibrary,
      kTokens.library.button_sprite_size * kTokens.library.button_sprite_scale);
  library_->control.Content(library_sprite_->Root());
  library_->right_tapped = library_->control.RightTapped(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
        DismissHoverPopups();
        context_.request_menu(MenuKind::kLibrary, 0,
                              context_.bounds(library_->control));
        args.Handled(true);
      });
  library_entered_ = library_->control.PointerEntered(
      winrt::auto_revoke, [this](auto&&, auto&&) { context_.hover_changed(); });
  library_exited_ = library_->control.PointerExited(
      winrt::auto_revoke, [this](auto&&, auto&&) { context_.hover_changed(); });
  workspace_icons_.Orientation(Orientation::Horizontal);
  workspace_icons_.Spacing(kTokens.workspace_footer.gap);
  workspace_icons_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  workspace_icons_.VerticalAlignment(xaml::VerticalAlignment::Center);
  workspace_scroll_.HorizontalScrollBarVisibility(ScrollBarVisibility::Hidden);
  workspace_scroll_.VerticalScrollBarVisibility(ScrollBarVisibility::Disabled);
  workspace_scroll_.HorizontalScrollMode(ScrollMode::Enabled);
  workspace_scroll_.Content(workspace_icons_);
  Grid::SetColumn(workspace_scroll_, 1);
  footer_.Children().Append(workspace_scroll_);
  create_ =
      PackButton(context_.icons, context_.brushes, IconRole::kAdd,
                 NativeText(UiText::kCreate), [this] {
                   context_.request_menu(MenuKind::kCreate, 0,
                                         context_.bounds(create_->control));
                 });
  Grid::SetColumn(create_->control, 2);
  library_cell_.Children().Append(library_->control);
  footer_.Children().Append(library_cell_);
  footer_.Children().Append(create_->control);
  append(footer_, 7);
}

void SidebarChrome::RenderLibrary(const ShellViewModel& vm) {
  if (!media_ && !vm.library.media.empty()) {
    // The spacer keeps collapsed cards clear of the last tab.
    media_ = std::make_unique<MediaStack>(context_);
    media_slot_.Children().Append(media_->ToolbarButton());
    Grid::SetRow(media_->Root(), 5);
    Grid::SetRowSpan(media_->Root(), 2);
    Canvas::SetZIndex(media_->Root(), 1);
    root_.Children().Append(media_->Root());
    Grid::SetRow(media_->Spacer(), 6);
    root_.Children().Append(media_->Spacer());
    media_->SetCompact(icons_);
    media_->SetHorizontal(horizontal_library_, root_);
    media_->SetPresented(media_presented_ && !space_creation_visible_);
    media_->SetText(vm.text);
    if (downloads_)
      downloads_->SetMediaStack(*media_);
  }
  if (media_)
    media_->Render(vm);

  const bool new_downloads = !downloads_ && !vm.library.stack.empty();
  if (new_downloads) {
    downloads_ =
        std::make_unique<DownloadStack>(context_, library_->control, tabs_);
    library_cell_.Children().Append(downloads_->Badge());
    Grid::SetRow(downloads_->List(), 5);
    Grid::SetRowSpan(downloads_->List(), 2);
    Canvas::SetZIndex(downloads_->List(), 2);
    root_.Children().Append(downloads_->List());
    downloads_->SetCompact(icons_);
    downloads_->SetHorizontal(horizontal_library_, root_);
    downloads_->SetText(vm.text);
    if (media_)
      downloads_->SetMediaStack(*media_);
  }
  if (downloads_ &&
      (new_downloads ||
       vm.changed.HasAny(Dirty::kLibrary | Dirty::kImages | Dirty::kTheme |
                         Dirty::kText | Dirty::kLayout | Dirty::kWindow)))
    downloads_->Render(vm);
}

void SidebarChrome::SetMediaPresented(bool presented) {
  media_presented_ = presented;
  if (media_)
    media_->SetPresented(presented && !space_creation_visible_);
}

void SidebarChrome::RefreshHoverPopups() {
  const bool hovered = context_.pointer_over(library_->control);
  if (library_hovered_ != hovered) {
    library_hovered_ = hovered;
    if (context_.motion.Enabled(context_.brushes.high_contrast()))
      library_sprite_->PlayTo(hovered ? design::sprites::kFrames - 1 : 0,
                              context_.motion.Duration(
                                  hovered ? kTokens.library.button_hover_ms
                                          : kTokens.library.button_unhover_ms));
    else
      library_sprite_->ShowFrame(0);
  }
  if (downloads_)
    downloads_->RefreshPointerHover();
  if (media_)
    media_->RefreshPointerHover();
}

void SidebarChrome::DismissHoverPopups(const xaml::FrameworkElement& keep) {
  if (downloads_ && keep != downloads_->List())
    downloads_->DismissHover();
  if (media_ && keep != media_->Root())
    media_->DismissHover();
}

bool SidebarChrome::HasActiveHoverPopup() const noexcept {
  return (downloads_ && downloads_->HasActivePopup()) ||
         (media_ && media_->HasActivePopup());
}

void SidebarChrome::SetLibraryPlacement(bool horizontal,
                                        const controls::Grid& toolbar_slot) {
  if (horizontal_library_ == horizontal)
    return;
  if (downloads_)
    downloads_->SetHorizontal(horizontal, root_);
  if (media_)
    media_->SetHorizontal(horizontal, root_);
  const auto& old = horizontal_library_ ? toolbar_slot : footer_;
  std::uint32_t index;
  if (old.Children().IndexOf(library_cell_, index))
    old.Children().RemoveAt(index);
  (horizontal ? toolbar_slot : footer_).Children().Append(library_cell_);
  horizontal_library_ = horizontal;
}

void SidebarChrome::SetLibraryIcon(const ThemeVm& theme, float scale) {
  // Fill the button's sprite with the toolbar icon colour.
  const auto native = context_.brushes.chrome_icon.Color();
  const auto icon = Color::FromArgb(native.A, native.R, native.G, native.B);
  library_sprite_->SetColors(icon, icon, scale,
                             theme.dark && !context_.brushes.high_contrast());
  if (!context_.motion.Enabled(context_.brushes.high_contrast()))
    library_sprite_->ShowFrame(0);
}

SidebarChrome::~SidebarChrome() = default;

void SidebarChrome::SetWorkspaceSwipeEnabled(bool enabled) {
  if (workspace_swipe_enabled_ == enabled)
    return;
  workspace_swipe_enabled_ = enabled;
  gesture_.Configure(enabled);
  workspace_scroll_.HorizontalScrollMode(enabled ? ScrollMode::Disabled
                                                 : ScrollMode::Enabled);
}

void SidebarChrome::SetIncognito(bool incognito) {
  if (incognito_ == incognito)
    return;
  incognito_ = incognito;
  workspace_icon_->SetRole(incognito ? IconRole::kIncognito : IconRole::kHome);
  workspace_glyph_.Visibility(!incognito && workspace_symbol_
                                  ? Visibility::Visible
                                  : Visibility::Collapsed);
  workspace_icon_->Root().Visibility(incognito || !workspace_symbol_
                                         ? Visibility::Visible
                                         : Visibility::Collapsed);
}

void SidebarChrome::SetIconOnly(bool icons, bool narrow) {
  if (icons_ == icons && narrow_rail_ == narrow)
    return;
  icons_ = icons;
  narrow_rail_ = narrow;
  dropdown_icon_->Root().Visibility(icons ? Visibility::Collapsed
                                          : Visibility::Visible);
  if (media_)
    media_->SetCompact(icons);
  if (downloads_)
    downloads_->SetCompact(icons);
  workspace_scroll_.Visibility(icons ? Visibility::Collapsed
                                     : Visibility::Visible);
  const auto padding = icons ? kTokens.sidebar.collapsed_padding
                             : kTokens.spacing.sidebar_padding;
  root_.Padding(Thickness{padding, 0, padding, 0});
  for (const auto* row : {workspace_.get(), new_tab_.get()}) {
    row->label.Visibility(icons ? Visibility::Collapsed : Visibility::Visible);
    row->control.HorizontalContentAlignment(
        icons ? xaml::HorizontalAlignment::Center
              : xaml::HorizontalAlignment::Stretch);
    const auto content = row->control.Content().as<Grid>();
    content.ColumnSpacing(icons ? 0
                          : row == workspace_.get()
                              ? kTokens.spacing.workspace_gap
                              : kTokens.spacing.tab_icon_gap);
    content.ColumnDefinitions().GetAt(1).Width(
        {icons ? 0.0 : 1.0,
         icons ? xaml::GridUnitType::Pixel : xaml::GridUnitType::Star});
    const auto leading =
        kTokens.spacing.tab_padding +
        (row == workspace_.get() ? kTokens.spacing.workspace_inset : 0);
    const auto trailing = row == workspace_.get()
                              ? kTokens.spacing.tab_padding
                              : kTokens.spacing.new_tab_padding_end;
    row->control.Padding(icons ? UniformThickness(0)
                               : Thickness{leading, 0, trailing, 0});
  }
  workspace_->control.Height(narrow ? kTokens.sidebar.narrow_rail_tile
                             : icons
                                 ? kTokens.spacing.workspace_collapsed_height
                                 : kTokens.spacing.workspace_height);
  footer_.ColumnDefinitions().Clear();
  if (icons) {
    AddColumn(footer_, 1, xaml::GridUnitType::Star);
  } else {
    AddColumn(footer_, 0, xaml::GridUnitType::Auto);
    AddColumn(footer_, 1, xaml::GridUnitType::Star);
    AddColumn(footer_, 0, xaml::GridUnitType::Auto);
  }
  for (const auto* button : {library_.get(), create_.get()})
    button->control.HorizontalAlignment(icons
                                            ? xaml::HorizontalAlignment::Center
                                            : xaml::HorizontalAlignment::Left);
  Grid::SetColumn(create_->control, icons ? 0 : 2);
  Grid::SetRow(create_->control, icons ? 1 : 0);
  if (icons) {
    AddRow(footer_, 0, xaml::GridUnitType::Auto);
    AddRow(footer_, 0, xaml::GridUnitType::Auto);
  } else {
    footer_.RowDefinitions().Clear();
  }
  root_.RowDefinitions().GetAt(7).Height(
      {icons ? 0 : kTokens.spacing.toolbar_height,
       icons ? xaml::GridUnitType::Auto : xaml::GridUnitType::Pixel});
}

void SidebarChrome::SetText(UiTextView text) {
  switch_text_ = NativeText(UiText::kSwitchWorkspace, text);
  SetButtonText(*new_tab_, NativeText(UiText::kNewTab, text));
  SetButtonText(*library_, NativeText(UiText::kLibrary, text));
  SetButtonText(*create_, NativeText(UiText::kCreate, text));
  if (media_)
    media_->SetText(text);
  if (downloads_)
    downloads_->SetText(text);
  if (!active_space_)
    SetButtonText(*workspace_, NativeText(UiText::kWorkspace, text));
  SetToolTip(workspace_->control,
             workspace_->label.Text() + L"\n" + switch_text_);
}

void SidebarChrome::Render(std::span<const SpaceVm> spaces) {
  const auto generation = ++space_generation_;
  std::uint32_t index = 0;
  for (const auto& space : spaces) {
    auto& button = space_buttons_[space.id];
    const bool inserted = !button;
    const auto indicator = space.glyph.empty() ? winrt::hstring(L"\uE915")
                                               : winrt::to_hstring(space.glyph);
    if (!button) {
      button = IconButton(
          context_.brushes, indicator, winrt::to_hstring(space.name),
          [this, id = space.id] { context_.delegate.OnSpaceSelected(id); });
      button->control.Width(kTokens.workspace_footer.button_size);
      button->control.Height(kTokens.workspace_footer.button_size);
      button->control.Margin(UniformThickness(0));
      button->glyph.FontSize(kTokens.workspace_footer.icon_size);
      button->glyph.IsColorFontEnabled(false);
      button->right_tapped = button->control.RightTapped(
          winrt::auto_revoke,
          [this, id = space.id, native = button.get()](
              auto&&, const xaml::Input::RightTappedRoutedEventArgs& args) {
            context_.request_menu(MenuKind::kSpace, id.value,
                                  context_.bounds(native->control));
            args.Handled(true);
          });
    }
    std::uint32_t previous;
    if (workspace_icons_.Children().IndexOf(button->control, previous) &&
        previous != index) {
      workspace_icons_.Children().RemoveAt(previous);
      workspace_icons_.Children().InsertAt(index, button->control);
    }
    button->seen = generation;
    const auto name = winrt::to_hstring(space.name);
    SetButtonText(*button, name);
    if (inserted || button->glyph.Text() != indicator) {
      button->glyph.Text(indicator);
      const bool symbol = indicator.size() == 1 && indicator[0] >= 0xE000 &&
                          indicator[0] <= 0xF8FF;
      if (symbol) {
        if (!inserted)
          button->glyph.FontFamily(
              media::FontFamily(winrt::to_hstring(kTokens.type.icon_family)));
      } else {
        BindInterfaceFont(button->glyph);
      }
    }
    button->glyph.Foreground(!context_.brushes.high_contrast() &&
                                     space.icon_color.a()
                                 ? context_.brushes.For(space.icon_color)
                                 : context_.brushes.workspace_icon);
    // The active space is drawn at full strength and the others dimmed, with
    // no fill. High contrast keeps the system selection fill instead, since
    // opacity alone is not a reliable cue there.
    const bool high_contrast = context_.brushes.high_contrast();
    button->control.Background(space.active && high_contrast
                                   ? context_.brushes.active
                                   : context_.brushes.transparent);
    const double opacity =
        space.active || high_contrast
            ? 1.0
            : static_cast<double>(kTokens.workspace_footer.inactive_opacity);
    if (button->glyph.Opacity() != opacity)
      button->glyph.Opacity(opacity);
    if (inserted)
      workspace_icons_.Children().InsertAt(index, button->control);
    ++index;
  }
  std::erase_if(space_buttons_, [&](auto& entry) {
    if (entry.second->seen == generation)
      return false;
    std::uint32_t position;
    if (workspace_icons_.Children().IndexOf(entry.second->control, position))
      workspace_icons_.Children().RemoveAt(position);
    return true;
  });
  for (const auto& space : spaces) {
    if (!space.active)
      continue;
    active_space_ = space.id;
    const auto name = winrt::to_hstring(space.name);
    if (workspace_->label.Text() != name) {
      workspace_->label.Text(name);
      Accessible(workspace_->control, name);
      SetToolTip(workspace_->control, name + L"\n" + switch_text_);
    }
    // A host glyph (symbol or emoji) wins; otherwise the pack's home icon.
    const auto glyph =
        narrow_rail_ && !incognito_
            ? winrt::to_hstring(kTokens.sidebar.narrow_rail_space_glyph)
            : winrt::to_hstring(space.glyph);
    workspace_symbol_ = !glyph.empty();
    if (workspace_glyph_.Text() != glyph) {
      workspace_glyph_.Text(glyph);
      const bool symbol =
          glyph.size() == 1 && glyph[0] >= 0xE000 && glyph[0] <= 0xF8FF;
      if (symbol)
        workspace_glyph_.FontFamily(
            media::FontFamily(winrt::to_hstring(kTokens.type.icon_family)));
      else
        BindInterfaceFont(workspace_glyph_);
    }
    workspace_glyph_.Visibility(!incognito_ && workspace_symbol_
                                    ? Visibility::Visible
                                    : Visibility::Collapsed);
    workspace_icon_->Root().Visibility(incognito_ || !workspace_symbol_
                                           ? Visibility::Visible
                                           : Visibility::Collapsed);
    const auto tint = !context_.brushes.high_contrast() && space.icon_color.a()
                          ? context_.brushes.For(space.icon_color)
                          : context_.brushes.workspace_icon;
    workspace_glyph_.Foreground(tint);
    workspace_icon_->SetBrush(tint);
    return;
  }
}

void SidebarChrome::AppendLibraryAnchor(std::vector<Anchor>& anchors,
                                        bool visible) const {
  anchors.push_back({AnchorKind::kElement,
                     static_cast<std::uint64_t>(Element::kLibrary),
                     LibraryBounds(), visible});
}

Rect SidebarChrome::LibraryBounds() const {
  return context_.bounds(library_->control);
}

void SidebarChrome::AppendAnchors(std::vector<Anchor>& anchors,
                                  bool visible) const {
  anchors.push_back({AnchorKind::kElement,
                     static_cast<std::uint64_t>(Element::kNewTab),
                     context_.bounds(new_tab_->control), visible});
  AppendLibraryAnchor(anchors, visible);
  anchors.push_back({AnchorKind::kElement,
                     static_cast<std::uint64_t>(Element::kCreate),
                     context_.bounds(create_->control), visible});
  anchors.push_back({AnchorKind::kElement,
                     static_cast<std::uint64_t>(Element::kWorkspace),
                     context_.bounds(workspace_->control), visible});
}

}  // namespace kr::win
