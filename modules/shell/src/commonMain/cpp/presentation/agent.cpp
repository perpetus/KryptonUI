#include <algorithm>

#include "krypton/ui/design/tokens.hpp"
#include "krypton/ui/presentation/presenter.hpp"

namespace kr {

void Presenter::PresentAgent(const Store& store, const ShellLayout& layout) {
  const auto& state = store.agent();
  auto& vm = vm_.agent;
  vm.state = &state;
  vm.supported = state.supported;
  vm.panel = layout.agent_panel;
  vm.history = vm.open && state.panel.page ? layout.agent_history : Rect{};
  vm.open = state.supported && state.panel.open && !layout.agent_panel.empty();
  vm.context_tabs = vm.open && state.host.context_tab_supported
                        ? store.tabs()
                        : std::span<const Tab>();
  vm.page = vm.open && state.panel.page;
  vm.radius = layout.card_radius;
  vm.transcript = state.host.flags.Has(AgentStateFlag::kTranscript) &&
                  state.host.availability == AgentAvailability::kReady;
  vm.provider = state.SelectedProvider();
  vm.model = state.SelectedModel();
  vm.live = state.Live();
  const auto* feature =
      store.privacy_features().Find(state.host.privacy_feature);
  // The host publishes agent records only while the panel is visible; its
  // appearance flag says whether AI is enabled at all.
  vm.button = state.supported && store.appearance_prefs().flags.Has(
                                     AppearanceFlag::kAgentChatAvailable);
  vm.settings_visible = state.supported && feature &&
                        feature->flags.Has(PrivacyFeatureFlag::kEnabled) &&
                        state.host.availability != AgentAvailability::kOff;
  vm.microphone.reset();
  vm.listening = state.panel.listening;
  vm.voice_serial = state.panel.voice_serial;
  vm.voice_level = state.panel.voice_level;
  if (vm.open) {
    const auto microphone =
        std::ranges::find_if(store.actions(), [](const Action& action) {
          return action.kind == ActionKind::kDictation &&
                 action.flags.Has(ActionFlag::kVisible);
        });
    if (microphone != store.actions().end()) {
      vm.microphone = ActionVm{
          .id = microphone->id,
          .kind = microphone->kind,
          .label = microphone->label,
          .tooltip = microphone->tooltip,
          .glyph = design::kTokens.dictation.glyph,
          .enabled = microphone->flags.Has(ActionFlag::kEnabled),
          .active = state.panel.listening,
      };
    }
  }
}

}  // namespace kr
