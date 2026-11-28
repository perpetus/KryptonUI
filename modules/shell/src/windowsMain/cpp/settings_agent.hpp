#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include "settings_style.hpp"
#include "view_context.hpp"

namespace kr::win {
// The AI agent's settings below its privacy feature row: the component, saved
// sessions and their retention, skills and the sites the agent can open
// without asking. Every value is the host's; controls only report intents.
class AgentSettings {
 public:
  AgentSettings(ViewContext& context, const SettingsStyle& style);
  ~AgentSettings();
  AgentSettings(const AgentSettings&) = delete;
  AgentSettings& operator=(const AgentSettings&) = delete;

  void Render(const AgentVm& vm, UiTextView text, bool refresh_text);
  void DismissDialog() noexcept;
  [[nodiscard]] bool DialogOpen() const {
    return dialog_ && dialog_.IsLoaded();
  }
  [[nodiscard]] const controls::StackPanel& Root() const noexcept {
    return root_;
  }

 private:
  struct SkillRow {
    controls::Border card{nullptr};
    controls::TextBlock name{nullptr}, badges{nullptr}, description{nullptr};
    controls::Button review{nullptr}, edit{nullptr}, duplicate{nullptr},
        reset{nullptr}, remove{nullptr};
    std::vector<controls::Button::Click_revoker> clicks;
  };
  struct SiteRow {
    controls::Grid row{nullptr};
    controls::TextBlock origin{nullptr}, badge{nullptr};
    controls::Button remove{nullptr};
    controls::Button::Click_revoker click;
  };
  using DialogDone =
      std::move_only_function<void(controls::ContentDialogResult)>;

  void ApplyText(UiTextView text);
  void RenderComponent(const AgentState& state, UiTextView text);
  void RenderHistory(const AgentState& state);
  void ReconcileSkills(const AgentState& state, UiTextView text);
  void ReconcileSites(const AgentState& state, UiTextView text);
  void Retention(const controls::ComboBox& picker,
                 std::span<const std::uint32_t> days,
                 std::uint32_t value);
  void ShowDialog(controls::ContentDialog dialog, DialogDone done);
  [[nodiscard]] controls::ContentDialog NewDialog(const winrt::hstring& title);
  void OpenEditor(const AgentSkill* skill, bool duplicate);
  void OpenReview(AgentSkillId id);
  void ConfirmHistoryOff();
  void ConfirmDeleteAll();
  void AddSite();
  void Act(AgentActionKind kind,
           std::uint64_t id = 0,
           std::uint32_t value = 0,
           std::string_view text = {});
  [[nodiscard]] controls::TextBlock Wrapped(double size,
                                            bool secondary = false) const;
  [[nodiscard]] controls::Grid Row(const xaml::UIElement& labels,
                                   const xaml::UIElement& control) const;

  ViewContext& context_;
  const SettingsStyle& style_;
  const AgentState* state_ = nullptr;
  UiTextView text_;
  controls::StackPanel root_, history_, skills_, sites_, skill_list_,
      site_list_;
  controls::TextBlock heading_{nullptr}, component_title_{nullptr},
      component_status_{nullptr}, save_title_{nullptr}, save_detail_{nullptr},
      archive_title_{nullptr}, delete_title_{nullptr}, skills_title_{nullptr},
      skills_detail_{nullptr}, sites_title_{nullptr}, sites_detail_{nullptr},
      site_error_{nullptr}, navigation_title_{nullptr};
  controls::Grid navigation_row_{nullptr};
  controls::Button update_, delete_all_, new_skill_, import_folder_,
      import_zip_, add_site_;
  controls::ToggleSwitch save_;
  controls::ComboBox archive_, delete_after_, navigation_;
  controls::TextBox site_input_;
  controls::ContentDialog dialog_{nullptr};
  std::unordered_map<AgentSkillId, std::unique_ptr<SkillRow>> skill_rows_;
  std::vector<AgentSkillId> skill_order_;
  std::unordered_map<AgentSiteId, std::unique_ptr<SiteRow>> site_rows_;
  std::vector<AgentSiteId> site_order_;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  bool reconciling_ = false, text_ready_ = false;
  controls::Button::Click_revoker updated_, deleted_all_, created_,
      imported_folder_, imported_zip_, added_site_;
  controls::ToggleSwitch::Toggled_revoker saved_;
  controls::ComboBox::SelectionChanged_revoker archived_, deleted_after_,
      navigation_changed_;
  xaml::UIElement::KeyDown_revoker site_key_;
};
}  // namespace kr::win
