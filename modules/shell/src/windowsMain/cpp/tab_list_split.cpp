#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>

#include <algorithm>
#include <utility>

#include "krypton/ui/presentation/folder_layout.hpp"
#include "krypton/ui/presentation/multi_page.hpp"
#include "tab_list.hpp"

namespace kr::win {
namespace {
constexpr const auto& kSplit = kTokens.split_view;
using winrt::Microsoft::UI::Input::PointerUpdateKind;
using xaml::Visibility;
}  // namespace

SplitPaneChrome::~SplitPaneChrome() {
  try {
    if (pressed)
      root.RemoveHandler(xaml::UIElement::PointerPressedEvent(),
                         winrt::box_value(pressed));
    if (released)
      root.RemoveHandler(xaml::UIElement::PointerReleasedEvent(),
                         winrt::box_value(released));
  } catch (...) {
  }
}

std::unique_ptr<SplitPaneChrome> TabList::MakeSplitPane(TabRow& row, TabId id) {
  auto pane = std::make_unique<SplitPaneChrome>();
  auto* native = pane.get();
  pane->id = id;
  pane->root = controls::Grid();
  pane->select = controls::Button();
  const auto button = pane->select;
  button.AllowFocusOnInteraction(false);
  button.UseSystemFocusVisuals(true);
  button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  button.VerticalAlignment(xaml::VerticalAlignment::Stretch);
  if (!split_pane_template_) {
    // The tab pill paints the whole row, including during hover and press.
    split_pane_template_ = xaml::Markup::XamlReader::Load(
                               LR"(
      <ControlTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
                       TargetType="Button">
        <ContentPresenter Background="Transparent"
                          Content="{TemplateBinding Content}"
                          Padding="{TemplateBinding Padding}"
                          HorizontalContentAlignment="Stretch"
                          VerticalContentAlignment="Center" />
      </ControlTemplate>)")
                               .as<controls::ControlTemplate>();
  }
  button.Template(split_pane_template_);
  button.MinWidth(0);
  button.MinHeight(0);
  pane->content = controls::Grid();
  AddColumn(pane->content, 0, xaml::GridUnitType::Auto);
  AddColumn(pane->content, 1, xaml::GridUnitType::Star);
  AddColumn(pane->content, 0, xaml::GridUnitType::Pixel);
  pane->icon = controls::Grid();
  pane->icon.Width(kTokens.spacing.icon_size);
  pane->icon.Height(kTokens.spacing.icon_size);
  pane->icon.VerticalAlignment(xaml::VerticalAlignment::Center);
  pane->image = controls::Image();
  pane->image.Stretch(media::Stretch::Uniform);
  pane->glyph = Label(L"", kTokens.spacing.icon_size);
  pane->glyph.FontFamily(
      media::FontFamily(winrt::to_hstring(kTokens.type.icon_family)));
  pane->glyph.IsTextScaleFactorEnabled(false);
  pane->glyph.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  pane->icon.Children().Append(pane->image);
  pane->icon.Children().Append(pane->glyph);
  pane->content.Children().Append(pane->icon);
  pane->title = Label(L"", kTokens.type.size);
  pane->title.MaxLines(1);
  pane->title.VerticalAlignment(xaml::VerticalAlignment::Center);
  pane->title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  pane->title.FontFamily(
      media::FontFamily(winrt::to_hstring(kTokens.type.family)));
  pane->title.Margin({kTokens.spacing.tab_icon_gap, 0, 0, 0});
  controls::Grid::SetColumn(pane->title, 1);
  pane->content.Children().Append(pane->title);
  button.Content(pane->content);
  pane->root.Children().Append(button);

  pane->close = IconButton(context_.brushes, L"", close_text_,
                           [this, id] { CloseSplitPaneWithPointer(id); });
  pane->close->icon.reset(new IconView(context_.icons, IconRole::kClose,
                                       kTokens.icon_packs.tab_close_size,
                                       context_.brushes.chrome_text));
  const auto close = pane->close->control;
  close.Content(pane->close->icon->Root());
  close.AllowFocusOnInteraction(false);
  close.IsTabStop(false);
  close.MinWidth(0);
  close.MinHeight(0);
  close.Width(kTokens.spacing.close_button_size);
  close.HorizontalAlignment(xaml::HorizontalAlignment::Right);
  close.VerticalAlignment(xaml::VerticalAlignment::Center);
  close.Margin(
      {0, 0, kSplit.member_padding + kSplit.member_content_padding, 0});
  close.Padding(UniformThickness(0));
  close.Visibility(Visibility::Collapsed);
  pane->root.Children().Append(close);

  pane->selected = button.Click(winrt::auto_revoke, [this, id](auto&&, auto&&) {
    if (!IsDragging())
      context_.delegate.OnSplitPaneActivated(id);
  });
  const auto weak = std::weak_ptr<int>(lifetime_);
  const auto hover = [this, weak](auto&&, auto&&) {
    if (!weak.expired())
      context_.hover_changed();
  };
  pane->entered = pane->root.PointerEntered(winrt::auto_revoke, hover);
  pane->exited = pane->root.PointerExited(winrt::auto_revoke, hover);
  pane->context = pane->root.RightTapped(
      winrt::auto_revoke, [this, native](auto&&, const auto& args) {
        args.Handled(true);
        context_.request_menu(MenuKind::kTab, native->id.value,
                              context_.bounds(native->root));
      });
  pane->pressed = xaml::Input::PointerEventHandler([&row, id](
                                                       auto&&,
                                                       const auto& args) {
    if (args.GetCurrentPoint(row.hit_target).Properties().PointerUpdateKind() !=
        PointerUpdateKind::MiddleButtonPressed)
      return;
    row.middle_target = id;
    row.middle_pointer = args.Pointer().PointerId();
    args.Handled(true);
  });
  pane->released = xaml::Input::PointerEventHandler([this, &row, native](
                                                        auto&&,
                                                        const auto& args) {
    if (args.GetCurrentPoint(native->root).Properties().PointerUpdateKind() !=
        PointerUpdateKind::MiddleButtonReleased)
      return;
    const auto target = std::exchange(row.middle_target, {});
    args.Handled(true);
    if (target == native->id &&
        row.middle_pointer == args.Pointer().PointerId() &&
        context_.pointer_over(native->root))
      CloseSplitPaneWithPointer(target);
  });
  pane->root.AddHandler(xaml::UIElement::PointerPressedEvent(),
                        winrt::box_value(pane->pressed), true);
  pane->root.AddHandler(xaml::UIElement::PointerReleasedEvent(),
                        winrt::box_value(pane->released), true);
  const auto cancel = [&row](auto&&, auto&&) { row.middle_target = {}; };
  pane->capture_lost =
      pane->root.PointerCaptureLost(winrt::auto_revoke, cancel);
  pane->canceled = pane->root.PointerCanceled(winrt::auto_revoke, cancel);
  pane->sized = pane->root.SizeChanged(winrt::auto_revoke,
                                       [this, &row, native](auto&&, auto&&) {
                                         UpdateSplitPaneLayout(row, *native);
                                         drag_slots_dirty_ = true;
                                       });
  pane->separator = controls::Border();
  pane->separator.Width(kSplit.member_separator_width);
  pane->separator.Height(kSplit.member_separator_height);
  pane->separator.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  pane->separator.VerticalAlignment(xaml::VerticalAlignment::Center);
  pane->separator.Background(context_.brushes.split_separator);
  pane->separator.IsHitTestVisible(false);
  pane->separator.Visibility(Visibility::Collapsed);
  controls::Grid::SetColumnSpan(pane->separator, 2);
  return pane;
}

void TabList::UpdateSplitPaneLayout(const TabRow& row, SplitPaneChrome& pane) {
  const bool rail = !horizontal_ && icon_only_;
  const double width = pane.root.ActualWidth();
  const bool close_visible =
      !rail && row.hovered && width >= kSplit.member_close_min_width;
  const auto close =
      close_visible ? Visibility::Visible : Visibility::Collapsed;
  if (pane.close->control.Visibility() != close) {
    pane.close->control.Visibility(close);
    pane.content.ColumnDefinitions().GetAt(2).Width(
        {close_visible ? kTokens.spacing.close_button_size : 0,
         xaml::GridUnitType::Pixel});
  }
  const double height = std::min<double>(kTokens.spacing.close_button_size,
                                         row.background.Height());
  if (pane.close->control.Height() != height)
    pane.close->control.Height(height);
  const double inset =
      rail ? 0 : kSplit.member_padding + kSplit.member_content_padding;
  const xaml::Thickness padding{inset, 0, inset, 0};
  if (pane.select.Padding() != padding)
    pane.select.Padding(padding);
  const auto title = rail ? Visibility::Collapsed : Visibility::Visible;
  if (pane.title.Visibility() != title) {
    pane.title.Visibility(title);
    pane.content.ColumnDefinitions().GetAt(0).Width(
        {rail ? 1.0 : 0.0,
         rail ? xaml::GridUnitType::Star : xaml::GridUnitType::Auto});
  }
  const double icon_width =
      rail ? std::min<double>(kTokens.spacing.icon_size, width)
           : kTokens.spacing.icon_size;
  if (pane.icon.Width() != icon_width)
    pane.icon.Width(icon_width);
  if (pane.glyph.FontSize() != std::max(1.0, icon_width))
    pane.glyph.FontSize(std::max(1.0, icon_width));
}

void TabList::PaintSplitRow(TabRow& row, bool animate) {
  const auto fill =
      Attached(row) ? media::Brush(context_.brushes.transparent)
      : row.active
          ? context_.glass.For(row.background, GlassRole::kActiveTab,
                               context_.brushes.active, kTokens.radius.tab)
      : row.hovered ? media::Brush(context_.brushes.hover)
                    : media::Brush(context_.brushes.transparent);
  if (row.background.Background() == fill)
    return;
  if (animate)
    context_.motion.PrepareBackground(row.background,
                                      context_.brushes.high_contrast());
  else
    row.background.BackgroundTransition(nullptr);
  row.background.Background(fill);
}

void TabList::RefreshSplitHover(TabRow& row, bool hovered) {
  if (!row.split || !row.split->count)
    return;
  if (std::exchange(row.hovered, hovered) != hovered) {
    PaintSplitRow(row, true);
    for (std::size_t i = 0; i < row.split->count; ++i)
      UpdateSplitPaneLayout(row, *row.split->panes[i]);
  }
  if (row.middle_target) {
    const auto pane =
        std::ranges::find_if(row.split->panes, [&](const auto& item) {
          return item && item->id == row.middle_target;
        });
    if (!hovered || pane == row.split->panes.end() ||
        !context_.pointer_over((*pane)->root))
      row.middle_target = {};
  }
}

void TabList::HideSplitRow(TabRow& row) {
  if (!row.split || !row.split->count)
    return;
  row.split->root.Visibility(Visibility::Collapsed);
  row.split->count = 0;
  row.container.IsTabStop(true);
  row.grid.Visibility(Visibility::Visible);
  row.configured = false;
}

void TabList::UpdateSplitRow(TabRow& row, bool animate) {
  const auto model = context_.delegate.OnSplitRowRequested(row.id);
  if (!model) {
    if (row.split && row.split->count) {
      HideSplitRow(row);
      ApplyRowContent(row);
    }
    return;
  }
  if (!row.split) {
    row.split = std::make_unique<SplitRowChrome>();
    auto& root = row.split->root;
    root = controls::Grid();
    root.TabFocusNavigation(xaml::Input::KeyboardNavigationMode::Local);
    root.XYFocusKeyboardNavigation(
        xaml::Input::XYFocusKeyboardNavigationMode::Enabled);
    row.background.Child().as<controls::Grid>().Children().Append(root);
  }
  auto& split = *row.split;
  if (split.root.Visibility() != Visibility::Visible)
    split.root.Visibility(Visibility::Visible);
  if (row.grid.Visibility() != Visibility::Collapsed)
    row.grid.Visibility(Visibility::Collapsed);
  if (row.container.IsTabStop())
    row.container.IsTabStop(false);
  row.preview->SetTarget({}, {}, {});
  const bool rail = !horizontal_ && icon_only_;
  const double outer = rail ? 0 : kSplit.row_padding;
  const double indent =
      rail ? 0 : FolderRowInset(row.depth) - kTokens.spacing.tab_padding;
  const xaml::Thickness padding{outer + indent, 0, outer, 0};
  if (row.background.Padding() != padding)
    row.background.Padding(padding);
  PaintSplitRow(row, animate);
  auto old = std::move(split.panes);
  for (std::size_t i = 0; i < model->count; ++i) {
    const auto& member = model->members[i];
    const auto found = std::ranges::find_if(
        old, [&](const auto& pane) { return pane && pane->id == member.id; });
    auto& item = split.panes[i];
    if (found == old.end()) {
      item = MakeSplitPane(row, member.id);
      split.root.Children().Append(item->root);
      split.root.Children().Append(item->separator);
    } else {
      item = std::move(*found);
    }
    auto& pane = *item;
    if (pane.index != i || pane.total != model->count ||
        pane.title_text != member.title) {
      if (pane.index != i) {
        controls::Grid::SetColumn(pane.root, static_cast<int>(i));
        controls::Grid::SetColumn(pane.separator, static_cast<int>(i));
      }
      pane.select.TabIndex(static_cast<int>(i));
      pane.title_text = member.title;
      const auto title = winrt::to_hstring(member.title);
      pane.title.Text(title);
      SetToolTip(pane.select, title);
      Accessible(pane.select, title);
      std::wstring position(pane_position_text_);
      for (const auto& [marker, value] :
           {std::pair{L"{0}", i + 1}, std::pair{L"{1}", model->count}}) {
        if (const auto at = position.find(marker); at != position.npos)
          position.replace(at, 3, std::to_wstring(value));
      }
      xaml::Automation::AutomationProperties::SetHelpText(
          pane.select, winrt::hstring(position));
      xaml::Automation::AutomationProperties::SetPositionInSet(
          pane.select, static_cast<int>(i + 1));
      xaml::Automation::AutomationProperties::SetSizeOfSet(
          pane.select, static_cast<int>(model->count));
      pane.index = i;
      pane.total = model->count;
    }
    const auto separator = !row.active && i + 1 < model->count
                               ? Visibility::Visible
                               : Visibility::Collapsed;
    if (pane.separator.Visibility() != separator)
      pane.separator.Visibility(separator);
    const auto bitmap = Bitmap(member.favicon);
    if (pane.image.Source() != bitmap)
      pane.image.Source(bitmap);
    const auto image = bitmap ? Visibility::Visible : Visibility::Collapsed;
    const auto glyph = bitmap ? Visibility::Collapsed : Visibility::Visible;
    if (pane.image.Visibility() != image)
      pane.image.Visibility(image);
    if (pane.glyph.Visibility() != glyph)
      pane.glyph.Visibility(glyph);
    const auto foreground =
        row.active ? context_.brushes.text : context_.brushes.chrome_text;
    if (pane.title.Foreground() != foreground)
      pane.title.Foreground(foreground);
    if (pane.glyph.Foreground() != foreground)
      pane.glyph.Foreground(foreground);
    pane.close->icon->SetBrush(foreground);
    UpdateSplitPaneLayout(row, pane);
  }
  for (const auto& pane : old) {
    if (!pane)
      continue;
    std::uint32_t index = 0;
    if (split.root.Children().IndexOf(pane->root, index))
      split.root.Children().RemoveAt(index);
    if (split.root.Children().IndexOf(pane->separator, index))
      split.root.Children().RemoveAt(index);
    if (row.middle_target == pane->id)
      row.middle_target = {};
  }
  if (split.count != model->count) {
    const auto columns = split.root.ColumnDefinitions();
    while (columns.Size() > model->count)
      columns.RemoveAtEnd();
    while (columns.Size() < model->count)
      AddColumn(split.root, 1, xaml::GridUnitType::Star);
  }
  split.count = model->count;
}

}  // namespace kr::win
