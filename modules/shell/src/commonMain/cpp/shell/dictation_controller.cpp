#include <algorithm>
#include <utility>

#include "krypton/ui/design/tokens.hpp"
#include "krypton/ui/model/address.hpp"
#include "krypton/ui/model/agent.hpp"
#include "krypton/ui/shell/shell.hpp"

namespace kr {
namespace {
std::size_t ByteOffset(std::string_view text, std::uint32_t utf16) {
  std::size_t offset = 0;
  std::uint32_t units = 0;
  while (offset < text.size() && units < utf16) {
    const auto byte = static_cast<unsigned char>(text[offset]);
    const std::size_t count = byte < 0x80   ? 1
                              : byte < 0xe0 ? 2
                              : byte < 0xf0 ? 3
                                            : 4;
    if (count > text.size() - offset || units + (count == 4 ? 2u : 1u) > utf16)
      break;
    offset += count;
    units += count == 4 ? 2 : 1;
  }
  return offset;
}
}  // namespace

void Shell::ToggleAgentDictation(bool start,
                                 std::string_view text,
                                 std::uint32_t selection_start,
                                 std::uint32_t selection_end) {
  if (dictation_request_) {
    const bool agent = dictation_agent_;
    StopDictation();
    if (agent)
      return;
  }
  const auto& agent = store_.agent();
  if (!start || !browser_.CanDictate() || !agent.panel.open ||
      agent.host.availability != AgentAvailability::kReady ||
      !AddressTextLength(text))
    return;
  dictation_request_ = ++next_dictation_request_;
  if (!dictation_request_)
    dictation_request_ = ++next_dictation_request_;
  dictation_agent_ = true;
  dictation_pending_focus_ = false;
  const auto from = ByteOffset(text, std::min(selection_start, selection_end));
  const auto to = ByteOffset(text, std::max(selection_start, selection_end));
  dictation_prefix_ = text.substr(0, from);
  dictation_suffix_ = text.substr(to);
  dictation_heard_ = 0;
  auto& panel = store_.EditAgent().panel;
  panel.listening = true;
  panel.draft = text;
  panel.draft_caret = std::min(selection_start, selection_end);
  ScheduleRender();
  browser_.StartDictation(dictation_request_);
}

void Shell::ToggleDictation() {
  if (dictation_request_) {
    StopDictation();
    return;
  }
  const auto& ui = store_.ui();
  if (!browser_.CanDictate() || !ui.command_bar.open || !ui.address_focused ||
      ui.command_bar.selection.composing)
    return;
  dictation_request_ = ++next_dictation_request_;
  if (!dictation_request_)
    dictation_request_ = ++next_dictation_request_;
  dictation_pending_focus_ = true;
  if (store_.ui().address_focused)
    BeginDictation();
}
void Shell::BeginDictation() {
  if (!dictation_request_ || !dictation_pending_focus_)
    return;
  const auto& bar = store_.ui().command_bar;
  if (!bar.open || !store_.ui().address_focused || bar.selection.composing) {
    StopDictation();
    return;
  }
  dictation_pending_focus_ = false;
  dictation_edit_request_ = bar.request_id;
  dictation_edit_revision_ = bar.edit_revision;
  const auto start =
      ByteOffset(bar.text, std::min(bar.selection.start, bar.selection.end));
  const auto end =
      ByteOffset(bar.text, std::max(bar.selection.start, bar.selection.end));
  dictation_prefix_ = bar.text.substr(0, start);
  dictation_suffix_ = bar.text.substr(end);
  dictation_heard_ = 0;
  CancelAddressQuery();
  store_.SetSuggestions(bar.request_id, {});
  ScheduleRender();
  browser_.StartDictation(dictation_request_);
}
void Shell::StopDictation() {
  const auto request = std::exchange(dictation_request_, 0);
  if (std::exchange(dictation_agent_, false)) {
    store_.EditAgent().panel.listening = false;
    ScheduleRender();
  }
  dictation_pending_focus_ = false;
  dictation_heard_ = 0;
  dictation_prefix_.clear();
  dictation_suffix_.clear();
  if (request)
    browser_.StopDictation(request);
}
Result<void> Shell::SetDictation(std::uint32_t request,
                                 std::uint32_t state,
                                 std::uint32_t flags,
                                 std::string_view text,
                                 std::string_view error) {
  if (state > KR_DICTATION_ERROR || (flags & ~KR_DICTATION_FINAL))
    return Fail(ErrorCode::kInvalidArgument, "Invalid dictation state");
  if (!request || request != dictation_request_)
    return {};
  if (dictation_agent_) {
    if (!store_.agent().panel.open) {
      StopDictation();
      return {};
    }
    if (!text.empty()) {
      std::string value = dictation_prefix_;
      value.append(text);
      const auto caret = AddressTextLength(value);
      value.append(dictation_suffix_);
      const auto length = AddressTextLength(value);
      if (!caret || !length)
        return Fail(ErrorCode::kInvalidArgument, "Invalid dictation text");
      // T3's input limit also bounds what dictation can add.
      if (*length > kAgentMaxPromptChars) {
        StopDictation();
        return {};
      }
      constexpr auto& glow = design::kTokens.dictation.voice_glow;
      const auto heard = AddressTextLength(text).value_or(dictation_heard_);
      const auto added =
          heard > dictation_heard_ ? heard - dictation_heard_ : 0;
      dictation_heard_ = heard;
      auto& panel = store_.EditAgent().panel;
      panel.draft = std::move(value);
      panel.draft_from_render = false;
      panel.draft_caret = *caret;
      ++panel.draft_serial;
      ++panel.voice_serial;
      panel.voice_level =
          std::clamp(glow.pulse_floor +
                         glow.pulse_per_character * static_cast<float>(added),
                     0.0f, 1.0f);
      ScheduleRender();
    }
    if (state != KR_DICTATION_LISTENING) {
      StopDictation();
      if (!error.empty())
        std::ignore = ShowNotification(error);
    }
    return {};
  }
  const auto& bar = store_.ui().command_bar;
  if (!bar.open || !store_.ui().address_focused || bar.selection.composing ||
      bar.request_id != dictation_edit_request_ ||
      bar.edit_revision != dictation_edit_revision_) {
    StopDictation();
    return {};
  }
  if (!text.empty()) {
    std::string value = dictation_prefix_;
    value.append(text);
    const auto caret = AddressTextLength(value);
    value.append(dictation_suffix_);
    if (!caret || !AddressTextLength(value))
      return Fail(ErrorCode::kInvalidArgument, "Invalid dictation text");
    store_.SetCommandEdit(std::move(value), {*caret, *caret, false}, false);
    // Recognised words are the only sign of speech: newly heard text raises
    // the voice light, more strongly the more it adds.
    constexpr auto& glow = design::kTokens.dictation.voice_glow;
    const auto heard = AddressTextLength(text).value_or(dictation_heard_);
    const auto added = heard > dictation_heard_ ? heard - dictation_heard_ : 0;
    dictation_heard_ = heard;
    store_.NoteDictationVoice(glow.pulse_floor + glow.pulse_per_character *
                                                     static_cast<float>(added));
    ScheduleRender();
    // Updating the edit does not request suggestions or navigate. Native input
    // and explicit acceptance retain their ordinary paths.
    NotifyAddressState();
  }
  if (state != KR_DICTATION_LISTENING) {
    StopDictation();
    if (!error.empty())
      std::ignore = ShowNotification(error);
  }
  return {};
}
}  // namespace kr
