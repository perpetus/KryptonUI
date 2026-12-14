#include "page_menu_header.hpp"

#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.System.h>

#include <algorithm>
#include <utility>

#include "icon_view.hpp"
#include "krypton/ui/presentation/menu_shortcut.hpp"
#include "view_context.hpp"

namespace kr::win {
namespace {
constexpr auto& kMenu = kTokens.context_menu;

void Show(const xaml::UIElement& element, bool visible) {
  const auto value =
      visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
  if (element.Visibility() != value)
    element.Visibility(value);
}
}  // namespace

PageMenuHeader::PageMenuHeader(
    ViewContext& context,
    std::move_only_function<void(std::optional<std::int32_t>,
                                 std::optional<NavCommand>)> execute)
    : context_(context), execute_(std::move(execute)) {
  root_.MaxWidth(kMenu.command_max_width);
  root_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  root_.Margin({0, 0, 0, kMenu.command_inset_block});
  AddRow(root_, 0, xaml::GridUnitType::Auto);
  AddRow(root_, kMenu.command_divider_width, xaml::GridUnitType::Pixel);
  Border separator;
  separator.Background(context_.brushes.menu_border);
  separator.Margin(
      {kMenu.command_inset_inline, 0, kMenu.command_inset_inline, 0});
  Grid::SetRow(separator, 1);
  Grid::SetColumnSpan(separator, static_cast<int>(cells_.size()));
  root_.Children().Append(separator);

  for (std::size_t index = 0; index < cells_.size(); ++index) {
    auto& cell = cells_[index];
    AddColumn(root_, 1, xaml::GridUnitType::Star);
    cell.button = Button();
    cell.button.MinWidth(kMenu.command_cell_min_width);
    cell.button.MinHeight(kMenu.command_cell_min_height);
    cell.button.Padding(
        {kMenu.command_cell_padding_inline, kMenu.command_cell_padding_block,
         kMenu.command_cell_padding_inline, kMenu.command_cell_padding_block});
    cell.button.BorderThickness(UniformThickness(0));
    cell.button.Background(context_.brushes.transparent);
    cell.button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    cell.button.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    const auto resources = cell.button.Resources();
    resources.Insert(winrt::box_value(L"ButtonBackgroundPointerOver"),
                     context_.brushes.hover);
    resources.Insert(winrt::box_value(L"ButtonBackgroundPressed"),
                     context_.brushes.pressed);
    // A disabled command dims its icon and label, without WinUI's disabled
    // fill.
    for (const auto* key :
         {L"ButtonBackgroundDisabled", L"ButtonBorderBrushDisabled"})
      resources.Insert(winrt::box_value(winrt::hstring(key)),
                       context_.brushes.transparent);
    // Each command shows its name under the icon. The tooltip and accessible
    // name add its shortcut.
    controls::StackPanel content;
    content.Spacing(kMenu.command_icon_gap);
    content.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    content.VerticalAlignment(xaml::VerticalAlignment::Center);
    cell.icon = context_.icons.Path(IconRole::kMore, kMenu.command_icon_size,
                                    false, IconSurface::kMenu);
    cell.icon.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    cell.label = kr::win::Label(L"", kMenu.command_font_size);
    cell.label.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    cell.label.TextAlignment(xaml::TextAlignment::Center);
    cell.label.TextWrapping(xaml::TextWrapping::WrapWholeWords);
    cell.label.Foreground(context_.brushes.text);
    content.Children().Append(cell.icon);
    content.Children().Append(cell.label);
    cell.button.Content(content);
    cell.button.AllowFocusOnInteraction(false);
    Grid::SetColumn(cell.button, static_cast<int>(index));
    root_.Children().Append(cell.button);
    cell.divider = Border();
    cell.divider.Background(context_.brushes.menu_border);
    cell.divider.Width(kMenu.command_divider_width);
    cell.divider.Height(kMenu.command_divider_height);
    cell.divider.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    cell.divider.VerticalAlignment(xaml::VerticalAlignment::Center);
    cell.divider.IsHitTestVisible(false);
    Grid::SetColumn(cell.divider, static_cast<int>(index));
    root_.Children().Append(cell.divider);
    cell.click =
        cell.button.Click(winrt::auto_revoke, [this, index](auto&&, auto&&) {
          const auto& selected = cells_[index];
          if (selected.button.IsEnabled())
            execute_(selected.command_id, selected.navigation);
        });
    cell.key = cell.button.KeyDown(
        winrt::auto_revoke,
        [this, index](auto&&, const auto& args) { Key(index, args); });
  }
}

void PageMenuHeader::Update(const PageMenuCells& cells,
                            const std::array<winrt::hstring, 6>& labels,
                            bool symbols) {
  std::size_t count = 0;
  for (std::size_t index = 0; index < cells.size(); ++index) {
    const auto& next = cells[index];
    auto& cell = cells_[index];
    const auto column =
        root_.ColumnDefinitions().GetAt(static_cast<std::uint32_t>(index));
    const bool shown = next.has_value();
    const xaml::GridLength width{
        shown ? 1.0 : 0.0,
        shown ? xaml::GridUnitType::Star : xaml::GridUnitType::Pixel};
    if (column.Width() != width)
      column.Width(width);
    Show(cell.button, shown);
    Show(cell.divider, shown && count != 0);
    if (!next)
      continue;
    ++count;
    cell.navigation = next->navigation;
    cell.command_id = next->host_item
                          ? std::optional{next->host_item->command_id}
                          : std::nullopt;
    const auto& body = labels[index];
    if (cell.label.Text() != body)
      cell.label.Text(body);
    const auto shortcut =
        next->host_item && !next->host_item->accelerator.empty()
            ? std::string_view(next->host_item->accelerator)
            : next->default_shortcut;
    const auto accelerator =
        winrt::to_hstring(MenuShortcutLabel(shortcut, symbols));
    const auto name = body + L" (" + accelerator + L")";
    if (cell.accessible != name) {
      cell.accessible = name;
      Accessible(cell.button, name);
      SetToolTip(cell.button, name);
    }
    if (cell.button.IsEnabled() != next->enabled)
      cell.button.IsEnabled(next->enabled);
    const auto ink =
        next->enabled ? context_.brushes.text : context_.brushes.menu_disabled;
    if (cell.icon.Foreground() != ink)
      cell.icon.Foreground(ink);
    if (cell.label.Foreground() != ink)
      cell.label.Foreground(ink);
    context_.icons.SetPathRole(cell.icon, next->icon.role,
                               kMenu.command_icon_size, next->icon.mirror,
                               IconSurface::kMenu);
    context_.icons.SetPathEnabled(cell.icon, next->enabled);
  }
  const double width = kMenu.command_cell_min_width * count;
  if (root_.MinWidth() != width)
    root_.MinWidth(width);
  Show(root_, count != 0);
}

bool PageMenuHeader::FocusCell(bool first) const {
  return MoveFocus(first ? cells_.size() - 1 : 0, first, true);
}

bool PageMenuHeader::MoveFocus(std::size_t from,
                               bool forward,
                               bool wrap) const {
  const auto count = wrap      ? cells_.size()
                     : forward ? cells_.size() - from - 1
                               : from;
  for (std::size_t i = 1; i <= count; ++i) {
    const auto& cell =
        cells_[(from + (forward ? i : cells_.size() - i)) % cells_.size()];
    if (cell.button.Visibility() == xaml::Visibility::Visible &&
        cell.button.IsEnabled() &&
        cell.button.Focus(xaml::FocusState::Keyboard))
      return true;
  }
  return false;
}

bool PageMenuHeader::Owns(
    const xaml::DependencyObject& element) const noexcept {
  return std::ranges::any_of(
      cells_, [&](const auto& cell) { return cell.button == element; });
}

bool PageMenuHeader::Traverse(const xaml::DependencyObject& element,
                              bool forward) const {
  const auto cell = std::ranges::find_if(cells_, [&](const Cell& candidate) {
    return candidate.button == element;
  });
  return cell != cells_.end() &&
         MoveFocus(static_cast<std::size_t>(cell - cells_.begin()), forward,
                   false);
}

void PageMenuHeader::Key(std::size_t index,
                         const xaml::Input::KeyRoutedEventArgs& args) {
  using Key = winrt::Windows::System::VirtualKey;
  if (args.Key() == Key::Left || args.Key() == Key::Right) {
    const bool rtl = root_.FlowDirection() == xaml::FlowDirection::RightToLeft;
    if (MoveFocus(index, (args.Key() == Key::Right) != rtl, true))
      args.Handled(true);
  }
}
}  // namespace kr::win
