#include "menu_presenter.hpp"

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Xaml.Interop.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <limits>
#include <utility>

#include "app_menu.hpp"
#include "icon_view.hpp"
#include "krypton/ui/platform/platform.hpp"
#include "krypton/ui/presentation/context_menu_layout.hpp"
#include "krypton/ui/presentation/menu_shortcut.hpp"
#include "menu_item_style.hpp"
#include "native_input.hpp"
#include "native_typography.hpp"
#include "page_menu_header.hpp"

namespace kr::win {
using namespace controls;
using winrt::Windows::System::VirtualKey;
using xaml::CornerRadius;
using xaml::Thickness;
using xaml::Visibility;
namespace hosting = xaml::Hosting;

namespace {
// The native element used for a row.
enum class NativeRow { kSeparator, kSubmenu, kCommand, kToggle, kRadio };

NativeRow RowFor(const MenuItem& item) {
  if (item.type == MenuItemType::kSeparator)
    return NativeRow::kSeparator;
  if ((item.type == MenuItemType::kSubmenu ||
       item.type == MenuItemType::kMore || item.type == MenuItemType::kHeader ||
       item.type == MenuItemType::kControls) &&
      item.submenu >= 0)
    return NativeRow::kSubmenu;
  if (item.type == MenuItemType::kCheck ||
      (item.type == MenuItemType::kCommand && item.checked))
    return NativeRow::kToggle;
  if (item.type == MenuItemType::kRadio)
    return NativeRow::kRadio;
  return NativeRow::kCommand;
}

bool SameItem(const MenuItem& previous, const MenuItem& next) {
  if (previous.type == MenuItemType::kMore || next.type == MenuItemType::kMore)
    return previous.type == next.type;
  if (RowFor(previous) != RowFor(next))
    return false;
  // A menu refresh can renumber transport commands. Source command
  // ids identify the surviving native row, while its handler uses the newest
  // transport id. Separators have no command and are matched in order.
  if (RowFor(next) == NativeRow::kSeparator)
    return true;
  if (previous.metadata && next.metadata)
    return previous.metadata->source_type == next.metadata->source_type &&
           previous.metadata->source_command_id ==
               next.metadata->source_command_id &&
           previous.metadata->element_identifier ==
               next.metadata->element_identifier;
  return !previous.metadata && !next.metadata &&
         previous.command_id == next.command_id;
}

struct RowRoleIcon {
  std::optional<MenuIcon> role;
  PathIcon icon{nullptr};
  media::SolidColorBrush glyph_ink{nullptr};

  void Update(IconSet& icons, std::optional<MenuIcon> next) {
    if (role == next)
      return;
    role = next;
    icon = nullptr;
    if (role) {
      try {
        icon = MakeMenuPathIcon(icons, *role);
      } catch (const winrt::hresult_error&) {
        // The host glyph or the reserved slot can still be displayed.
      }
    }
  }
};

template <typename Item>
void SetIcon(IconSet& icons,
             const Brushes& brushes,
             const Item& native,
             const MenuItem& item,
             const media::ImageSource& bitmap,
             RowRoleIcon& mapped,
             bool reserve_icon) {
  const auto current = native.Icon();
  if (bitmap) {
    if (const auto icon = current.template try_as<ImageIcon>()) {
      if (icon.Source() != bitmap)
        icon.Source(bitmap);
    } else {
      ImageIcon replacement;
      replacement.Source(bitmap);
      native.Icon(replacement);
    }
    return;
  }
  mapped.Update(icons, item.role_icon);
  if (mapped.icon) {
    icons.SetPathEnabled(mapped.icon, item.enabled);
    if (current != mapped.icon)
      native.Icon(mapped.icon);
    return;
  }
  if (!item.glyph.empty()) {
    const auto glyph = winrt::to_hstring(item.glyph);
    // A symbol comes from the icon font. Other glyphs, such as a Space's
    // emoji, use the text font.
    const bool symbol =
        glyph.size() == 1 && glyph[0] >= 0xE000 && glyph[0] <= 0xF8FF;
    const auto family = winrt::to_hstring(symbol ? kTokens.type.icon_family
                                                 : kTokens.type.family);
    auto icon = current.template try_as<FontIcon>();
    if (!icon)
      icon = FontIcon();
    if (!icon.FontFamily() || icon.FontFamily().Source() != family)
      icon.FontFamily(media::FontFamily(family));
    if (icon.Glyph() != glyph)
      icon.Glyph(glyph);
    auto ink = item.enabled ? brushes.text : brushes.muted;
    if (item.glyph_color && item.enabled && !brushes.high_contrast()) {
      const auto color = NativeColor(*item.glyph_color);
      if (!mapped.glyph_ink)
        mapped.glyph_ink = media::SolidColorBrush(color);
      else if (mapped.glyph_ink.Color() != color)
        mapped.glyph_ink.Color(color);
      ink = mapped.glyph_ink;
    }
    if (icon.Foreground() != ink)
      icon.Foreground(ink);
    if (current != icon)
      native.Icon(icon);
  } else if (reserve_icon) {
    if (const auto placeholder = current.template try_as<PathIcon>()) {
      if (placeholder.Data())
        placeholder.Data(nullptr);
    } else {
      PathIcon blank;
      blank.Width(kTokens.app_menu.icon_size);
      blank.Height(kTokens.app_menu.icon_size);
      blank.IsHitTestVisible(false);
      native.Icon(blank);
    }
  } else if (current) {
    native.Icon(nullptr);
  }
}

// Lends a reply's images to the rows only while they are built.
struct MenuImagesScope {
  const ImageStore*& images;
  ~MenuImagesScope() { images = nullptr; }
};

}  // namespace

MenuFlyoutPresenter FindMenuPresenter(const xaml::DependencyObject& root,
                                      unsigned depth) {
  if (!root || depth > 32)
    return nullptr;
  if (const auto presenter = root.try_as<MenuFlyoutPresenter>())
    return presenter;
  const auto count = media::VisualTreeHelper::GetChildrenCount(root);
  for (int index = 0; index < count; ++index) {
    if (const auto presenter = FindMenuPresenter(
            media::VisualTreeHelper::GetChild(root, index), depth + 1))
      return presenter;
  }
  return nullptr;
}

namespace {
ContentPresenter FindPageCommandHost(const xaml::DependencyObject& root,
                                     unsigned depth = 0) {
  if (depth > 4)
    return nullptr;
  if (const auto slot = root.try_as<ContentPresenter>();
      slot && slot.Name() == L"PageCommandHost")
    return slot;
  const auto count = media::VisualTreeHelper::GetChildrenCount(root);
  for (int i = 0; i < count; ++i)
    if (const auto found = FindPageCommandHost(
            media::VisualTreeHelper::GetChild(root, i), depth + 1))
      return found;
  return nullptr;
}
}  // namespace
struct MenuPresenter::NativeItem {
  MenuItem item;
  RowRoleIcon mapped_icon;
  bool reserve_icon = false;
  MenuFlyoutItemBase element{nullptr};
  std::vector<std::unique_ptr<NativeItem>> children;
  xaml::UIElement::ProcessKeyboardAccelerators_revoker key;
  MenuFlyoutItem::Click_revoker click;
};

MenuPresenter::MenuPresenter(HWND parent, ViewContext& context, Task on_closed)
    : context_(context), parent_(parent), on_closed_(std::move(on_closed)) {}

bool MenuPresenter::IsOpen() const noexcept {
  return menu_open_ || (app_menu_ && app_menu_->IsOpen());
}
bool MenuPresenter::IsExtensionDragging() const noexcept {
  return app_menu_ && app_menu_->IsExtensionDragging();
}

void MenuPresenter::CancelExtensionDrag() noexcept {
  if (app_menu_)
    app_menu_->CancelExtensionDrag();
}

bool MenuPresenter::OwnsInput() const noexcept {
  return menu_open_ || (app_menu_ && app_menu_->OwnsInput());
}

std::optional<std::uint64_t> MenuPresenter::ContextMenuGeneration() const {
  switch (kind_) {
    case MenuKind::kTab:
    case MenuKind::kSidebar:
    case MenuKind::kSidebarLayout:
    case MenuKind::kSpace:
    case MenuKind::kPage:
    case MenuKind::kSiteData:
    case MenuKind::kAction:
    case MenuKind::kDownload:
    case MenuKind::kLibraryItem:
      if ((menu_open_ && menu_opened_for_input_) ||
          (app_menu_ && app_menu_->HasOpened()))
        return menu_generation_;
      break;
    default:
      break;
  }
  return std::nullopt;
}

void MenuPresenter::DismissContextMenu(std::uint64_t generation) {
  if (ContextMenuGeneration() != generation)
    return;
  if (menu_open_)
    menu_.Hide();
  else if (app_menu_)
    app_menu_->Close();
}

void MenuPresenter::RefreshImages(const ImageStore* images) {
  if (app_menu_ && app_menu_->IsOpen())
    app_menu_->RefreshImages(images);
  if (menu_open_) {
    images_ = images;
    const MenuImagesScope scope{images_};
    RefreshNativeImages(menu_rows_);
  }
}

void MenuPresenter::RefreshNativeImages(
    const std::vector<std::unique_ptr<NativeItem>>& rows) {
  for (const auto& row : rows) {
    const auto& item = row->item;
    if (item.icon) {
      const auto bitmap = Bitmap(item.icon);
      if (const auto submenu = row->element.try_as<MenuFlyoutSubItem>())
        SetIcon(context_.icons, context_.brushes, submenu, item, bitmap,
                row->mapped_icon, row->reserve_icon);
      else if (const auto command = row->element.try_as<MenuFlyoutItem>())
        SetIcon(context_.icons, context_.brushes, command, item, bitmap,
                row->mapped_icon, row->reserve_icon);
    }
    if (!row->children.empty())
      RefreshNativeImages(row->children);
  }
}
bool MenuPresenter::Contains(Point point) const noexcept try {
  if (app_menu_ && app_menu_->IsOpen())
    return app_menu_->Contains(point);
  if (!menu_open_ || !menu_owner_ || !menu_owner_.XamlRoot())
    return false;
  for (const auto& popup : media::VisualTreeHelper::GetOpenPopupsForXamlRoot(
           menu_owner_.XamlRoot())) {
    const auto child = FindMenuPresenter(popup.Child());
    if (!child)
      continue;
    if (context_.bounds(child).Contains(point))
      return true;
  }
  return false;
} catch (...) {
  // A popup can be tearing down while the host routes the next input message.
  return false;
}

void MenuPresenter::SetText(UiTextView text) {
  for (std::size_t index = 0; index < kPageMenuLabels.size(); ++index)
    page_labels_[index] = NativeText(kPageMenuLabels[index], text);
  more_text_ = text[UiText::kMenuShowMoreOptions];
  back_text_ = NativeText(UiText::kBack, text);
  zoom_text_ = NativeText(UiText::kAppMenuZoom, text);
  if (app_menu_)
    app_menu_->SetText(back_text_, zoom_text_);
}

MenuPresenter::~MenuPresenter() {
  Close(false);
}

void MenuPresenter::Close(bool release) noexcept {
  pending_expand_.reset();
  if (release && menu_open_ && menu_ && native_flyout_open_) {
    if (menu_closing_)
      return;
    menu_closing_ = true;
    menu_opened_for_input_ = false;
    try {
      // Keep native input ownership until this flyout's Closed event.
      menu_.Hide();
      return;
    } catch (...) {
      platform::WriteDefaultLog(LogLevel::kWarning,
                                "Context menu could not close");
    }
  }
  menu_closing_ = false;
  const auto generation = ++menu_generation_;
  const auto request = menu_request_;
  ClearGlassMenus();
  if (app_menu_)
    app_menu_->Close(release);
  const bool notify = std::exchange(menu_open_, false);
  menu_opened_for_input_ = false;
  native_flyout_open_ = false;
  menu_expanded_ = false;
  menu_tree_.menus.clear();
  menu_images_ = nullptr;
  menu_opened_.revoke();
  menu_closed_.revoke();
  page_menu_key_.revoke();
  page_navigation_.reset();
  try {
    if (menu_)
      menu_.Hide();
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Context menu could not close");
  }
  if (notify)
    try {
      context_.delegate.OnMenuClosed(request);
      if (release && generation == menu_generation_ && request == menu_request_)
        on_closed_();
    } catch (...) {
      platform::WriteDefaultLog(LogLevel::kWarning,
                                "Context menu closure could not be reported");
    }
}

void MenuPresenter::Update(Rect viewport,
                           float scale,
                           xaml::ElementTheme theme,
                           xaml::FlowDirection direction) {
  if (app_menu_ && app_menu_->IsOpen())
    app_menu_->Update(viewport, scale, theme, direction);
  if (menu_ && menu_open_) {
    menu_.MenuFlyoutPresenterStyle(
        PresenterStyle(theme, page_header_ != nullptr));
    menu_.SystemBackdrop(material_.For(context_.brushes.menu_backdrop_enabled(),
                                       context_.brushes.menu_material(),
                                       context_.brushes.dark()));
    RefreshGlassMenus();
  }
}

void MenuPresenter::ClearGlassMenus() noexcept {
  menu_glass_layout_.revoke();
  try {
    page_menu_key_.revoke();
    if (page_host_)
      page_host_.Content(nullptr);
    page_host_ = nullptr;
    for (const auto& presenter : glass_menus_)
      context_.glass.Place(presenter, {});
  } catch (...) {
  }
  glass_menus_.clear();
  seen_glass_menus_.clear();
}

void MenuPresenter::RefreshGlassMenus() noexcept {
  if (!menu_open_ || refreshing_glass_ || !menu_owner_ ||
      !menu_owner_.XamlRoot())
    return;
  refreshing_glass_ = true;
  struct Reset {
    bool& value;
    ~Reset() { value = false; }
  } reset{refreshing_glass_};
  try {
    seen_glass_menus_.clear();
    for (const auto& popup : media::VisualTreeHelper::GetOpenPopupsForXamlRoot(
             menu_owner_.XamlRoot())) {
      const auto presenter = FindMenuPresenter(popup.Child());
      if (!presenter)
        continue;
      if (page_header_ && !page_host_)
        AttachPageHeader(presenter);
      seen_glass_menus_.push_back(presenter);
      if (std::ranges::find(glass_menus_, presenter) == glass_menus_.end())
        glass_menus_.push_back(presenter);
      if (presenter.ActualWidth() <= 0 || presenter.ActualHeight() <= 0)
        continue;
      const auto rect = presenter.TransformToVisual(nullptr).TransformBounds(
          {0, 0, static_cast<float>(presenter.ActualWidth()),
           static_cast<float>(presenter.ActualHeight())});
      const auto brush = context_.glass.For(
          presenter, GlassRole::kMenu, context_.brushes.menu_background,
          static_cast<float>(presenter.CornerRadius().TopLeft));
      if (presenter.Background() != brush)
        presenter.Background(brush);
      context_.glass.Place(presenter,
                           {rect.X + owner_bounds_.x, rect.Y + owner_bounds_.y,
                            rect.Width, rect.Height});
    }
    std::erase_if(glass_menus_, [this](const auto& presenter) {
      if (std::ranges::find(seen_glass_menus_, presenter) !=
          seen_glass_menus_.end())
        return false;
      context_.glass.Place(presenter, {});
      return true;
    });
  } catch (...) {
    // Keep the native backdrop when the popup cannot map to client space.
  }
}
void MenuPresenter::Reanchor(Rect anchor) {
  if (kind_ == MenuKind::kApp && app_menu_ && app_menu_->IsOpen())
    app_menu_->Reanchor(anchor);
}
void MenuPresenter::Raise() noexcept {
  if (app_menu_ && app_menu_->IsOpen())
    app_menu_->Raise();
}

void MenuPresenter::Show(std::uint32_t request,
                         const MenuTree& tree,
                         Rect anchor,
                         const ImageStore& images,
                         MenuKind kind,
                         const ShellLayout& layout,
                         const Grid& sidebar,
                         const Grid& toolbar,
                         Rect viewport,
                         float scale) {
  if (tree.panel) {
    if (!app_menu_ || !app_menu_->IsOpen() || app_menu_->Request() != request)
      Close(false);
    if (!app_menu_)
      app_menu_ = std::make_unique<AppMenuPresenter>(parent_, context_,
                                                     [this] { on_closed_(); });
    app_menu_->SetText(back_text_, zoom_text_);
    const bool on_toolbar = layout.toolbar_visible &&
                            (!layout.sidebar_visible ||
                             !layout.sidebar.Contains({anchor.x, anchor.y}));
    const auto& owner = on_toolbar ? toolbar : sidebar;
    kind_ = kind;
    app_menu_->SetShortcutSymbols(shortcut_symbols_);
    app_menu_->Show(request, tree, anchor, images, viewport, scale,
                    owner.RequestedTheme(), owner.FlowDirection(),
                    kind == MenuKind::kSecurity, kind == MenuKind::kAction,
                    kind == MenuKind::kApp);
    return;
  }
  if (menu_open_ && menu_ && menu_request_ == request) {
    // Hosts republish an open request when source rows change, as the page
    // menu does once the link to its selected text is ready. Closing here
    // would end the request, so keep the open flyout and its position.
    kind_ = kind;
    RefreshMenu(request, tree, images);
    return;
  }
  Close(false);
  menu_request_ = request;
  kind_ = kind;
  ShowMenu(request, tree, anchor, images, kind, layout, sidebar, toolbar);
}

void MenuPresenter::SetAppearance(Flags<AppearanceFlag> flags) {
  shortcut_symbols_ = flags.Has(AppearanceFlag::kShortcutSymbols);
  context_.menu_density = MenuDensityOf(flags);
}

void MenuPresenter::InstallStyle(const xaml::FrameworkElement& root) {
  root.Resources().Insert(
      winrt::box_value(winrt::xaml_typename<MenuFlyoutPresenter>()),
      PresenterStyle(context_.brushes.element_theme()));
}

xaml::Style MenuPresenter::PresenterStyle(xaml::ElementTheme theme,
                                          bool page_header) {
  const bool show_shadows = context_.brushes.show_shadows();
  auto& styles = page_header ? page_presenter_styles_ : presenter_styles_;
  auto& style = styles[show_shadows][static_cast<std::size_t>(theme)];
  if (!style) {
    style = xaml::Style(winrt::xaml_typename<MenuFlyoutPresenter>());
    const auto setters = style.Setters();
    setters.Append(
        xaml::Setter(MenuFlyoutPresenter::IsDefaultShadowEnabledProperty(),
                     winrt::box_value(show_shadows)));
    setters.Append(
        xaml::Setter(xaml::FrameworkElement::RequestedThemeProperty(),
                     winrt::box_value(theme)));
    setters.Append(
        xaml::Setter(Control::ForegroundProperty(), context_.brushes.text));
    setters.Append(xaml::Setter(Control::BackgroundProperty(),
                                context_.brushes.menu_background));
    setters.Append(xaml::Setter(Control::BorderBrushProperty(),
                                context_.brushes.menu_border));
    setters.Append(xaml::Setter(
        Control::BorderThicknessProperty(),
        winrt::box_value(
            Thickness{kTokens.menu.border_width, kTokens.menu.border_width,
                      kTokens.menu.border_width, kTokens.menu.border_width})));
    setters.Append(
        xaml::Setter(Control::CornerRadiusProperty(),
                     winrt::box_value(UniformCorners(kTokens.menu.radius))));
    setters.Append(xaml::Setter(
        Control::PaddingProperty(),
        winrt::box_value(Thickness{kTokens.menu.padding, kTokens.menu.padding,
                                   kTokens.menu.padding,
                                   kTokens.menu.padding})));
    if (page_header) {
      if (!page_template_) {
        page_template_ = xaml::Markup::XamlReader::Load(
                             LR"(
          <ControlTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
              xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
              TargetType="MenuFlyoutPresenter">
            <Grid Background="{TemplateBinding Background}"
                CornerRadius="{TemplateBinding CornerRadius}">
              <Grid Margin="{TemplateBinding Padding}">
                <Grid.RowDefinitions><RowDefinition Height="Auto"/>
                  <RowDefinition Height="*"/></Grid.RowDefinitions>
                <ContentPresenter x:Name="PageCommandHost"/>
                <ScrollViewer x:Name="MenuFlyoutPresenterScrollViewer"
                    Grid.Row="1" HorizontalScrollMode="Disabled"
                    HorizontalScrollBarVisibility="Disabled"
                    VerticalScrollBarVisibility="Auto"
                    AutomationProperties.AccessibilityView="Raw">
                  <ItemsPresenter/>
                </ScrollViewer>
              </Grid>
              <Border x:Name="MenuFlyoutPresenterBorder"
                  BorderBrush="{TemplateBinding BorderBrush}"
                  BorderThickness="{TemplateBinding BorderThickness}"
                  CornerRadius="{TemplateBinding CornerRadius}" IsHitTestVisible="False"/>
            </Grid>
          </ControlTemplate>)")
                             .as<controls::ControlTemplate>();
      }
      setters.Append(xaml::Setter(Control::TemplateProperty(), page_template_));
      setters.Append(
          xaml::Setter(xaml::FrameworkElement::MaxWidthProperty(),
                       winrt::box_value(kTokens.context_menu.command_max_width +
                                        2 * kTokens.menu.padding)));
    }
  }
  // Implicit styling also reaches native submenu presenters, as in the
  // recreation's application resource dictionary.
  return style;
}

void MenuPresenter::ShowMenu(std::uint32_t request_id,
                             const MenuTree& tree,
                             Rect anchor,
                             const ImageStore& images,
                             MenuKind kind,
                             const ShellLayout& layout,
                             const Grid& sidebar,
                             const Grid& toolbar) {
  const bool on_toolbar = layout.toolbar_visible &&
                          (!layout.sidebar_visible ||
                           !layout.sidebar.Contains({anchor.x, anchor.y}));
  owner_bounds_ = on_toolbar ? layout.toolbar : layout.sidebar;
  menu_position_ = {anchor.x - owner_bounds_.x,
                    anchor.y + anchor.height - owner_bounds_.y};
  kind_ = kind;
  pending_expand_.reset();
  menu_expanded_ = tree.full_context_menu;
  OpenFlyout(request_id, on_toolbar ? toolbar : sidebar, tree, images, false);
}

void MenuPresenter::OpenFlyout(std::uint32_t request_id,
                               const xaml::FrameworkElement& owner,
                               const MenuTree& tree,
                               const ImageStore& images,
                               bool keyboard) {
  menu_closed_.revoke();
  menu_opened_.revoke();
  page_menu_key_.revoke();
  page_navigation_.reset();
  if (menu_ && native_flyout_open_)
    menu_.Hide();
  native_flyout_open_ = false;
  menu_rows_.clear();
  page_header_.reset();
  menu_density_ = context_.menu_density;
  menu_ = MenuFlyout();
  // Keep the old native input window from outliving a menu handoff. The
  // separate windowed popup must finish closing before focus can return.
  menu_.AreOpenCloseAnimationsEnabled(false);
  // Constrained Flyout popups can suppress native system backdrop rendering.
  menu_.ShouldConstrainToRootBounds(false);
  menu_.SystemBackdrop(material_.For(context_.brushes.menu_backdrop_enabled(),
                                     context_.brushes.menu_material(),
                                     context_.brushes.dark()));
  menu_owner_ = owner;
  // A new generation also retires the previous flyout's page header cells.
  const auto generation = ++menu_generation_;
  if (kind_ == MenuKind::kPage)
    UpdatePageHeader(tree);
  menu_.MenuFlyoutPresenterStyle(
      PresenterStyle(owner.RequestedTheme(), page_header_ != nullptr));
  images_ = &images;
  {
    const MenuImagesScope scope{images_};
    if (!tree.menus.empty())
      UpdateMenu(tree, 0, menu_.Items(), menu_rows_, request_id,
                 menu_expanded_);
  }
  KeepExpandableTree(tree, images);
  menu_open_ = true;
  native_flyout_open_ = true;
  menu_glass_layout_ = menu_owner_.LayoutUpdated(
      winrt::auto_revoke, [this](auto&&, auto&&) { RefreshGlassMenus(); });
  menu_opened_ = menu_.Opened(winrt::auto_revoke, [this, generation, keyboard](
                                                      auto&&, auto&&) {
    if (generation != menu_generation_)
      return;
    menu_opened_for_input_ = true;
    RefreshGlassMenus();
    if (!keyboard || !menu_owner_ || !menu_owner_.XamlRoot())
      return;
    // A keyboard expansion continues on the first full row.
    const auto focused =
        xaml::Input::FocusManager::GetFocusedElement(menu_owner_.XamlRoot());
    for (const auto& row : menu_rows_)
      if (row->element == focused)
        return;
    for (const auto& row : menu_rows_) {
      const auto control = row->element.try_as<Control>();
      if (control && control.IsEnabled() &&
          control.Visibility() == Visibility::Visible &&
          control.Focus(xaml::FocusState::Keyboard))
        break;
    }
  });
  menu_closed_ = menu_.Closed(
      winrt::auto_revoke, [this, request_id, generation](auto&&, auto&&) {
        if (generation != menu_generation_ || request_id != menu_request_)
          return;
        native_flyout_open_ = false;
        if (pending_expand_ && pending_expand_->request == request_id &&
            pending_expand_->generation == generation) {
          // Keep the request, its input ownership and focus loan; the full menu
          // opens on the next turn, once this popup has finished unloading.
          menu_opened_for_input_ = false;
          ClearGlassMenus();
          QueueExpand();
          return;
        }
        FinishClosed(request_id, generation);
      });
  xaml::Controls::Primitives::FlyoutShowOptions options;
  options.Position(winrt::box_value(menu_position_)
                       .as<foundation::IReference<foundation::Point>>());
  ShowChromeFlyout(menu_, owner, options);
}

std::unique_ptr<MenuPresenter::NativeItem> MenuPresenter::CreateItem(
    const MenuItem& item,
    std::uint32_t request_id) {
  auto row = std::make_unique<NativeItem>();
  row->item = item;
  const auto kind = RowFor(item);
  if (kind == NativeRow::kSeparator) {
    MenuFlyoutSeparator separator;
    SetMenuSeparatorResources(separator, menu_density_);
    row->element = separator;
    return row;
  }
  Control control{nullptr};
  if (kind == NativeRow::kSubmenu) {
    MenuFlyoutSubItem submenu;
    row->element = submenu;
    control = submenu;
  } else {
    MenuFlyoutItem native{nullptr};
    if (kind == NativeRow::kToggle)
      native = ToggleMenuFlyoutItem();
    else if (kind == NativeRow::kRadio)
      native = RadioMenuFlyoutItem();
    else
      native = MenuFlyoutItem();
    row->element = native;
    control = native;
    row->click = native.Click(
        winrt::auto_revoke,
        [this, state = row.get(), request_id](const auto& sender, auto&&) {
          if (!menu_open_ || menu_request_ != request_id)
            return;
          if (state->item.type == MenuItemType::kMore) {
            // MenuFlyoutItem::Invoke closes the flyout after this handler.
            RequestExpand(request_id, sender);
            return;
          }
          const auto command = state->item.command_id;
          const bool keep = state->item.keep_open;
          context_.delegate.OnMenuCommand(request_id, command);
          if (!keep && menu_open_ && menu_request_ == request_id)
            Close();
        });
  }
  StyleItem(control, kind == NativeRow::kSubmenu);
  row->key = control.ProcessKeyboardAccelerators(
      winrt::auto_revoke,
      [this](auto&&,
             const xaml::Input::ProcessKeyboardAcceleratorEventArgs& args) {
        if (!args.Handled() && context_.input.ForwardUnhandledKey(
                                   static_cast<std::uint32_t>(args.Key())))
          args.Handled(true);
      });
  return row;
}

void MenuPresenter::RefreshMenu(std::uint32_t request_id,
                                const MenuTree& tree,
                                const ImageStore& images) {
  images_ = &images;
  const MenuImagesScope scope{images_};
  if (page_header_)
    UpdatePageHeader(tree);
  menu_expanded_ = menu_expanded_ || tree.full_context_menu;
  UpdateMenu(tree, 0, menu_.Items(), menu_rows_, request_id, menu_expanded_);
  KeepExpandableTree(tree, images);
}

void MenuPresenter::KeepExpandableTree(const MenuTree& tree,
                                       const ImageStore& images) {
  const bool compact =
      !menu_expanded_ && std::ranges::any_of(menu_rows_, [](const auto& row) {
        return row->item.type == MenuItemType::kMore;
      });
  if (!compact) {
    menu_tree_.menus.clear();
    menu_images_ = nullptr;
  } else if (&tree != &menu_tree_) {
    menu_tree_ = tree;
    menu_images_ = &images;
  }
}

void MenuPresenter::RequestExpand(std::uint32_t request_id,
                                  const IInspectable& sender) noexcept {
  if (menu_closing_ || pending_expand_ || menu_expanded_ ||
      !native_flyout_open_ || menu_tree_.menus.empty() || !menu_images_)
    return;
  bool keyboard = false;
  try {
    if (const auto control = sender.try_as<Control>())
      keyboard = control.FocusState() == xaml::FocusState::Keyboard;
  } catch (const winrt::hresult_error&) {
  }
  pending_expand_ = PendingExpand{request_id, menu_generation_, keyboard};
  // Nothing is on screen until the reopen; outside input is not a dismissal.
  menu_opened_for_input_ = false;
}

void MenuPresenter::QueueExpand() noexcept {
  const auto expand = *pending_expand_;
  bool queued = false;
  try {
    // Read after the compact popup has settled its own focus.
    const auto interaction = context_.input_generation();
    const auto queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::
        GetForCurrentThread();
    queued =
        queue &&
        queue.TryEnqueue(
            winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Normal,
            [this, weak = std::weak_ptr<int>(lifetime_), expand, interaction] {
              if (!weak.expired())
                Expand(expand.request, expand.generation, interaction);
            });
  } catch (...) {
  }
  if (!queued) {
    pending_expand_.reset();
    try {
      FinishClosed(expand.request, expand.generation);
    } catch (...) {
      platform::WriteDefaultLog(LogLevel::kWarning,
                                "Context menu closure could not be reported");
    }
  }
}

void MenuPresenter::Expand(std::uint32_t request_id,
                           std::uint64_t generation,
                           std::uint64_t interaction) noexcept {
  // A Close or a newer menu already ended this request.
  if (!pending_expand_ || pending_expand_->request != request_id ||
      pending_expand_->generation != generation)
    return;
  const bool keyboard = pending_expand_->keyboard;
  pending_expand_.reset();
  try {
    const bool current =
        menu_open_ && !native_flyout_open_ && menu_request_ == request_id &&
        menu_generation_ == generation && menu_owner_ &&
        menu_owner_.IsLoaded() && !menu_tree_.menus.empty() && menu_images_ &&
        context_.input.Owns(GetForegroundWindow()) && !GetCapture() &&
        context_.input_generation() == interaction;
    if (current) {
      menu_expanded_ = true;
      const auto owner = menu_owner_;
      OpenFlyout(request_id, owner, menu_tree_, *menu_images_, keyboard);
      return;
    }
  } catch (const winrt::hresult_error&) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Full context menu could not open");
  }
  if (menu_open_ && menu_request_ == request_id && !native_flyout_open_) {
    try {
      FinishClosed(request_id, menu_generation_);
    } catch (...) {
      platform::WriteDefaultLog(LogLevel::kWarning,
                                "Context menu closure could not be reported");
    }
  }
}

void MenuPresenter::FinishClosed(std::uint32_t request_id,
                                 std::uint64_t generation) {
  menu_open_ = false;
  menu_closing_ = false;
  menu_opened_for_input_ = false;
  native_flyout_open_ = false;
  menu_expanded_ = false;
  menu_tree_.menus.clear();
  menu_images_ = nullptr;
  ClearGlassMenus();
  const auto navigation = std::exchange(page_navigation_, std::nullopt);
  if (navigation && navigation->generation == generation &&
      navigation->request == request_id &&
      context_.input.Owns(GetForegroundWindow()) && !GetCapture())
    context_.delegate.OnPageMenuNavigation(request_id, navigation->command);
  context_.delegate.OnMenuClosed(request_id);
  if (generation == menu_generation_ && request_id == menu_request_)
    on_closed_();
}

void MenuPresenter::UpdatePageHeader(const MenuTree& tree) {
  if (!page_header_) {
    const auto request = menu_request_;
    const auto generation = menu_generation_;
    page_header_ = std::make_unique<PageMenuHeader>(
        context_,
        [this, request, generation](auto host_command, auto navigation) {
          if (request == menu_request_ && generation == menu_generation_)
            InvokePageCell(host_command, navigation);
        });
  }
  page_header_->Update(PageMenuCommands(tree), page_labels_, shortcut_symbols_);
}

void MenuPresenter::AttachPageHeader(const MenuFlyoutPresenter& presenter) {
  if (presenter.Template() != page_template_)
    return;
  presenter.ApplyTemplate();
  const auto slot = FindPageCommandHost(presenter);
  if (!slot)
    return;
  slot.Content(page_header_->Root());
  page_host_ = slot;
  const auto weak = winrt::make_weak(presenter);
  page_menu_key_ = presenter.PreviewKeyDown(
      winrt::auto_revoke,
      [this, weak](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
        const auto owner = weak.get();
        if (!owner || !menu_open_ || !page_header_ || args.Handled())
          return;
        const auto focused =
            xaml::Input::FocusManager::GetFocusedElement(owner.XamlRoot())
                .try_as<xaml::DependencyObject>();
        const bool in_header = page_header_->Owns(focused);
        const bool tab = args.Key() == VirtualKey::Tab;
        const bool forward = GetKeyState(VK_SHIFT) >= 0;
        if (tab && in_header && page_header_->Traverse(focused, forward)) {
          args.Handled(true);
          return;
        }
        if (in_header && (args.Key() == VirtualKey::Down || (tab && forward))) {
          for (const auto& item : owner.Items()) {
            if (const auto control = item.try_as<Control>();
                control && control.IsEnabled() &&
                control.Focus(xaml::FocusState::Keyboard)) {
              args.Handled(true);
              break;
            }
          }
        } else if (!in_header &&
                   (args.Key() == VirtualKey::Up || (tab && !forward))) {
          for (const auto& item : owner.Items()) {
            const auto control = item.try_as<Control>();
            if (!control || !control.IsEnabled() ||
                control.Visibility() != xaml::Visibility::Visible)
              continue;
            if (control == focused && page_header_->FocusCell(false))
              args.Handled(true);
            break;
          }
        }
      });
}

void MenuPresenter::InvokePageCell(std::optional<std::int32_t> host_command,
                                   std::optional<NavCommand> navigation) {
  if (!menu_open_ || !menu_opened_for_input_ || menu_closing_)
    return;
  const auto request = menu_request_;
  if (host_command)
    context_.delegate.OnMenuCommand(request, *host_command);
  else if (navigation)
    page_navigation_ =
        PendingPageNavigation{*navigation, menu_generation_, request};
  if (menu_open_ && menu_request_ == request)
    Close();
}

void MenuPresenter::UpdateMenu(
    const MenuTree& tree,
    std::size_t index,
    const foundation::Collections::IVector<MenuFlyoutItemBase>& output,
    std::vector<std::unique_ptr<NativeItem>>& rows,
    std::uint32_t request_id,
    bool full,
    std::size_t depth) {
  if (index >= tree.menus.size() || depth > tree.menus.size()) {
    output.Clear();
    rows.clear();
    return;
  }
  std::vector<std::unique_ptr<NativeItem>> next;
  next.reserve(tree.menus[index].size());
  const auto append = [&](const MenuItem& item) {
    const auto found = std::ranges::find_if(rows, [&](const auto& row) {
      return row && SameItem(row->item, item);
    });
    auto row =
        found != rows.end() ? std::move(*found) : CreateItem(item, request_id);
    row->item = item;
    next.push_back(std::move(row));
  };
  const auto primary =
      index == 0 && page_header_ ? PageMenuCommands(tree) : PageMenuCells{};
  const auto promoted = [&](const MenuItem& item) {
    return std::ranges::any_of(primary, [&](const auto& entry) {
      return entry && entry->host_item == &item;
    });
  };
  if (AppendContextMenuRows(tree.menus[index], full, append, promoted)) {
    if (!next.empty()) {
      MenuItem separator;
      separator.type = MenuItemType::kSeparator;
      append(separator);
    }
    MenuItem more;
    more.type = MenuItemType::kMore;
    more.label = more_text_;
    // At the root it reopens the whole menu in place; deeper it stays a
    // submenu of the full list.
    more.submenu = index == 0 ? -1 : static_cast<std::int32_t>(index);
    more.role_icon = MenuIcon{design::icon_packs::IconRole::kMore};
    append(more);
  }
  // Remove obsolete elements first. Otherwise deleting a preceding row would
  // unnecessarily detach every survivor to move it up one position.
  for (const auto& row : rows)
    if (row) {
      std::uint32_t previous = 0;
      if (output.IndexOf(row->element, previous))
        output.RemoveAt(previous);
    }
  rows = std::move(next);
  std::uint32_t position = 0;
  std::size_t radio_group = 0;
  const bool reserve_icon = std::ranges::any_of(rows, [](const auto& row) {
    const auto& item = row->item;
    return item.role_icon || item.icon || !item.glyph.empty();
  });
  for (const auto& row : rows) {
    const auto& item = row->item;
    row->reserve_icon = reserve_icon;
    // Insertions and removals touch only the changed row. Surviving elements
    // stay parented, retaining pointer presses, focus and open submenus.
    if (position == output.Size() || output.GetAt(position) != row->element) {
      std::uint32_t previous = 0;
      if (output.IndexOf(row->element, previous))
        output.RemoveAt(previous);
      output.InsertAt(position, row->element);
    }
    const auto kind = RowFor(item);
    if (kind == NativeRow::kSeparator) {
      ++radio_group;
    } else if (kind == NativeRow::kSubmenu) {
      const auto submenu = row->element.as<MenuFlyoutSubItem>();
      SetSubmenu(submenu, *row);
      UpdateMenu(tree, static_cast<std::size_t>(item.submenu), submenu.Items(),
                 row->children, request_id,
                 full || item.type == MenuItemType::kMore, depth + 1);
    } else {
      const auto native = row->element.as<MenuFlyoutItem>();
      if (const auto radio = native.try_as<RadioMenuFlyoutItem>()) {
        const auto group = winrt::to_hstring(
            std::format("{}:{}:{}", request_id, index, radio_group));
        if (radio.GroupName() != group)
          radio.GroupName(group);
      }
      SetItem(native, *row);
    }
    ++position;
  }
  while (output.Size() > position)
    output.RemoveAtEnd();
}

void MenuPresenter::SetSubmenu(const MenuFlyoutSubItem& submenu,
                               NativeItem& row) {
  const auto& item = row.item;
  const auto label = winrt::to_hstring(item.label);
  if (submenu.Text() != label)
    submenu.Text(label);
  const auto access = winrt::to_hstring(item.access_key);
  if (submenu.AccessKey() != access)
    submenu.AccessKey(access);
  if (submenu.IsEnabled() != item.enabled)
    submenu.IsEnabled(item.enabled);
  SetIcon(context_.icons, context_.brushes, submenu, item, Bitmap(item.icon),
          row.mapped_icon, row.reserve_icon);
  const auto shortcut =
      winrt::to_hstring(MenuShortcutLabel(item.accelerator, shortcut_symbols_));
  if (winrt::unbox_value_or<winrt::hstring>(submenu.Tag(), L"") != shortcut)
    submenu.Tag(winrt::box_value(shortcut));
  const auto accelerator = winrt::to_hstring(item.accelerator);
  if (xaml::Automation::AutomationProperties::GetAcceleratorKey(submenu) !=
      accelerator)
    xaml::Automation::AutomationProperties::SetAcceleratorKey(submenu,
                                                              accelerator);
}

void MenuPresenter::SetItem(const MenuFlyoutItem& native, NativeItem& row) {
  const auto& item = row.item;
  const auto label = winrt::to_hstring(item.label);
  if (native.Text() != label)
    native.Text(label);
  const auto access = winrt::to_hstring(item.access_key);
  if (native.AccessKey() != access)
    native.AccessKey(access);
  const bool enabled = item.enabled && item.type != MenuItemType::kTitle;
  if (native.IsEnabled() != enabled)
    native.IsEnabled(enabled);
  const auto shortcut =
      winrt::to_hstring(MenuShortcutLabel(item.accelerator, shortcut_symbols_));
  if (native.KeyboardAcceleratorTextOverride() != shortcut)
    native.KeyboardAcceleratorTextOverride(shortcut);
  const auto accelerator = winrt::to_hstring(item.accelerator);
  if (xaml::Automation::AutomationProperties::GetAcceleratorKey(native) !=
      accelerator)
    xaml::Automation::AutomationProperties::SetAcceleratorKey(native,
                                                              accelerator);
  if (const auto toggle = native.try_as<ToggleMenuFlyoutItem>();
      toggle && toggle.IsChecked() != item.checked)
    toggle.IsChecked(item.checked);
  SetIcon(context_.icons, context_.brushes, native, item, Bitmap(item.icon),
          row.mapped_icon, row.reserve_icon);
}

void MenuPresenter::StyleItem(const controls::Control& item, bool submenu) {
  SetMenuItemResources(item, menu_density_);
  item.Resources().Insert(
      winrt::box_value(L"MenuFlyoutItemKeyboardAcceleratorTextForeground"),
      context_.brushes.muted);
  const bool checkable = !!item.try_as<ToggleMenuFlyoutItem>();
  const auto index = submenu ? 2u : (checkable ? 1u : 0u);
  auto& entry = item_templates_[static_cast<std::size_t>(menu_density_)][index];
  if (entry.failed)
    return;
  try {
    if (!entry.definition)
      entry.definition = MenuItemTemplate(submenu, checkable, menu_density_);
    item.Template(entry.definition);
    // Materialize here so a template failure can use the stock native menu
    // item instead of aborting the whole popup later during ShowAt.
    item.ApplyTemplate();
  } catch (const winrt::hresult_error& error) {
    entry.failed = true;
    item.ClearValue(controls::Control::TemplateProperty());
    platform::WriteDefaultLog(
        LogLevel::kWarning,
        std::format("Menu item styling unavailable; using native template: {} "
                    "(0x{:08x})",
                    winrt::to_string(error.message()),
                    static_cast<std::uint32_t>(error.code().value)));
  }
}

}  // namespace kr::win
