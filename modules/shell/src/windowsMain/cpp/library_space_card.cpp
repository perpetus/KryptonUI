#include "library_space_card.hpp"

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Windows.System.h>

#include <algorithm>
#include <array>
#include <utility>

#include "icon_view.hpp"
#include "krypton/ui/design/library_spaces.generated.hpp"
#include "library_space_strip.hpp"
#include "library_spaces.hpp"
#include "native_appearance.hpp"
#include "theme_backdrop.hpp"
#include "workspace_icon_picker.hpp"

namespace kr::win {
namespace {
constexpr auto& kSpaces = design::kLibrarySpacesTokens.library_spaces;
namespace keys = winrt::Windows::System;
namespace hosting = xaml::Hosting;
namespace composition = winrt::Microsoft::UI::Composition;

void Show(const xaml::UIElement& element, bool visible) {
  const auto state =
      visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
  if (element.Visibility() != state)
    element.Visibility(state);
}
}  // namespace

LibrarySpaceCard::LibrarySpaceCard(ViewContext& context,
                                   LibrarySpaces& owner,
                                   SpaceId space)
    : context_(context), owner_(owner), id_(space) {
  SetChromeCorners(root_, UniformCorners(kSpaces.card_radius));
  root_.BorderThickness(UniformThickness(kSpaces.outline));
  root_.Child(layers_);
  shadow_host_.IsHitTestVisible(false);
  layers_.Children().Append(shadow_host_);
  backdrop_ = std::make_unique<ThemeBackdrop>();
  backdrop_->Root().IsHitTestVisible(false);
  layers_.Children().Append(backdrop_->Root());
  layers_.Children().Append(content_);
  AddRow(content_, 0, xaml::GridUnitType::Auto);
  AddRow(content_, 1, xaml::GridUnitType::Star);
  AddRow(content_, 0, xaml::GridUnitType::Auto);
  AddColumn(header_, 0, xaml::GridUnitType::Auto);
  AddColumn(header_, 1, xaml::GridUnitType::Star);
  AddColumn(header_, 0, xaml::GridUnitType::Auto);
  header_.Margin({kSpaces.header_inset, kSpaces.header_top,
                  kSpaces.header_inset, kSpaces.header_bottom});
  header_.MinHeight(kSpaces.header_height);
  header_.ColumnSpacing(kSpaces.header_gap);
  SetChromeCorners(header_hover_, UniformCorners(kSpaces.row_radius));
  header_hover_.Margin({kSpaces.header_inset - kSpaces.header_hover_inline,
                        kSpaces.header_top - kSpaces.header_hover_block,
                        kSpaces.header_inset - kSpaces.header_hover_inline,
                        kSpaces.header_bottom - kSpaces.header_hover_block});
  header_hover_.Background(context_.brushes.hover);
  header_hover_.IsHitTestVisible(false);
  header_hover_.Opacity(0);
  content_.Children().Append(header_hover_);
  header_enter_ = header_.PointerEntered(
      winrt::auto_revoke, [this](auto&&, auto&&) { context_.hover_changed(); });
  header_exit_ = header_.PointerExited(
      winrt::auto_revoke, [this](auto&&, auto&&) { context_.hover_changed(); });
  symbol_ = std::make_unique<WorkspaceIconPicker>(context_, true);
  symbol_->SetCompactButton(kSpaces.header_icon_size);
  symbol_->SetPreviewGlyphSize(kSpaces.header_glyph_size);
  // Centre the button on the name; the header can be taller than the icon.
  symbol_->Root().VerticalAlignment(xaml::VerticalAlignment::Center);
  header_.Children().Append(symbol_->Root());
  symbol_->on_close = [this] {
    if (open_ && symbol_->Value() != glyph_)
      context_.delegate.OnLibrarySpaceEdit(id_, value_, symbol_->Value());
  };
  name_.AllowFocusOnInteraction(false);
  name_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  name_.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
  name_.Padding({});
  name_.Background(context_.brushes.transparent);
  name_.BorderThickness({});
  name_.MinWidth(0);
  title_ = Label(L"", kSpaces.header_text_size);
  title_.Opacity(kSpaces.header_opacity);
  title_.FontWeight(winrt::Windows::UI::Text::FontWeight{
      static_cast<std::uint16_t>(kSpaces.header_text_weight)});
  title_.Foreground(context_.brushes.chrome_muted);
  title_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  name_.Content(title_);
  editor_.AllowFocusOnInteraction(true);
  BindInterfaceFont(editor_);
  editor_.MinWidth(0);
  Show(editor_, false);
  controls::Grid::SetColumn(name_, 1);
  controls::Grid::SetColumn(editor_, 1);
  header_.Children().Append(name_);
  header_.Children().Append(editor_);
  theme_ = IconButton(context_.brushes, L"\uE771", L"",
                      [this] { context_.delegate.OnLibrarySpaceTheme(id_); });
  controls::Grid::SetColumn(theme_->control, 2);
  header_.Children().Append(theme_->control);
  content_.Children().Append(header_);
  AddColumn(footer_, 1, xaml::GridUnitType::Star);
  AddColumn(footer_, 0, xaml::GridUnitType::Auto);
  footer_.Padding({kSpaces.header_inset, kSpaces.footer_top,
                   kSpaces.header_inset, kSpaces.footer_bottom});
  menu_ = PackButton(
      context_.icons, context_.brushes, IconRole::kMore, L"",
      [this] {
        const auto anchor = context_.bounds(menu_->control);
        if (!anchor.empty())
          context_.request_menu(MenuKind::kSpace, id_.value, anchor);
      },
      kSpaces.icon_size);
  const auto move_glyph = Glyph(L"\uE7C2", kSpaces.icon_size);
  move_glyph.Foreground(context_.brushes.chrome_icon);
  move_glyph.IsHitTestVisible(false);
  move_glyph.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  move_glyph.VerticalAlignment(xaml::VerticalAlignment::Center);
  // ContentControl's template draws no Background, so the handle gets its own
  // transparent face. Without it nothing in the handle takes the pointer: no
  // press, and no move cursor.
  controls::Grid move_face;
  move_face.Background(context_.brushes.transparent);
  move_face.Children().Append(move_glyph);
  move_.Content(move_face);
  move_.AllowFocusOnInteraction(false);
  move_.IsTabStop(true);
  move_.Width(kSpaces.button_size);
  move_.Height(kSpaces.button_size);
  move_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  move_.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
  move_.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
  controls::Grid::SetColumn(menu_->control, 1);
  footer_.Children().Append(move_);
  footer_.Children().Append(menu_->control);
  controls::Grid::SetRow(footer_, 2);
  content_.Children().Append(footer_);
  for (const auto* button : {theme_.get(), menu_.get()}) {
    button->control.AllowFocusOnInteraction(false);
    button->control.Width(kSpaces.button_size);
    button->control.Height(kSpaces.button_size);
    button->control.Padding({});
  }
  move_.as<xaml::IUIElementProtected>().ProtectedCursor(
      winrt::Microsoft::UI::Input::InputSystemCursor::Create(
          winrt::Microsoft::UI::Input::InputSystemCursorShape::SizeAll));
  drag_pressed_ = move_.PointerPressed(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        owner_.BeginCardMove(id_, move_, args);
      });
  drag_moved_ = move_.PointerMoved(
      winrt::auto_revoke,
      [this](auto&&, const auto& args) { owner_.MoveCardPointer(args); });
  drag_released_ = move_.PointerReleased(
      winrt::auto_revoke,
      [this](auto&&, const auto& args) { owner_.ReleaseCardPointer(args); });
  drag_lost_ = move_.PointerCaptureLost(
      winrt::auto_revoke, [this](auto&&, const auto& args) {
        owner_.CancelCardMove(args.Pointer().PointerId());
      });
  drag_canceled_ = move_.PointerCanceled(
      winrt::auto_revoke, [this](auto&&, const auto& args) {
        owner_.CancelCardMove(args.Pointer().PointerId());
      });
  drag_key_ = move_.KeyDown(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
        if (GetKeyState(VK_MENU) >= 0)
          return;
        if (args.Key() == keys::VirtualKey::Left ||
            args.Key() == keys::VirtualKey::Right) {
          owner_.MoveCardWithKey(id_,
                                 args.Key() == keys::VirtualKey::Left ? -1 : 1);
          args.Handled(true);
        }
      });
  rename_ = name_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
    editing_ = true;
    editor_.Text(winrt::to_hstring(value_));
    Show(editor_, true);
    if (editor_.Focus(xaml::FocusState::Programmatic)) {
      editor_.SelectAll();
      Show(name_, false);
    } else {
      FinishName(false);
    }
  });
  ime_started_ = editor_.TextCompositionStarted(
      winrt::auto_revoke, [this](auto&&, auto&&) { composing_ = true; });
  ime_ended_ = editor_.TextCompositionEnded(
      winrt::auto_revoke, [this](auto&&, auto&&) { composing_ = false; });
  edit_key_ = editor_.KeyDown(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
        if (composing_)
          return;
        if (args.Key() == keys::VirtualKey::Enter ||
            args.Key() == keys::VirtualKey::Escape) {
          args.Handled(true);
          FinishName(args.Key() == keys::VirtualKey::Enter);
        }
      });
  edit_blur_ = editor_.LostFocus(winrt::auto_revoke, [this](auto&&, auto&&) {
    if (editing_)
      FinishName(open_ && !composing_);
  });
  sized_ = root_.SizeChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
    if (open_) {
      DrawTheme();
      DrawShadow();
    }
  });
}

LibrarySpaceCard::~LibrarySpaceCard() {
  Close();
}

void LibrarySpaceCard::Render(const LibrarySpaceVm& space,
                              std::span<const LibrarySpaceRowVm> rows,
                              const ShellViewModel& vm,
                              bool show_rows) {
  const auto capabilities = vm.library.capabilities;
  const auto text = vm.text;
  open_ = true;
  value_ = space.name;
  glyph_ = space.glyph;
  const auto value = winrt::to_hstring(value_);
  if (title_.Text() != value) {
    title_.Text(value);
    Accessible(name_, value);
    Accessible(editor_, NativeText(UiText::kWorkspaceName, text));
  }
  symbol_->SetText(text);
  if (!symbol_->OwnsInput())
    symbol_->SetValue(glyph_);
  symbol_->Root().IsHitTestVisible(capabilities.edit_spaces);
  name_.IsEnabled(capabilities.edit_spaces && !value_.empty());
  Show(theme_->control, capabilities.edit_themes);
  // A lone Space has nowhere to move, so it shows no handle.
  Show(move_, capabilities.move_spaces && vm.library.spaces.size() > 1);
  SetButtonText(*theme_, NativeText(UiText::kLibraryChangeSpaceTheme, text));
  SetButtonText(*menu_, NativeText(UiText::kLibrarySpaceOptions, text));
  const auto move_label = NativeText(UiText::kLibraryMoveSpace, text);
  if (move_label_ != move_label) {
    move_label_ = move_label;
    Accessible(move_, move_label_);
    SetToolTip(move_, move_label_);
  }
  const auto border =
      space.active ? context_.brushes.active : context_.brushes.separator;
  if (root_.BorderBrush() != border)
    root_.BorderBrush(border);
  color_ = space.color;
  workspace_theme_ = space.theme ? std::optional(*space.theme) : std::nullopt;
  dark_ = context_.brushes.dark();
  DrawTheme();
  DrawShadow();
  if (!show_rows) {
    ClearRows();
    return;
  }
  if (!strip_) {
    strip_ = std::make_unique<LibrarySpaceStrip>(context_);
    strip_->Rows().library_drop = [this](TabId tab, Point point, bool commit) {
      return owner_.DropTab(id_, tab, point, commit);
    };
    strip_->Rows().clear_library_drop = [this] { owner_.ClearTabTarget(); };
    controls::Grid::SetRow(strip_->Root(), 1);
    content_.Children().Append(strip_->Root());
  }
  strip_->Render(rows, space, vm);
}

bool LibrarySpaceCard::HasRowInteraction() const {
  return strip_ &&
         (strip_->Rows().IsDragging() || strip_->Rows().TabRenameOwnsInput() ||
          strip_->Rows().OpenFolderMenu());
}

void LibrarySpaceCard::ClearRows() {
  if (!strip_)
    return;
  strip_->Close();
  std::uint32_t index;
  if (content_.Children().IndexOf(strip_->Root(), index))
    content_.Children().RemoveAt(index);
  strip_.reset();
}

void LibrarySpaceCard::SetRaised(bool raised) {
  raised_ = raised;
  const float scale = raised ? kSpaces.drag_scale : 1.0f;
  root_.CenterPoint({static_cast<float>(root_.ActualWidth() / 2),
                     static_cast<float>(root_.ActualHeight() / 2), 0});
  root_.Scale({scale, scale, 1});
  DrawShadow();
}

void LibrarySpaceCard::DrawShadow() {
  const bool show =
      context_.brushes.show_shadows() && !context_.brushes.high_contrast();
  if (!show || root_.ActualWidth() <= 0 || root_.ActualHeight() <= 0) {
    if (shadow_layer_)
      shadow_layer_.IsVisible(false);
    return;
  }
  if (!shadow_layer_) {
    const auto compositor = CompositorFor(shadow_host_);
    shadow_layer_ = compositor.CreateLayerVisual();
    const auto mask = compositor.CreateShapeVisual();
    mask.RelativeSizeAdjustment({1, 1});
    shadow_mask_ = compositor.CreateRoundedRectangleGeometry();
    const auto shape = compositor.CreateSpriteShape(shadow_mask_);
    shape.FillBrush(
        compositor.CreateColorBrush(context_.brushes.overlay.Color()));
    mask.Shapes().Append(shape);
    shadow_layer_.Children().InsertAtTop(mask);
    shadow_ = compositor.CreateDropShadow();
    shadow_.SourcePolicy(composition::CompositionDropShadowSourcePolicy::
                             InheritFromVisualContent);
    shadow_layer_.Shadow(shadow_);
    hosting::ElementCompositionPreview::SetElementChildVisual(shadow_host_,
                                                              shadow_layer_);
  }
  const auto width = static_cast<float>(root_.ActualWidth());
  const auto height = static_cast<float>(root_.ActualHeight());
  const auto radius = static_cast<float>(root_.CornerRadius().TopLeft);
  shadow_layer_.Size({width, height});
  shadow_mask_.Size({width, height});
  shadow_mask_.CornerRadius({radius, radius});
  shadow_.Color(NativeColor(
      Color{raised_ ? kSpaces.drag_shadow_color : kSpaces.shadow_color}));
  shadow_.BlurRadius(raised_ ? kSpaces.drag_shadow_blur : kSpaces.shadow_blur);
  shadow_.Offset(
      {0, raised_ ? kSpaces.drag_shadow_offset : kSpaces.shadow_offset, 0});
  shadow_layer_.IsVisible(true);
}

void LibrarySpaceCard::RefreshHover() {
  const auto opacity = open_ && context_.pointer_over(header_) ? 1.0 : 0.0;
  if (header_hover_.Opacity() != opacity)
    header_hover_.Opacity(opacity);
  if (strip_)
    strip_->Rows().RefreshPointerHover();
}

TabList* LibrarySpaceCard::TabsFor(TabId tab) const {
  return strip_ && strip_->Rows().ContainsLibraryTab(tab) ? &strip_->Rows()
                                                          : nullptr;
}

TabList* LibrarySpaceCard::TabsFor(FolderId folder) const {
  return strip_ && strip_->Rows().ContainsLibraryFolder(folder)
             ? &strip_->Rows()
             : nullptr;
}

void LibrarySpaceCard::DrawTheme() {
  const Rect area{0, 0, static_cast<float>(layers_.ActualWidth()),
                  static_cast<float>(layers_.ActualHeight())};
  if (area.empty())
    return;
  ThemeGradient gradient;
  const bool high_contrast = context_.brushes.high_contrast();
  if (workspace_theme_ && workspace_theme_->customized && !high_contrast) {
    std::array<Color, kMaxThemePoints> colors;
    const auto count =
        std::min<std::size_t>(workspace_theme_->point_count, colors.size());
    for (std::size_t i = 0; i < count; ++i)
      colors[i] = workspace_theme_->points[i].color;
    gradient = MakeWorkspaceGradient(std::span(colors).first(count),
                                     workspace_theme_->opacity, dark_);
  } else {
    gradient.base = Color{design::PaletteFor(dark_).gradient_base};
    if (!high_contrast && color_.a())
      gradient.base = Mix(gradient.base, color_, kSpaces.default_theme_tint);
  }
  const auto root = layers_.XamlRoot();
  if (root)
    backdrop_->Render(
        gradient, workspace_theme_ ? workspace_theme_->texture : 0, area, area,
        high_contrast,
        ThemeBackdrop::Placement{
            {0, 0}, static_cast<float>(root.RasterizationScale())});
}

std::size_t LibrarySpaceCard::DropIndex(Point point, std::size_t end) {
  return strip_ ? strip_->DropIndex(point) : end;
}

void LibrarySpaceCard::ClearInsertion() {
  if (strip_)
    strip_->Rows().ClearLibraryInsertion();
}

void LibrarySpaceCard::FinishName(bool save) {
  if (!std::exchange(editing_, false))
    return;
  composing_ = false;
  if (save && open_) {
    const auto text = winrt::to_string(editor_.Text());
    if (text.find_first_not_of(" \t\r\n") != std::string::npos &&
        text != value_)
      context_.delegate.OnLibrarySpaceEdit(id_, text, glyph_);
  }
  Show(editor_, false);
  Show(name_, true);
}

void LibrarySpaceCard::Close() {
  open_ = false;
  FinishName(false);
  symbol_->Close();
  ClearRows();
}

bool LibrarySpaceCard::HandleEscape() {
  if (symbol_->OwnsInput()) {
    symbol_->Close();
    return true;
  }
  if (editing_) {
    FinishName(false);
    return true;
  }
  return strip_ && strip_->HandleEscape();
}
}  // namespace kr::win
