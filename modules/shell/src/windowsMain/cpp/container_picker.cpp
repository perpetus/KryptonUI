#include "container_picker.hpp"

#include <algorithm>

#include "krypton/ui/model/containers.hpp"
#include "native_typography.hpp"

namespace kr::win {

ContainerPicker::ContainerPicker(ViewContext& context) : context_(context) {
  BindInterfaceFont(combo_, InterfaceFontDefault::kSystem);
  combo_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  opened_event_ = combo_.DropDownOpened(
      winrt::auto_revoke, [this](auto&&, auto&&) { opened_ = true; });
  const std::weak_ptr<int> weak = lifetime_;
  closed_event_ =
      combo_.DropDownClosed(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
        if (weak.expired())
          return;
        opened_ = false;
        context_.hover_changed();
      });
  selected_event_ =
      combo_.SelectionChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!syncing_)
          touched_ = true;
      });
}

void ContainerPicker::Render(const ContainerCatalog* catalog,
                             ProfileId profile,
                             std::string_view confirmed,
                             UiTextView text,
                             bool draft) {
  const bool available = catalog && catalog->available;
  combo_.IsEnabled(available);
  const auto label = NativeText(UiText::kContainerDefault, text);
  if (winrt::unbox_value_or<winrt::hstring>(combo_.Header(), {}) != label)
    combo_.Header(winrt::box_value(label));
  const auto none = NativeText(UiText::kContainerNone, text);
  const auto entries = available ? std::span<const Container>(catalog->entries)
                                 : std::span<const Container>{};
  const auto count = entries.size() + 1;
  const bool changed =
      profile_ != profile || ids_.size() != count || names_.empty() ||
      winrt::to_hstring(names_.front()) != none ||
      !std::ranges::equal(entries, std::span(ids_).subspan(1), {},
                          &Container::id) ||
      !std::ranges::equal(entries, std::span(names_).subspan(1), {},
                          &Container::name);
  const auto selected =
      draft && touched_ && profile_ == profile ? Selected() : confirmed;
  const auto found = std::ranges::find(entries, selected, &Container::id);
  const int index = found == entries.end()
                        ? 0
                        : static_cast<int>(found - entries.begin()) + 1;
  if (changed && OwnsInput())
    return;
  if (confirmed_ != confirmed)
    confirmed_ = confirmed;
  syncing_ = true;
  if (changed) {
    if (profile_ != profile)
      touched_ = false;
    profile_ = profile;
    ids_.clear();
    names_.clear();
    combo_.Items().Clear();
    ids_.emplace_back();
    names_.push_back(winrt::to_string(none));
    combo_.Items().Append(winrt::box_value(none));
    for (const auto& entry : entries) {
      ids_.push_back(entry.id);
      names_.push_back(entry.name);
      combo_.Items().Append(winrt::box_value(winrt::to_hstring(entry.name)));
    }
  }
  if (combo_.SelectedIndex() != index)
    combo_.SelectedIndex(index);
  syncing_ = false;
}

std::string_view ContainerPicker::Selected() const {
  const int index = combo_.SelectedIndex();
  return index > 0 && static_cast<std::size_t>(index) < ids_.size()
             ? std::string_view(ids_[static_cast<std::size_t>(index)])
             : std::string_view{};
}

void ContainerPicker::Reset() {
  syncing_ = true;
  touched_ = false;
  profile_ = {};
  if (combo_.Items().Size())
    combo_.SelectedIndex(0);
  syncing_ = false;
}

bool ContainerPicker::OwnsInput() const {
  return opened_ || combo_.IsDropDownOpen();
}

}  // namespace kr::win
