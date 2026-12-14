#include <utility>

#include "chrome_header.hpp"
#include "krypton/ui/design/space_creation.generated.hpp"

namespace kr::win {

void ChromeHeader::SetSpaceCreationAddressHidden(bool hidden, bool animate) {
  if (std::exchange(address_hidden_for_creation_, hidden) == hidden)
    return;
  creation_address_motion_.Cancel();
  address_host_.IsHitTestVisible(!hidden);
  address_.IsEnabled(!hidden);
  security_button_->control.IsTabStop(!hidden);
  for (const auto& [id, button] : page_buttons_)
    button->control.IsTabStop(!hidden);
  anchors_dirty_ = true;

  const auto collapse = [this] {
    address_row_.Visibility(xaml::Visibility::Collapsed);
    anchors_dirty_ = true;
    context_.hover_changed();
  };
  if (!hidden)
    address_row_.Visibility(xaml::Visibility::Visible);
  const auto& tokens = design::kSpaceCreationTokens.space_creation;
  const float opacity = hidden ? tokens.address_opacity : 1.0f;
  if (!animate || !context_.motion.Enabled(context_.brushes.high_contrast())) {
    if (creation_address_fade_)
      address_host_.StopAnimation(creation_address_fade_);
    address_host_.Opacity(opacity);
    if (hidden)
      collapse();
    return;
  }

  const auto compositor = CompositorFor(address_host_);
  if (!creation_address_fade_) {
    creation_address_fade_ = compositor.CreateSpringScalarAnimation();
    creation_address_fade_.Target(L"Opacity");
  }
  Configure(
      creation_address_fade_,
      {tokens.enter_damping, context_.motion.Duration(tokens.address_fade_ms)});
  creation_address_fade_.FinalValue(opacity);
  if (hidden)
    creation_address_motion_.Begin(compositor);
  address_host_.StartAnimation(creation_address_fade_);
  if (hidden)
    creation_address_motion_.End(collapse);
}

}  // namespace kr::win
