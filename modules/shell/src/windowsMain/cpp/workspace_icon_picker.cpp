#include "workspace_icon_picker.hpp"

#include <winrt/Microsoft.UI.Xaml.Markup.h>

#include <algorithm>
#include <cctype>

#include "icon_view.hpp"
#include "krypton/ui/model/workspace_symbols.hpp"
#include "native_typography.hpp"
#include "workspace_picker_tabs.hpp"

namespace kr::win {
WorkspaceIconPicker::WorkspaceIconPicker(ViewContext& context,
                                         bool allow_empty,
                                         bool icons_only)
    : context_(context), allow_empty_(allow_empty), icons_only_(icons_only) {
  const auto& t = kTokens.workspace_picker;
  root_.Spacing(t.gap);
  header_ = Label(L"", kTokens.type.size);
  controls::Grid face;
  face.ColumnSpacing(t.gap);
  AddColumn(face, 1, xaml::GridUnitType::Star);
  AddColumn(face, 0, xaml::GridUnitType::Auto);
  preview_glyph_ = Glyph(L"", t.icon_size);
  face.Children().Append(preview_glyph_);
  auto arrow = context_.icons.Path(IconRole::kChevronDown, t.chevron_size);
  controls::Grid::SetColumn(arrow, 1);
  face.Children().Append(arrow);
  preview_.Content(face);
  preview_.Width(t.preview_width);
  preview_.Height(t.preview_height);
  preview_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  root_.Children().Append(header_);
  root_.Children().Append(preview_);
  opened_ = preview_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
    EnsurePopup();
    tabs_->RefreshTheme();
    popup_active_ = true;
    try {
      ShowChromeFlyout(flyout_, preview_);
    } catch (...) {
      popup_active_ = false;
      throw;
    }
  });
  SetText({});
  SetValue(allow_empty_ ? std::string_view{} : kDefaultWorkspaceSymbol);
}
WorkspaceIconPicker::~WorkspaceIconPicker() {
  lifetime_.reset();
  Close();
}
void WorkspaceIconPicker::Close() noexcept {
  try {
    if (flyout_)
      flyout_.Hide();
  } catch (...) {
  }
}

void WorkspaceIconPicker::SetCompactButton(double width,
                                           bool keep_open_on_selection,
                                           double height) {
  keep_open_on_selection_ = keep_open_on_selection;
  compact_ = true;
  header_.Visibility(xaml::Visibility::Collapsed);
  preview_.AllowFocusOnInteraction(false);
  preview_.Width(width);
  preview_.Height(height > 0 ? height : width);
  preview_.Padding({});
  preview_.HorizontalContentAlignment(xaml::HorizontalAlignment::Center);
  preview_.VerticalContentAlignment(xaml::VerticalAlignment::Center);
  const auto face = preview_.Content().as<controls::Grid>();
  if (face.Children().Size() > 1) {
    face.Children().RemoveAt(1);
    face.ColumnDefinitions().RemoveAt(1);
    face.ColumnSpacing(0);
  }
  preview_glyph_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  preview_glyph_.VerticalAlignment(xaml::VerticalAlignment::Center);
  if (keep_open_on_selection)
    preview_.Background(context_.brushes.transparent);
  preview_ready_ = false;
  SetValue(value_);
}

void WorkspaceIconPicker::SetText(UiTextView text) {
  remove_label_ = NativeText(UiText::kWorkspaceRemoveIcon, text);
  SetLabels({NativeText(UiText::kWorkspaceGlyph, text),
             NativeText(UiText::kWorkspaceChooseIcon, text),
             NativeText(UiText::kWorkspaceSearchIcons, text),
             NativeText(UiText::kWorkspaceIcons, text),
             NativeText(UiText::kWorkspaceEmoji, text),
             NativeText(UiText::kWorkspaceCustomEmoji, text)});
}
void WorkspaceIconPicker::SetLabels(std::array<winrt::hstring, 6> labels) {
  labels_ = std::move(labels);
  header_.Text(labels_[0]);
  Accessible(preview_, labels_[1]);
  SetToolTip(preview_, labels_[1]);
  if (search_)
    search_.PlaceholderText(labels_[2]);
  if (search_)
    SetToolTip(search_, labels_[5]);
  if (tabs_)
    tabs_->SetText(labels_[4], labels_[3], remove_label_);
}
void WorkspaceIconPicker::SetValue(std::string_view value) {
  if (value.empty() && !allow_empty_)
    value = kDefaultWorkspaceSymbol;
  if (preview_ready_ && value_ == value)
    return;
  const bool changed = value_ != value;
  value_ = value;
  preview_ready_ = true;
  const auto glyph =
      winrt::to_hstring(value_.empty() && !compact_ ? std::string_view{"\uE8B7"}
                                                    : std::string_view{value_});
  preview_glyph_.Text(glyph);
  preview_glyph_.Foreground(context_.brushes.icon);
  const bool icon = IsFluentIcon(glyph);
  auto& font = icon ? symbol_font_ : emoji_font_;
  if (!font)
    font = media::FontFamily(
        winrt::to_hstring(icon ? kTokens.type.icon_family
                               : kTokens.workspace_picker.emoji_family));
  if (preview_glyph_.FontFamily() != font)
    preview_glyph_.FontFamily(font);
  if (tabs_)
    tabs_->Select(icon);
  if (changed && on_selection_changed)
    on_selection_changed();
}
void WorkspaceIconPicker::EnsurePopup() {
  if (flyout_)
    return;
  const auto& t = kTokens.workspace_picker;
  flyout_ = controls::Flyout();
  // Use the native popup window so the sidebar can be narrower than the picker.
  flyout_.ShouldConstrainToRootBounds(false);
  flyout_.AreOpenCloseAnimationsEnabled(false);
  const std::weak_ptr<int> weak = lifetime_;
  popup_opened_ =
      flyout_.Opened(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
        if (!weak.expired() && flyout_.IsOpen()) {
          if (tabs_->ShowsIcons())
            (void)grids_[1].Focus(xaml::FocusState::Programmatic);
          else
            (void)search_.Focus(xaml::FocusState::Programmatic);
        }
      });
  popup_closed_ =
      flyout_.Closed(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
        if (!weak.expired() && !flyout_.IsOpen()) {
          popup_active_ = false;
          context_.hover_changed();
          if (on_close)
            on_close();
        }
      });
  if (remove_label_.empty())
    remove_label_ = NativeText(UiText::kWorkspaceRemoveIcon);
  tabs_ = std::make_unique<WorkspacePickerTabs>(context_, allow_empty_,
                                                icons_only_, [this] {
                                                  SetValue({});
                                                  if (!keep_open_on_selection_)
                                                    flyout_.Hide();
                                                });
  tabs_->SetText(labels_[4], labels_[3], remove_label_);
  search_ = controls::TextBox();
  BindInterfaceFont(search_, InterfaceFontDefault::kSystem);
  search_.PlaceholderText(labels_[2]);
  SetToolTip(search_, labels_[5]);
  // One search field serves both tabs, between the tab strip and the pages.
  search_.Margin({0, 0, 0, t.gap});
  tabs_->Root().Children().InsertAt(1, search_);
  const auto item_template =
      xaml::Markup::XamlReader::Load(
          LR"(<DataTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"><TextBlock HorizontalAlignment="Center" VerticalAlignment="Center" IsHitTestVisible="False" /></DataTemplate>)")
          .as<xaml::DataTemplate>();
  emojis_ = winrt::single_threaded_observable_vector<IInspectable>();
  icons_ = winrt::single_threaded_observable_vector<IInspectable>();
  if (!symbol_font_)
    symbol_font_ =
        media::FontFamily(winrt::to_hstring(kTokens.type.icon_family));
  if (!emoji_font_)
    emoji_font_ = media::FontFamily(winrt::to_hstring(t.emoji_family));
  boxed_.reserve(kWorkspaceSymbols.size() + 1);
  for (std::size_t i = 0; i <= kWorkspaceSymbols.size(); ++i)
    boxed_.push_back(winrt::box_value(static_cast<std::uint32_t>(i)));
  realize_ = [this, weak = std::weak_ptr<int>(lifetime_)](
                 const controls::ListViewBase& sender,
                 const controls::ContainerContentChangingEventArgs& args) {
    if (weak.expired() || args.InRecycleQueue())
      return;
    const auto index = winrt::unbox_value<std::uint32_t>(args.Item());
    if (index > kWorkspaceSymbols.size())
      return;
    const bool typed = index == kWorkspaceSymbols.size();
    const WorkspaceSymbol symbol = typed
                                       ? WorkspaceSymbol{typed_, typed_, false}
                                       : kWorkspaceSymbols[index];
    const auto container = args.ItemContainer();
    container.Width(kTokens.workspace_picker.cell_size);
    container.Height(kTokens.workspace_picker.cell_size);
    container.AllowFocusOnInteraction(false);
    container.IsTabStop(grids_[1] == sender ? tabs_->ShowsIcons()
                                            : !tabs_->ShowsIcons());
    container.Padding(UniformThickness(0));
    container.Margin(UniformThickness(0));
    const auto glyph =
        container.ContentTemplateRoot().try_as<controls::TextBlock>();
    if (!glyph) {
      if (args.Phase() < 2)
        args.RegisterUpdateCallback(args.Phase() + 1, realize_);
      return;
    }
    glyph.Text(winrt::to_hstring(symbol.value));
    glyph.FontSize(kTokens.workspace_picker.icon_size);
    glyph.Foreground(context_.brushes.icon);
    glyph.FontFamily(symbol.icon ? symbol_font_ : emoji_font_);
    glyph.IsHitTestVisible(false);
    glyph.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    glyph.VerticalAlignment(xaml::VerticalAlignment::Center);
    Accessible(container, winrt::to_hstring(symbol.label));
    controls::ToolTipService::SetToolTip(
        container, winrt::box_value(winrt::to_hstring(symbol.label)));
    args.Handled(true);
  };
  for (std::size_t i = 0; i < grids_.size(); ++i) {
    auto& grid = grids_[i];
    grid = controls::GridView();
    grid.MaxHeight(t.max_height);
    grid.SelectionMode(controls::ListViewSelectionMode::None);
    grid.IsItemClickEnabled(true);
    grid.AllowFocusOnInteraction(false);
    grid.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    grid.ItemTemplate(item_template);
    grid.ItemsSource(i ? icons_ : emojis_);
    containers_[i] =
        grid.ContainerContentChanging(winrt::auto_revoke, realize_);
    selected_[i] = grid.ItemClick(
        winrt::auto_revoke,
        [this](auto&&, const controls::ItemClickEventArgs& args) {
          const auto index =
              winrt::unbox_value<std::uint32_t>(args.ClickedItem());
          if (index > kWorkspaceSymbols.size())
            return;
          SetValue(index == kWorkspaceSymbols.size()
                       ? std::string_view{typed_}
                       : kWorkspaceSymbols[index].value);
          if (!keep_open_on_selection_)
            flyout_.Hide();
        });
    tabs_->Page(i != 0).Children().Append(grid);
  }
  tabs_->on_change = [this](bool icons_selected) {
    RefreshPageFocus(icons_selected);
  };
  flyout_.Content(tabs_->Root());
  searched_ = search_.TextChanged(winrt::auto_revoke,
                                  [this](auto&&, auto&&) { Filter(); });
  preview_ready_ = false;
  SetValue(value_);
  RefreshPageFocus(tabs_->ShowsIcons());
  Filter();
}

void WorkspaceIconPicker::RefreshPageFocus(bool icons) {
  for (std::size_t i = 0; i < grids_.size(); ++i) {
    const auto& grid = grids_[i];
    const bool visible = (i != 0) == icons;
    grid.IsTabStop(visible);
    if (const auto panel = grid.ItemsPanelRoot())
      for (const auto& child : panel.Children())
        if (const auto item = child.try_as<controls::GridViewItem>())
          item.IsTabStop(visible);
  }
  if (!flyout_.IsOpen())
    return;
  const auto root = tabs_->Root().XamlRoot();
  if (!root)
    return;
  auto focus = xaml::Input::FocusManager::GetFocusedElement(root)
                   .try_as<xaml::DependencyObject>();
  while (focus) {
    if (focus == tabs_->Page(!icons)) {
      if (icons)
        (void)grids_[1].Focus(xaml::FocusState::Programmatic);
      else
        (void)search_.Focus(xaml::FocusState::Programmatic);
      break;
    }
    focus = media::VisualTreeHelper::GetParent(focus);
  }
}

namespace {
// A query offered as its own emoji: short, with no ASCII letters, digits or
// spaces, so a search word never becomes a Space icon.
bool TypedEmoji(std::string_view query) {
  constexpr std::size_t kLongestSequence = 35;  // ZWJ family sequences
  return !query.empty() && query.size() <= kLongestSequence &&
         std::ranges::none_of(query, [](unsigned char c) {
           return c < 0x80 && (std::isalnum(c) || std::isspace(c));
         });
}
}  // namespace

void WorkspaceIconPicker::Filter() {
  if (!emojis_)
    return;
  const auto query = winrt::to_string(search_.Text());
  if (filtered_once_ && query_ == query)
    return;
  filtered_once_ = true;
  query_ = query;
  filtered_.clear();
  filtered_icons_.clear();
  for (std::size_t i = 0; i < kWorkspaceSymbols.size(); ++i) {
    const auto& symbol = kWorkspaceSymbols[i];
    if (WorkspaceSymbolMatches(symbol, query))
      (symbol.icon ? filtered_icons_ : filtered_).push_back(boxed_[i]);
  }
  // An emoji the catalog lacks still reaches the picker through the search.
  typed_.clear();
  if (filtered_.empty() && TypedEmoji(query)) {
    typed_ = query;
    filtered_.push_back(boxed_.back());
  }
  if (!icons_only_)
    emojis_.ReplaceAll(filtered_);
  icons_.ReplaceAll(filtered_icons_);
}
}  // namespace kr::win
