#include "suggestion_list.hpp"

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Core.h>

#include <algorithm>
#include <limits>
#include <utility>

#include "krypton/ui/platform/platform.hpp"

namespace kr::win {
namespace {

constexpr auto kNoSuggestion = std::numeric_limits<std::size_t>::max();
Disposition ClickDisposition() {
  const auto down = [](winrt::Windows::System::VirtualKey key) {
    return (winrt::Microsoft::UI::Input::InputKeyboardSource::
                GetKeyStateForCurrentThread(key) &
            winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) !=
           winrt::Windows::UI::Core::CoreVirtualKeyStates::None;
  };
  const bool control = down(winrt::Windows::System::VirtualKey::Control);
  const bool shift = down(winrt::Windows::System::VirtualKey::Shift);
  return control
             ? (shift ? Disposition::kNewTab : Disposition::kNewBackgroundTab)
         : shift ? Disposition::kNewWindow
                 : Disposition::kCurrentTab;
}

std::wstring_view SuggestionGlyph(SuggestionKind kind) noexcept {
  switch (kind) {
    case SuggestionKind::kHistory:
      return L"\uE81C";
    case SuggestionKind::kBookmark:
      return L"\uE734";
    case SuggestionKind::kOpenTab:
      return L"\uE9E9";
    case SuggestionKind::kCommand:
      return L"\uE756";
    case SuggestionKind::kSearch:
    case SuggestionKind::kBang:
      return glyphs::kSearch;
    default:
      return glyphs::kGlobe;
  }
}

}  // namespace

struct SuggestionList::Row {
  IInspectable entry{nullptr};
  controls::Grid content{nullptr};
  std::unique_ptr<NativeButton> remove;
  xaml::UIElement::PointerEntered_revoker entered;
  xaml::UIElement::PointerExited_revoker exited;
  xaml::Input::PointerEventHandler remove_pressed{nullptr};
  // Clears a press that ended without a click, so a later programmatic
  // invoke isn't mistaken for that stale press.
  xaml::Input::PointerEventHandler remove_press_ended{nullptr};
  IInspectable pressed_entry{nullptr};
  std::uint64_t pressed_generation = 0;
  std::uint32_t pressed_request = 0;

  ~Row() {
    if (!remove_pressed)
      return;
    try {
      remove->control.RemoveHandler(xaml::UIElement::PointerPressedEvent(),
                                    winrt::box_value(remove_pressed));
      remove->control.RemoveHandler(xaml::UIElement::PointerCaptureLostEvent(),
                                    winrt::box_value(remove_press_ended));
      remove->control.RemoveHandler(xaml::UIElement::PointerCanceledEvent(),
                                    winrt::box_value(remove_press_ended));
    } catch (...) {
    }
  }
  controls::ListViewItem item{nullptr};
  controls::Image image{nullptr};
  controls::TextBlock glyph{nullptr};
  controls::RichTextBlock text{nullptr};
  // Trailing "Switch to Tab" label and arrow chip for open-tab rows.
  controls::StackPanel action{nullptr};
  controls::TextBlock action_text{nullptr};
  controls::TextBlock action_glyph{nullptr};
  struct StyledRun {
    xaml::Documents::Run run{nullptr};
    Flags<SuggestionTextStyle> style;
    bool secondary = false;
  };
  xaml::Documents::Paragraph paragraph{nullptr};
  std::vector<StyledRun> runs;
  std::uint64_t text_revision = 0;
  bool rich_image = false;
  SuggestionKind kind = SuggestionKind::kUrl;
  bool has_glyph = false;

  Row(ViewContext& context,
      const controls::ListViewItem& container,
      const controls::Grid& content)
      : content(content), item(container) {
    const auto& tokens = kTokens.overlay;
    item.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    item.IsTabStop(false);
    item.MinHeight(tokens.row_height);
    item.Padding({tokens.row_padding_inline, tokens.row_padding_block,
                  tokens.row_padding_inline, tokens.row_padding_block});
    item.BorderThickness(UniformThickness(tokens.row_border_width));
    item.BorderBrush(context.brushes.transparent);
    item.CornerRadius(UniformCorners(tokens.row_radius));
    AddColumn(content, 0, xaml::GridUnitType::Auto);
    AddColumn(content, 1, xaml::GridUnitType::Star);
    AddColumn(content, 0, xaml::GridUnitType::Auto);
    AddColumn(content, 0, xaml::GridUnitType::Auto);
    const auto icon_host =
        content.FindName(L"SuggestionIcon").as<controls::Border>();
    icon_host.Padding(UniformThickness(tokens.icon_padding));
    icon_host.CornerRadius(UniformCorners(tokens.icon_radius));
    icon_host.Margin({0, 0, tokens.icon_gap, 0});
    icon_host.VerticalAlignment(xaml::VerticalAlignment::Center);
    icon_host.Width(tokens.rich_image_size + tokens.icon_padding * 2);
    image = content.FindName(L"SuggestionImage").as<controls::Image>();
    image.Width(kTokens.spacing.icon_size);
    image.Height(kTokens.spacing.icon_size);
    image.Stretch(media::Stretch::Uniform);
    glyph = content.FindName(L"SuggestionGlyph").as<controls::TextBlock>();
    glyph.FontFamily(
        media::FontFamily(winrt::to_hstring(kTokens.type.icon_family)));
    glyph.FontSize(kTokens.spacing.icon_size);
    glyph.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    glyph.VerticalAlignment(xaml::VerticalAlignment::Center);
    text = content.FindName(L"SuggestionText").as<controls::RichTextBlock>();
    text.FontFamily(media::FontFamily(winrt::to_hstring(kTokens.type.family)));
    text.FontSize(kTokens.type.size);
    text.FontWeight(kMedium);
    text.TextWrapping(xaml::TextWrapping::Wrap);
    text.MaxLines(1);
    text.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    text.IsTextSelectionEnabled(false);
    text.VerticalAlignment(xaml::VerticalAlignment::Center);
    paragraph = text.Blocks().GetAt(0).as<xaml::Documents::Paragraph>();
    paragraph.Margin(UniformThickness(0));
    paragraph.Inlines().Clear();
    action = content.FindName(L"SuggestionAction").as<controls::StackPanel>();
    action.Spacing(tokens.action_gap);
    action.Margin({tokens.icon_gap, 0, 0, 0});
    action.VerticalAlignment(xaml::VerticalAlignment::Center);
    action.Visibility(xaml::Visibility::Collapsed);
    action_text =
        content.FindName(L"SuggestionActionText").as<controls::TextBlock>();
    action_text.FontFamily(
        media::FontFamily(winrt::to_hstring(kTokens.type.family)));
    action_text.FontSize(kTokens.type.size_small);
    action_text.FontWeight(kSemiBold);
    action_text.VerticalAlignment(xaml::VerticalAlignment::Center);
    const auto chip =
        content.FindName(L"SuggestionActionChip").as<controls::Border>();
    chip.Width(tokens.action_chip_size);
    chip.Height(tokens.action_chip_size);
    chip.CornerRadius(UniformCorners(tokens.action_chip_radius));
    chip.Background(context.brushes.pill);
    chip.VerticalAlignment(xaml::VerticalAlignment::Center);
    action_glyph =
        content.FindName(L"SuggestionActionGlyph").as<controls::TextBlock>();
    action_glyph.FontFamily(
        media::FontFamily(winrt::to_hstring(kTokens.type.icon_family)));
    action_glyph.FontSize(tokens.action_glyph_size);
    action_glyph.Text(L"\uE72A");  // Forward arrow
    action_glyph.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    action_glyph.VerticalAlignment(xaml::VerticalAlignment::Center);
  }
};

SuggestionList::SuggestionList(ViewContext& context) : context_(context) {
  list_.IsItemClickEnabled(true);
  list_.SelectionMode(controls::ListViewSelectionMode::Single);
  list_.IsTabStop(false);
  list_.Background(context.brushes.transparent);
  list_.BorderThickness(UniformThickness(0));
  list_.Padding(UniformThickness(0));
  controls::ScrollViewer::SetHorizontalScrollBarVisibility(
      list_, controls::ScrollBarVisibility::Disabled);
  controls::ScrollViewer::SetVerticalScrollBarVisibility(
      list_, controls::ScrollBarVisibility::Hidden);
  const auto set = [&](std::wstring_view key, const auto& brush) {
    list_.Resources().Insert(winrt::box_value(winrt::hstring(key)), brush);
  };
  set(L"ListViewItemBackgroundPointerOver", context.brushes.search_hover);
  set(L"ListViewItemBackgroundPressed", context.brushes.search_hover);
  set(L"ListViewItemBackgroundSelected", context.brushes.search_selected);
  set(L"ListViewItemBackgroundSelectedPointerOver",
      context.brushes.search_selected);
  set(L"ListViewItemBackgroundSelectedPressed",
      context.brushes.search_selected);
  clicked_ = list_.ItemClick(
      winrt::auto_revoke,
      [this](auto&&, const controls::ItemClickEventArgs& args) {
        std::uint32_t index = 0;
        if (list_.Items().IndexOf(args.ClickedItem(), index) &&
            index < records_.size())
          context_.delegate.OnSuggestionChosen(index, ClickDisposition());
      });

  // WinUI owns the containers and template roots. Only realized rows get
  pointer_released_ = list_.PointerReleased(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        const auto point = args.GetCurrentPoint(list_);
        if (point.Properties().PointerUpdateKind() !=
            winrt::Microsoft::UI::Input::PointerUpdateKind::
                MiddleButtonReleased)
          return;
        auto source = args.OriginalSource().try_as<xaml::DependencyObject>();
        while (source && !source.try_as<controls::ListViewItem>()) {
          if (source.try_as<controls::Button>())
            return;
          source = media::VisualTreeHelper::GetParent(source);
        }
        if (!source)
          return;
        const auto index = list_.IndexFromContainer(source);
        if (index >= 0 && static_cast<std::size_t>(index) < records_.size()) {
          context_.delegate.OnSuggestionChosen(static_cast<std::size_t>(index),
                                               Disposition::kNewBackgroundTab);
          args.Handled(true);
        }
      });

  // WinUI owns the containers and template roots. Only realized rows get
  // native controls, and recycling keeps their brushes and text elements.
  list_.ItemTemplate(xaml::Markup::XamlReader::Load(LR"(
    <DataTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
                  xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
      <Grid>
        <Border x:Name="SuggestionIcon">
          <Grid>
            <Image x:Name="SuggestionImage"/>
            <TextBlock x:Name="SuggestionGlyph"/>
          </Grid>
        </Border>
        <RichTextBlock x:Name="SuggestionText" Grid.Column="1">
          <Paragraph><Run/><Run/><Run/></Paragraph>
        </RichTextBlock>
        <StackPanel x:Name="SuggestionAction" Grid.Column="2"
                    Orientation="Horizontal">
          <TextBlock x:Name="SuggestionActionText"/>
          <Border x:Name="SuggestionActionChip">
            <TextBlock x:Name="SuggestionActionGlyph"/>
          </Border>
        </StackPanel>
      </Grid>
    </DataTemplate>)")
                         .as<xaml::DataTemplate>());
  realize_ = [this, weak = std::weak_ptr<int>(lifetime_)](
                 const controls::ListViewBase&,
                 const controls::ContainerContentChangingEventArgs& args) {
    if (weak.expired())
      return;
    try {
      const auto container = args.ItemContainer().as<controls::ListViewItem>();
      const auto key = winrt::get_abi(container);
      if (args.InRecycleQueue()) {
        if (const auto found = rows_.find(key); found != rows_.end()) {
          found->second->entry = nullptr;
          found->second->pressed_entry = nullptr;
          if (found->second->remove)
            found->second->remove->control.Visibility(
                xaml::Visibility::Collapsed);
          found->second->image.Source(nullptr);
        }
        return;
      }
      const auto content =
          container.ContentTemplateRoot().try_as<controls::Grid>();
      if (!content) {
        if (args.Phase() < 2)
          args.RegisterUpdateCallback(args.Phase() + 1, realize_);
        return;
      }
      auto& row = rows_[key];
      if (!row || row->content != content) {
        row = std::make_unique<Row>(context_, container, content);
        const auto hover = [this, weak](auto&&, auto&&) {
          if (!weak.expired())
            context_.hover_changed();
        };
        row->entered = container.PointerEntered(winrt::auto_revoke, hover);
        row->exited = container.PointerExited(winrt::auto_revoke, hover);
      }
      row->entry = args.Item();
      UpdateRow(*row);
      args.Handled(true);
    } catch (...) {
      platform::WriteDefaultLog(LogLevel::kWarning,
                                "Could not realize a search suggestion");
    }
  };
  containers_ = list_.ContainerContentChanging(winrt::auto_revoke, realize_);
}

SuggestionList::~SuggestionList() {
  lifetime_.reset();
  pointer_released_.revoke();
  clicked_.revoke();
  containers_.revoke();
}

void SuggestionList::UpdateRow(Row& row) {
  const auto index = ResolveRow(row);
  if (index >= records_.size())
    return;
  const auto& record = records_[index];
  if (row.text_revision != record.text_revision) {
    row.paragraph.Inlines().Clear();
    row.runs.clear();
    const auto append = [&](const winrt::hstring& text,
                            std::span<const SuggestionClassification> styles,
                            bool secondary) {
      const auto add = [&](std::uint32_t first, std::uint32_t last,
                           Flags<SuggestionTextStyle> style) {
        xaml::Documents::Run run;
        run.Text(winrt::hstring{
            std::wstring_view{text.c_str() + first, last - first}});
        run.FontWeight(style.Has(SuggestionTextStyle::kMatch) ? kBold
                                                              : kMedium);
        if (style.Has(SuggestionTextStyle::kToolbelt))
          run.FontSize(kTokens.type.size_small);
        row.paragraph.Inlines().Append(run);
        row.runs.push_back({run, style, secondary});
      };
      if (styles.empty()) {
        add(0, text.size(), {});
      } else {
        for (std::size_t i = 0; i < styles.size(); ++i)
          add(styles[i].offset,
              i + 1 < styles.size() ? styles[i + 1].offset : text.size(),
              styles[i].style);
      }
    };
    append(record.title, record.contents_class, false);
    // An open tab's description is its trailing action label instead.
    if (!record.detail.empty() && !record.tab_switch) {
      append(winrt::to_hstring(kTokens.overlay.description_separator), {},
             true);
      append(record.detail, record.description_class, true);
    }
    if (record.tab_switch && row.action_text.Text() != record.detail)
      row.action_text.Text(record.detail);
    row.text_revision = record.text_revision;
    xaml::Automation::AutomationProperties::SetName(
        row.item, record.tab_switch && !record.detail.empty()
                      ? record.title + L", " + record.detail
                      : record.title);
  }
  const auto action_visibility = record.tab_switch
                                     ? xaml::Visibility::Visible
                                     : xaml::Visibility::Collapsed;
  if (row.action.Visibility() != action_visibility)
    row.action.Visibility(action_visibility);
  if (row.rich_image != record.rich_image) {
    const auto size = record.rich_image ? kTokens.overlay.rich_image_size
                                        : kTokens.spacing.icon_size;
    row.image.Width(size);
    row.image.Height(size);
    row.rich_image = record.rich_image;
  }
  if (!row.has_glyph || row.kind != record.kind) {
    row.kind = record.kind;
    row.has_glyph = true;
    row.glyph.Text(winrt::hstring(SuggestionGlyph(record.kind)));
  }
  if (row.image.Source() != record.bitmap)
    row.image.Source(record.bitmap);
  const auto image_visibility =
      record.bitmap ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
  const auto glyph_visibility =
      record.bitmap ? xaml::Visibility::Collapsed : xaml::Visibility::Visible;
  if (row.image.Visibility() != image_visibility)
    row.image.Visibility(image_visibility);
  if (row.glyph.Visibility() != glyph_visibility)
    row.glyph.Visibility(glyph_visibility);
  const auto& foreground = record.selected
                               ? context_.brushes.search_selected_text
                               : context_.brushes.search_text;
  if (row.text.Foreground() != foreground)
    row.text.Foreground(foreground);
  if (row.glyph.Foreground() != foreground)
    row.glyph.Foreground(foreground);
  const auto& detail = record.selected ? context_.brushes.search_selected_text
                                       : context_.brushes.search_description;
  if (row.action_text.Foreground() != detail)
    row.action_text.Foreground(detail);
  if (row.action_glyph.Foreground() != foreground)
    row.action_glyph.Foreground(foreground);
  for (const auto& span : row.runs) {
    const auto brush =
        !record.selected && span.style.Has(SuggestionTextStyle::kUrl)
            ? context_.brushes.search_url
        : span.secondary || span.style.Has(SuggestionTextStyle::kDim)
            ? detail
            : foreground;
    if (span.run.Foreground() != brush)
      span.run.Foreground(brush);
  }
  UpdateRemove(row, record);
}

std::size_t SuggestionList::ResolveRow(const Row& row) const {
  std::uint32_t index = 0;
  return row.entry && list_.Items().IndexOf(row.entry, index) ? index
                                                              : kNoSuggestion;
}

void SuggestionList::SetText(const winrt::hstring& name,
                             const winrt::hstring& tooltip) {
  if (remove_name_ == name && remove_tooltip_ == tooltip)
    return;
  remove_name_ = name;
  remove_tooltip_ = tooltip;
  for (auto& [key, row] : rows_) {
    if (row->remove) {
      SetButtonText(*row->remove, remove_name_);
      controls::ToolTipService::SetToolTip(row->remove->control,
                                           winrt::box_value(remove_tooltip_));
    }
  }
}

void SuggestionList::RefreshHover() {
  for (auto& [key, row] : rows_) {
    const auto index = ResolveRow(*row);
    if (index < records_.size() && (records_[index].deletable || row->remove))
      UpdateRemove(*row, records_[index]);
  }
}

void SuggestionList::UpdateRemove(Row& row, const Record& record) {
  const bool visible = generation_ && record.deletable &&
                       context_.delegate.CanRemoveSuggestion() &&
                       (record.selected || context_.pointer_over(row.item));
  if (visible && !row.remove) {
    row.remove = IconButton(context_.brushes, glyphs::kClose, remove_name_,
                            [this, &row] { Remove(row); });
    const auto button = row.remove->control;
    button.IsTabStop(false);
    button.AllowFocusOnInteraction(false);
    button.Width(kTokens.overlay.action_chip_size);
    button.Height(kTokens.overlay.action_chip_size);
    button.CornerRadius(UniformCorners(kTokens.overlay.action_chip_radius));
    button.Margin({kTokens.overlay.icon_gap, 0, 0, 0});
    row.remove->glyph.FontSize(kTokens.overlay.action_glyph_size);
    controls::ToolTipService::SetToolTip(button,
                                         winrt::box_value(remove_tooltip_));
    row.remove_pressed = xaml::Input::PointerEventHandler(
        [this, &row](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
          if (!args.GetCurrentPoint(row.remove->control)
                   .Properties()
                   .IsLeftButtonPressed())
            return;
          row.pressed_entry = row.entry;
          row.pressed_request = request_;
          row.pressed_generation = generation_;
          args.Handled(true);
        });
    button.AddHandler(xaml::UIElement::PointerPressedEvent(),
                      winrt::box_value(row.remove_pressed), true);
    // A click is raised on release before capture is lost, so clearing here
    // never drops the press's own click.
    row.remove_press_ended = xaml::Input::PointerEventHandler(
        [&row](auto&&, auto&&) { row.pressed_entry = nullptr; });
    button.AddHandler(xaml::UIElement::PointerCaptureLostEvent(),
                      winrt::box_value(row.remove_press_ended), true);
    button.AddHandler(xaml::UIElement::PointerCanceledEvent(),
                      winrt::box_value(row.remove_press_ended), true);
    row.remove->right_tapped = button.RightTapped(
        winrt::auto_revoke,
        [](auto&&, const auto& args) { args.Handled(true); });
    controls::Grid::SetColumn(button, 3);
    row.content.Children().Append(button);
  }
  if (!row.remove)
    return;
  const auto visibility =
      visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
  if (row.remove->control.Visibility() != visibility)
    row.remove->control.Visibility(visibility);
  const auto& foreground = record.selected
                               ? context_.brushes.search_selected_text
                               : context_.brushes.search_text;
  if (row.remove->glyph.Foreground() != foreground)
    row.remove->glyph.Foreground(foreground);
}

void SuggestionList::Remove(Row& row) {
  // A pointer press on a recycled or republished result cannot remove the
  // result that took its place. The delegated call also checks the live edit.
  const auto pressed = std::exchange(row.pressed_entry, nullptr);
  if (pressed && (pressed != row.entry || row.pressed_request != request_ ||
                  row.pressed_generation != generation_))
    return;
  const auto index = ResolveRow(row);
  if (index >= records_.size() || !records_[index].deletable)
    return;
  removing_ = index;
  if (!context_.delegate.OnSuggestionRemoved(request_, generation_, index))
    removing_.reset();
}

void SuggestionList::ReconcileRemoved(
    std::span<const SuggestionVm> suggestions) {
  const auto removed = std::exchange(removing_, std::nullopt);
  if (!removed || *removed >= records_.size() ||
      suggestions.size() + 1 != records_.size())
    return;
  for (std::size_t i = 0; i < suggestions.size(); ++i) {
    const auto& before = records_[i + (i >= *removed)];
    const auto& after = suggestions[i];
    if (before.contents != after.contents ||
        before.description != after.description || before.kind != after.kind ||
        before.tab_switch != after.tab_switch)
      return;
  }
  records_.erase(records_.begin() + *removed);
  list_.Items().RemoveAt(static_cast<std::uint32_t>(*removed));
}

void SuggestionList::Render(std::span<const SuggestionVm> suggestions,
                            int selected,
                            const ImageStore* images,
                            std::uint32_t request,
                            std::uint64_t generation) {
  if (request != request_)
    removing_.reset();
  else if (generation != generation_)
    ReconcileRemoved(suggestions);
  request_ = request;
  generation_ = generation;
  records_.resize(suggestions.size());
  const int selection =
      selected >= 0 && static_cast<std::size_t>(selected) < suggestions.size()
          ? selected
          : -1;
  for (std::size_t index = 0; index < suggestions.size(); ++index) {
    auto& record = records_[index];
    const auto& suggestion = suggestions[index];
    const bool text_changed =
        record.text_revision == 0 || record.contents != suggestion.contents ||
        record.description != suggestion.description ||
        !std::ranges::equal(record.contents_class, suggestion.contents_class) ||
        !std::ranges::equal(record.description_class,
                            suggestion.description_class) ||
        record.tab_switch != suggestion.tab_switch;
    if (text_changed) {
      record.contents_class.assign(suggestion.contents_class.begin(),
                                   suggestion.contents_class.end());
      record.description_class.assign(suggestion.description_class.begin(),
                                      suggestion.description_class.end());
      record.text_revision = ++text_revision_;
    }
    if (!record.item)
      record.item = winrt::box_value(++next_item_);
    if (record.contents != suggestion.contents) {
      record.contents = suggestion.contents;
      record.title = winrt::to_hstring(suggestion.contents);
    }
    if (record.description != suggestion.description) {
      record.description = suggestion.description;
      record.detail = winrt::to_hstring(suggestion.description);
    }
    record.kind = suggestion.kind;
    record.rich_image = suggestion.rich_image;
    record.tab_switch = suggestion.tab_switch;
    record.deletable = suggestion.deletable;
    record.selected = static_cast<int>(index) == selection;
    record.bitmap = context_.images.Get(suggestion.icon, images);
  }
  const auto items = list_.Items();
  while (items.Size() > records_.size())
    items.RemoveAtEnd();
  while (items.Size() < records_.size())
    items.Append(records_[items.Size()].item);
  for (const auto& [key, row] : rows_)
    UpdateRow(*row);
  const auto visibility = suggestions.empty() ? xaml::Visibility::Collapsed
                                              : xaml::Visibility::Visible;
  if (list_.Visibility() != visibility)
    list_.Visibility(visibility);
  if (list_.SelectedIndex() != selection) {
    list_.SelectedIndex(selection);
    if (selection >= 0)
      list_.ScrollIntoView(records_[selection].item);
  }
}

void SuggestionList::ClearImages() {
  for (auto& record : records_)
    record.bitmap = nullptr;
  for (const auto& [key, row] : rows_)
    if (row->image.Source())
      row->image.Source(nullptr);
}

}  // namespace kr::win
