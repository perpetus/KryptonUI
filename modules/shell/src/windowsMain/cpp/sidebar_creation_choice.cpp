#include "sidebar_creation_choice.hpp"

#include "krypton/ui/design/space_creation.generated.hpp"
#include "menu_item_style.hpp"
#include "native_appearance.hpp"
#include "native_typography.hpp"

namespace kr::win {

SidebarCreationChoice::SidebarCreationChoice(ViewContext& context)
    : context_(context) {
  const auto& form = design::kSpaceCreationTokens.space_creation;
  SetChromeCorners(root_, {form.field_radius, form.field_radius,
                           form.field_radius, form.field_radius});
  root_.Padding(UniformThickness(form.choice_padding));
  controls::Grid row;
  row.ColumnSpacing(form.choice_padding);
  AddColumn(row, 1, xaml::GridUnitType::Star);
  AddColumn(row, 1, xaml::GridUnitType::Star);
  root_.Child(row);
  label_ = Label(L"", kTokens.type.size);
  label_.Foreground(context_.brushes.chrome_text);
  label_.TextWrapping(xaml::TextWrapping::Wrap);
  label_.VerticalAlignment(xaml::VerticalAlignment::Center);
  row.Children().Append(label_);
  button_.MinHeight(form.row_min_height);
  button_.MinWidth(0);
  button_.HorizontalAlignment(xaml::HorizontalAlignment::Right);
  button_.Padding(UniformThickness(form.field_padding_inline));
  SetChromeCorners(button_,
                   {form.choice_button_radius, form.choice_button_radius,
                    form.choice_button_radius, form.choice_button_radius});
  button_.AllowFocusOnInteraction(false);
  BindInterfaceFont(button_, InterfaceFontDefault::kSystem);
  controls::Grid::SetColumn(button_, 1);
  row.Children().Append(button_);
  menu_.AreOpenCloseAnimationsEnabled(false);
  const std::weak_ptr<int> weak = lifetime_;
  clicked_ = button_.Click(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
    if (weak.expired() || open_ || choices_.empty())
      return;
    Open();
    try {
      ShowChromeFlyout(menu_, button_);
    } catch (...) {
      open_ = false;
    }
  });
  closed_ = menu_.Closed(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
    if (weak.expired())
      return;
    open_ = false;
    context_.hover_changed();
    if (on_close)
      on_close();
  });
}

SidebarCreationChoice::~SidebarCreationChoice() {
  lifetime_.reset();
  Close();
}

void SidebarCreationChoice::SetLabel(const winrt::hstring& label) {
  if (label_.Text() != label) {
    label_.Text(label);
    Accessible(button_, label);
  }
}

void SidebarCreationChoice::SetFills(const media::SolidColorBrush& field,
                                     const media::SolidColorBrush& button) {
  root_.Background(field);
  button_.Background(button);
}

void SidebarCreationChoice::Enable(bool enabled) {
  button_.IsEnabled(enabled);
}

void SidebarCreationChoice::Replace(std::span<const winrt::hstring> choices,
                                    int index) {
  choices_.assign(choices.begin(), choices.end());
  Select(index);
}

void SidebarCreationChoice::Select(int index) {
  index_ = index >= 0 && static_cast<std::size_t>(index) < choices_.size()
               ? index
               : -1;
  const auto label = index_ >= 0 ? choices_[static_cast<std::size_t>(index_)]
                                 : winrt::hstring{};
  if (winrt::unbox_value_or<winrt::hstring>(button_.Content(), {}) != label)
    button_.Content(winrt::box_value(label));
}

void SidebarCreationChoice::Open() {
  clicks_.clear();
  const auto items = menu_.Items();
  items.Clear();
  const std::weak_ptr<int> weak = lifetime_;
  for (std::size_t i = 0; i < choices_.size(); ++i) {
    controls::ToggleMenuFlyoutItem item;
    item.Text(choices_[i]);
    item.IsChecked(static_cast<int>(i) == index_);
    clicks_.push_back(
        item.Click(winrt::auto_revoke, [this, weak, i](auto&&, auto&&) {
          if (weak.expired() || !open_)
            return;
          const bool changed = index_ != static_cast<int>(i);
          Select(static_cast<int>(i));
          if (changed && on_select)
            on_select();
        }));
    items.Append(item);
  }
  SetNativeMenuDensity(menu_, context_.menu_density);
  open_ = true;
}

void SidebarCreationChoice::Close() {
  if (open_ && menu_.IsOpen())
    menu_.Hide();
}

}  // namespace kr::win
