#include "settings_containers.hpp"

#include <windows.h>
#include <winrt/Microsoft.UI.Input.h>

#include <algorithm>
#include <array>
#include <utility>

#include "icon_view.hpp"
#include "krypton/ui/design/containers.generated.hpp"
#include "krypton/ui/presentation/settings.hpp"
#include "native_appearance.hpp"
#include "native_typography.hpp"
#include "settings_style.hpp"

namespace kr::win {
namespace {

const auto& kContainer = design::kContainerTokens.containers;
constexpr std::array kColors{
    UiText::kContainerBlue,   UiText::kContainerTurquoise,
    UiText::kContainerGreen,  UiText::kContainerYellow,
    UiText::kContainerOrange, UiText::kContainerRed,
    UiText::kContainerPink,   UiText::kContainerPurple};
constexpr std::array kIcons{
    UiText::kContainerPersonal, UiText::kContainerWork,
    UiText::kContainerShopping, UiText::kContainerSocial,
    UiText::kContainerEvents,   UiText::kContainerBanking,
    UiText::kContainerStar,     UiText::kContainerTravel,
    UiText::kContainerSchool,   UiText::kContainerPrivate,
    UiText::kContainerMessaging};
constexpr std::array kLabels{
    UiText::kContainerAdd,    UiText::kContainerEdit,
    UiText::kContainerDelete, UiText::kContainerDeleteHelp,
    UiText::kContainerName,   UiText::kContainerIcon,
    UiText::kContainerColor,  UiText::kContainerDefaultMarkers,
    UiText::kContainerMoveUp, UiText::kContainerMoveDown,
    UiText::kContainerError,  UiText::kWorkspaceCancel,
    UiText::kWorkspaceSave};

}  // namespace

struct SettingsContainers::Row {
  std::string id;
  controls::Grid root;
  controls::TextBlock name, icon;
  controls::Border swatch;
  controls::Border drag;
  controls::Button edit, remove;
  media::SolidColorBrush color;
  controls::Button::Click_revoker edit_clicked, remove_clicked;
  xaml::UIElement::PreviewKeyDown_revoker key;
  xaml::UIElement::PointerPressed_revoker pressed;
  xaml::UIElement::PointerReleased_revoker released;
  xaml::UIElement::PointerCaptureLost_revoker lost;
  xaml::UIElement::PointerCanceled_revoker canceled;
};

SettingsContainers::SettingsContainers(ViewContext& context,
                                       const SettingsStyle& style)
    : context_(context), style_(style) {
  root_.Spacing(kTokens.settings.section_gap);
  card_.Spacing(kContainer.row_gap);
  rows_.Spacing(kContainer.row_gap);
  card_.Children().Append(rows_);
  card_.Children().Append(add_);
  root_.Children().Append(style.Card(card_));
  controls::Grid marker_row;
  AddColumn(marker_row, 1, xaml::GridUnitType::Star);
  AddColumn(marker_row, 0, xaml::GridUnitType::Auto);
  const auto& settings = kTokens.settings;
  marker_row.ColumnSpacing(settings.row_inset);
  marker_row.Padding({settings.row_inset, settings.row_padding,
                      settings.row_inset, settings.row_padding});
  marker_label_ = Label(L"", settings.body_size);
  marker_label_.TextWrapping(xaml::TextWrapping::Wrap);
  marker_label_.VerticalAlignment(xaml::VerticalAlignment::Center);
  marker_label_.Foreground(style.text);
  style.Toggle(markers_);
  controls::Grid::SetColumn(markers_, 1);
  marker_row.Children().Append(marker_label_);
  marker_row.Children().Append(markers_);
  root_.Children().Append(style.Card(marker_row));
  dark_ink_.Color(NativeColor(Color{kContainer.dark_swatch_ink}));
  light_ink_.Color(NativeColor(Color{kContainer.light_swatch_ink}));
  add_.AllowFocusOnInteraction(false);
  add_click_ = add_.Click(winrt::auto_revoke,
                          [this](auto&&, auto&&) { OpenEditor({}, false); });
  markers_changed_ =
      markers_.Toggled(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!syncing_)
          context_.delegate.OnDefaultContainerMarkersChanged(markers_.IsOn());
      });
}

SettingsContainers::~SettingsContainers() {
  lifetime_.reset();
  CancelDrag();
}

std::unique_ptr<SettingsContainers::Row> SettingsContainers::MakeRow(
    const std::string& id) {
  auto row = std::make_unique<Row>();
  row->id = id;
  row->root.ColumnSpacing(kContainer.row_gap);
  for (int i = 0; i < 5; ++i)
    AddColumn(row->root, i == 2 ? 1 : 0,
              i == 2 ? xaml::GridUnitType::Star : xaml::GridUnitType::Auto);
  row->swatch.Width(kContainer.swatch_size);
  row->swatch.Height(kContainer.swatch_size);
  SetChromeCorners(row->swatch, UniformCorners(kContainer.swatch_radius));
  row->swatch.Background(row->color);
  row->icon = Glyph(L"", kContainer.glyph_size);
  row->icon.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  row->icon.VerticalAlignment(xaml::VerticalAlignment::Center);
  row->swatch.Child(row->icon);
  row->name = Label(L"", kTokens.settings.body_size);
  row->name.VerticalAlignment(xaml::VerticalAlignment::Center);
  row->name.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  row->drag.Background(context_.brushes.transparent);
  row->drag.Width(kContainer.swatch_size);
  row->drag.MinHeight(kContainer.swatch_size);
  const auto handle = Glyph(L"\uE76F", kContainer.glyph_size);
  handle.Foreground(style_.secondary);
  row->drag.Child(handle);
  const auto edit_icon =
      context_.icons.Path(IconRole::kEdit, kContainer.glyph_size);
  const auto delete_icon =
      context_.icons.Path(IconRole::kDelete, kContainer.glyph_size);
  edit_icon.Foreground(style_.text);
  delete_icon.Foreground(style_.text);
  row->edit.Content(edit_icon);
  row->remove.Content(delete_icon);
  for (const auto& button : {row->edit, row->remove})
    button.AllowFocusOnInteraction(false);
  const std::array<xaml::FrameworkElement, 5> columns{
      row->drag, row->swatch, row->name, row->edit, row->remove};
  for (std::uint32_t i = 0; i < columns.size(); ++i) {
    controls::Grid::SetColumn(columns[i], static_cast<int>(i));
    row->root.Children().Append(columns[i]);
  }
  auto* target = row.get();
  row->edit_clicked = row->edit.Click(
      winrt::auto_revoke,
      [this, target](auto&&, auto&&) { OpenEditor(target->id, false); });
  row->remove_clicked = row->remove.Click(
      winrt::auto_revoke,
      [this, target](auto&&, auto&&) { OpenEditor(target->id, true); });
  row->key = row->root.PreviewKeyDown(
      winrt::auto_revoke,
      [this, target](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
        using winrt::Windows::System::VirtualKey;
        if (args.Key() == VirtualKey::Escape && dragging_) {
          CancelDrag();
          args.Handled(true);
        } else if (GetKeyState(VK_MENU) < 0 &&
                   (args.Key() == VirtualKey::Up ||
                    args.Key() == VirtualKey::Down)) {
          Move(target->id, args.Key() == VirtualKey::Up ? -1 : 1);
          args.Handled(true);
        }
      });
  row->pressed = row->drag.PointerPressed(
      winrt::auto_revoke,
      [this, target](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        if (!args.GetCurrentPoint(target->drag)
                 .Properties()
                 .IsLeftButtonPressed())
          return;
        CancelDrag();
        if (target->drag.CapturePointer(args.Pointer())) {
          dragging_ = target;
          args.Handled(true);
        }
      });
  row->released = row->drag.PointerReleased(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        if (dragging_) {
          Drop(args);
          args.Handled(true);
        }
      });
  row->lost = row->drag.PointerCaptureLost(winrt::auto_revoke,
                                           [this, target](auto&&, auto&&) {
                                             if (dragging_ == target)
                                               dragging_ = nullptr;
                                             context_.hover_changed();
                                           });
  row->canceled = row->drag.PointerCanceled(
      winrt::auto_revoke, [this](auto&&, auto&&) { CancelDrag(); });
  return row;
}

void SettingsContainers::Render(ProfileId profile,
                                const ContainerCatalog& catalog,
                                UiTextView text,
                                bool show_markers,
                                bool editable,
                                bool refresh_text) {
  refresh_text |= text_.empty();
  if (refresh_text) {
    for (const auto label : kLabels)
      text_[label] = NativeText(label, text);
    for (const auto label : kColors)
      text_[label] = NativeText(label, text);
    for (const auto label : kIcons)
      text_[label] = NativeText(label, text);
    add_.Content(winrt::box_value(text_.at(UiText::kContainerAdd)));
    marker_label_.Text(text_.at(UiText::kContainerDefaultMarkers));
    Accessible(markers_, marker_label_.Text());
  }
  const auto label = [&](UiText id) { return text_.at(id); };
  syncing_ = true;
  markers_.IsEnabled(editable);
  markers_.IsOn(show_markers);
  syncing_ = false;
  if (profile_ != profile || catalog_ != catalog.entries) {
    CancelDrag();
    catalog_ = catalog.entries;
  }
  profile_ = profile;
  std::erase_if(realized_, [&](const auto& entry) {
    if (std::ranges::find(catalog_, entry.first, &Container::id) !=
        catalog_.end())
      return false;
    std::uint32_t index = 0;
    if (rows_.Children().IndexOf(entry.second->root, index))
      rows_.Children().RemoveAt(index);
    return true;
  });
  std::uint32_t index = 0;
  for (const auto& entry : catalog_) {
    auto& row = realized_[entry.id];
    const bool new_row = !row;
    if (new_row) {
      row = MakeRow(entry.id);
      rows_.Children().InsertAt(index, row->root);
    } else {
      std::uint32_t old = 0;
      if (rows_.Children().IndexOf(row->root, old) && old != index) {
        rows_.Children().RemoveAt(old);
        rows_.Children().InsertAt(index, row->root);
      }
    }
    const auto name = winrt::to_hstring(entry.name);
    if (row->name.Text() != name)
      row->name.Text(name);
    const auto glyph = winrt::to_hstring(ContainerGlyph(entry.icon));
    if (row->icon.Text() != glyph)
      row->icon.Text(glyph);
    const bool high_contrast = context_.brushes.high_contrast();
    const auto color =
        high_contrast ? style_.surface.Color() : NativeColor(entry.color);
    if (row->color.Color() != color)
      row->color.Color(color);
    const auto ink = high_contrast                             ? style_.text
                     : SettingsAccentUsesDarkText(entry.color) ? dark_ink_
                                                               : light_ink_;
    if (row->icon.Foreground() != ink)
      row->icon.Foreground(ink);
    if (new_row || refresh_text)
      for (const auto& [button, text_id] :
           {std::pair{row->edit, UiText::kContainerEdit},
            std::pair{row->remove, UiText::kContainerDelete}}) {
        const auto caption = label(text_id);
        Accessible(button, caption);
        SetToolTip(button, caption);
      }
    ++index;
  }
}

void SettingsContainers::Focus(UiText label) {
  const auto control = label == UiText::kContainerDefaultMarkers
                           ? markers_.as<controls::Control>()
                           : add_.as<controls::Control>();
  control.StartBringIntoView();
  control.Focus(xaml::FocusState::Programmatic);
}

void SettingsContainers::CancelDrag() {
  if (auto* row = std::exchange(dragging_, nullptr))
    row->drag.ReleasePointerCaptures();
}

void SettingsContainers::Move(std::string_view id, int offset) {
  const auto found = std::ranges::find(catalog_, id, &Container::id);
  if (found == catalog_.end())
    return;
  const auto destination = found - catalog_.begin() + offset;
  if (destination >= 0 &&
      static_cast<std::size_t>(destination) < catalog_.size())
    (void)context_.delegate.OnContainerEdited(
        ContainerEdit::kMove, profile_, *found,
        static_cast<std::size_t>(destination));
}

void SettingsContainers::Drop(const xaml::Input::PointerRoutedEventArgs& args) {
  const auto id = dragging_->id;
  const auto y = args.GetCurrentPoint(rows_).Position().Y;
  CancelDrag();
  const auto old = std::ranges::find(catalog_, id, &Container::id);
  if (old == catalog_.end() || y < 0 || y > rows_.ActualHeight())
    return;
  std::size_t index = 0;
  for (const auto& entry : catalog_) {
    if (entry.id == id)
      continue;
    const auto& root = realized_.at(entry.id)->root;
    const auto at = root.TransformToVisual(rows_).TransformPoint({0, 0});
    if (y < at.Y + root.ActualHeight() * 0.5)
      break;
    ++index;
  }
  if (index != static_cast<std::size_t>(old - catalog_.begin()))
    (void)context_.delegate.OnContainerEdited(ContainerEdit::kMove, profile_,
                                              *old, index);
}

void SettingsContainers::OpenEditor(const std::string& id, bool remove) {
  if (dialog_open_)
    return;
  const auto found = std::ranges::find(catalog_, id, &Container::id);
  if (!id.empty() && found == catalog_.end())
    return;
  Container draft = id.empty()
                        ? Container{.color = Color{kContainer.palette.front()}}
                        : *found;
  const auto label = [&](UiText value) { return text_.at(value); };
  dialog_ = controls::ContentDialog();
  dialog_.XamlRoot(root_.XamlRoot());
  dialog_.RequestedTheme(root_.ActualTheme());
  dialog_.FlowDirection(root_.FlowDirection());
  dialog_.Title(winrt::box_value(label(remove       ? UiText::kContainerDelete
                                       : id.empty() ? UiText::kContainerAdd
                                                    : UiText::kContainerEdit)));
  dialog_.PrimaryButtonText(
      label(remove ? UiText::kContainerDelete : UiText::kWorkspaceSave));
  dialog_.CloseButtonText(label(UiText::kWorkspaceCancel));
  dialog_.DefaultButton(remove ? controls::ContentDialogButton::Close
                               : controls::ContentDialogButton::Primary);
  controls::StackPanel form;
  form.Spacing(kContainer.row_gap);
  controls::TextBox name;
  controls::RadioButtons colors, icons;
  controls::TextBlock error = Label(L"", kTokens.settings.description_size);
  error.TextWrapping(xaml::TextWrapping::Wrap);
  if (remove) {
    auto description =
        Label(label(UiText::kContainerDeleteHelp), kTokens.settings.body_size);
    description.TextWrapping(xaml::TextWrapping::Wrap);
    form.Children().Append(description);
  } else {
    BindInterfaceFont(name, InterfaceFontDefault::kSettings);
    name.Header(winrt::box_value(label(UiText::kContainerName)));
    name.Text(winrt::to_hstring(draft.name));
    colors.Header(winrt::box_value(label(UiText::kContainerColor)));
    colors.MaxColumns(4);
    for (std::size_t i = 0; i < kColors.size(); ++i) {
      controls::Border swatch;
      swatch.Width(kContainer.swatch_size);
      swatch.Height(kContainer.swatch_size);
      SetChromeCorners(swatch, UniformCorners(kContainer.swatch_radius));
      swatch.Background(
          media::SolidColorBrush(NativeColor(Color{kContainer.palette[i]})));
      controls::RadioButton button;
      button.Content(swatch);
      Accessible(button, label(kColors[i]));
      SetToolTip(button, label(kColors[i]));
      colors.Items().Append(button);
      if (kContainer.palette[i] == draft.color.argb)
        colors.SelectedIndex(static_cast<int>(i));
    }
    icons.Header(winrt::box_value(label(UiText::kContainerIcon)));
    icons.MaxColumns(4);
    for (std::size_t i = 0; i < kIcons.size(); ++i) {
      controls::RadioButton button;
      button.Content(Glyph(
          winrt::to_hstring(ContainerGlyph(static_cast<ContainerIcon>(i))),
          kContainer.glyph_size));
      Accessible(button, label(kIcons[i]));
      SetToolTip(button, label(kIcons[i]));
      icons.Items().Append(button);
    }
    icons.SelectedIndex(static_cast<int>(draft.icon) <
                                static_cast<int>(kIcons.size())
                            ? static_cast<int>(draft.icon)
                            : 0);
    form.Children().Append(name);
    form.Children().Append(colors);
    form.Children().Append(icons);
  }
  form.Children().Append(error);
  dialog_.Content(form);
  const auto profile = profile_;
  const auto failed = label(UiText::kContainerError);
  const std::weak_ptr<int> weak = lifetime_;
  submitted_ = dialog_.PrimaryButtonClick(
      winrt::auto_revoke,
      [this, weak, profile, remove, draft = std::move(draft), name, colors,
       icons, error, failed](
          auto&&,
          const controls::ContentDialogButtonClickEventArgs& args) mutable {
        if (weak.expired()) {
          args.Cancel(true);
          return;
        }
        if (!remove) {
          draft.name = winrt::to_string(name.Text());
          if (colors.SelectedIndex() >= 0)
            draft.color = Color{
                kContainer
                    .palette[static_cast<std::size_t>(colors.SelectedIndex())]};
          if (icons.SelectedIndex() >= 0)
            draft.icon = static_cast<ContainerIcon>(icons.SelectedIndex());
        }
        const auto op = remove             ? ContainerEdit::kRemove
                        : draft.id.empty() ? ContainerEdit::kCreate
                                           : ContainerEdit::kUpdate;
        if (!context_.delegate.OnContainerEdited(op, profile, draft, 0)) {
          error.Text(failed);
          args.Cancel(true);
        }
      });
  closed_ = dialog_.Closed(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
    if (!weak.expired()) {
      dialog_open_ = false;
      context_.hover_changed();
    }
  });
  dialog_open_ = true;
  try {
    (void)dialog_.ShowAsync();
  } catch (...) {
    dialog_open_ = false;
    throw;
  }
}

void SettingsContainers::Dismiss() {
  CancelDrag();
  if (dialog_open_)
    dialog_.Hide();
}

}  // namespace kr::win
