#pragma once

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "sidebar_creation_choice.hpp"
#include "workspace_icon_picker.hpp"

namespace kr::win {

class SidebarCreationBlur;

class SidebarSpaceCreation {
 public:
  explicit SidebarSpaceCreation(ViewContext& context);
  ~SidebarSpaceCreation();

  [[nodiscard]] const controls::ScrollViewer& Root() const { return root_; }
  [[nodiscard]] bool OwnsInput() const noexcept { return open_; }
  [[nodiscard]] bool Matches(std::uint32_t serial) const noexcept {
    return open_ && serial == serial_;
  }
  [[nodiscard]] bool FocusName(std::uint32_t serial);
  void Render(const WorkspaceEditorVm& vm, UiTextView text, bool text_changed);
  void Interrupt();
  [[nodiscard]] std::optional<std::uint64_t> TakeCompletedInteraction();

 private:
  void SetText(UiTextView text);
  void SetProfiles(const WorkspaceEditorVm& vm);
  void RefreshContainerPicker(const ContainerState* containers,
                              UiTextView text);
  [[nodiscard]] ProfileId SelectedProfile() const;
  [[nodiscard]] std::string_view SelectedContainer() const;
  void RefreshControls();
  void OpenAccent();
  void ClosePopups();
  void TryFinishClose();
  void FinishClose();
  void AnimateExit();
  void ResetExitBlur();
  void SyncAnimatedRows();
  void RequestClose(bool create);
  [[nodiscard]] bool CreatingProfile() const;
  [[nodiscard]] bool PopupOwnsInput() const;
  void PopupClosed();

  ViewContext& context_;
  controls::ScrollViewer root_;
  controls::Grid content_;
  controls::Grid name_row_;
  xaml::UIElement icon_outline_{nullptr};
  media::SolidColorBrush field_fill_, secondary_fill_, outline_ink_;
  controls::StackPanel profile_row_;
  controls::TextBlock heading_, description_, error_;
  WorkspaceIconPicker glyph_;
  controls::TextBox name_, new_profile_;
  SidebarCreationChoice profile_, container_;
  controls::Button theme_, create_, cancel_;
  controls::Flyout accent_flyout_{nullptr};
  controls::ColorPicker accent_picker_{nullptr};
  std::array<xaml::UIElement, 9> rows_{nullptr, nullptr, nullptr,
                                       nullptr, nullptr, nullptr,
                                       nullptr, nullptr, nullptr};
  std::array<controls::Border, std::tuple_size_v<decltype(rows_)>> row_sources_{
      nullptr, nullptr, nullptr, nullptr, nullptr,
      nullptr, nullptr, nullptr, nullptr};
  std::unique_ptr<SidebarCreationBlur> exit_blur_;
  Choreography motion_;
  MotionBatch exit_;
  winrt::Microsoft::UI::Composition::SpringVector3NaturalMotionAnimation
      exit_move_{nullptr};
  winrt::Microsoft::UI::Composition::SpringScalarNaturalMotionAnimation
      exit_fade_{nullptr};
  std::vector<ProfileId> profile_ids_;
  std::vector<std::string> profile_names_;
  std::vector<std::string> container_ids_, container_names_;
  winrt::hstring new_profile_label_, accent_label_;
  Color accent_;
  SpaceId draft_;
  ProfileId primary_profile_;
  ProfileId container_profile_;
  bool container_supported_ = false;
  bool profiles_text_changed_ = false;
  std::uint32_t serial_ = 0;
  std::uint64_t close_interaction_ = 0;
  std::optional<std::uint64_t> completed_interaction_;
  bool open_ = false, closing_ = false, waiting_for_popups_ = false;
  bool create_on_close_ = false, composing_ = false, profiles_shown_ = false;
  bool accent_open_ = false;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  xaml::UIElement::PreviewKeyDown_revoker keys_, name_keys_;
  xaml::FrameworkElement::SizeChanged_revoker viewport_changed_;
  controls::TextBox::TextChanged_revoker name_changed_, profile_name_changed_;
  std::array<controls::TextBox::TextCompositionStarted_revoker, 2> ime_start_;
  std::array<controls::TextBox::TextCompositionEnded_revoker, 2> ime_end_;
  controls::Button::Click_revoker theme_click_, create_click_, cancel_click_;
  controls::ColorPicker::ColorChanged_revoker accent_changed_;
  controls::Primitives::FlyoutBase::Closed_revoker accent_closed_;
};

}  // namespace kr::win
