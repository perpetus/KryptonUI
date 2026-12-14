#include "sidebar_space_creation.hpp"

#include <windows.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include <algorithm>
#include <ranges>
#include <span>
#include <utility>

#include "krypton/ui/design/space_creation.generated.hpp"
#include "krypton/ui/model/containers.hpp"
#include "native_appearance.hpp"
#include "native_gaussian_blur.hpp"
#include "native_typography.hpp"
#include "search_input_style.hpp"

namespace kr::win {
namespace {

namespace composition = winrt::Microsoft::UI::Composition;
const auto& kForm = design::kSpaceCreationTokens.space_creation;
using xaml::Visibility;

void Show(const xaml::UIElement& element, bool visible) {
  element.Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
}

bool HasName(std::wstring_view name) {
  return name.find_first_not_of(L" \t\r\n") != std::wstring_view::npos;
}

}  // namespace

class SidebarCreationBlur {
 public:
  SidebarCreationBlur(const composition::Compositor& compositor,
                      std::size_t count)
      : layers_(count), animation_(compositor.CreateSpringScalarAnimation()) {
    factory_ = compositor.CreateEffectFactory(
        winrt::make<GaussianBlur>(
            L"Blur", composition::CompositionEffectSourceParameter(L"source")),
        {L"Blur.BlurAmount"});
    animation_.InitialValue(0.0f);
    animation_.FinalValue(kForm.exit_blur);
    animation_.DelayBehavior(
        composition::AnimationDelayBehavior::SetInitialValueAfterDelay);
    Configure(animation_, {kForm.enter_damping, kForm.exit_ms});
  }

  void Start(std::size_t index,
             const xaml::UIElement& row,
             const controls::Border& source,
             float delay,
             const NativeMotion& motion) {
    using xaml::Hosting::ElementCompositionPreview;
    const auto element = source.Child().as<xaml::FrameworkElement>();
    const winrt::Windows::Foundation::Numerics::float2 size{
        static_cast<float>(element.ActualWidth()),
        static_cast<float>(element.ActualHeight())};
    if (size.x <= 0 || size.y <= 0)
      return;
    auto& layer = layers_[index];
    const auto visual = ElementCompositionPreview::GetElementVisual(element);
    if (!layer.sprite) {
      const auto compositor = visual.Compositor();
      layer.surface = compositor.CreateVisualSurface();
      const auto surface_brush = compositor.CreateSurfaceBrush(layer.surface);
      surface_brush.Stretch(composition::CompositionStretch::None);
      layer.effect = factory_.CreateBrush();
      layer.effect.SetSourceParameter(L"source", surface_brush);
      layer.sprite = compositor.CreateSpriteVisual();
      layer.sprite.Brush(layer.effect);
      ElementCompositionPreview::SetElementChildVisual(row, layer.sprite);
    }
    layer.surface.SourceVisual(visual);
    layer.surface.SourceSize(size);
    layer.sprite.Size(size);
    // The surface captures the element, while its parent hides the original.
    source.Opacity(0);
    layer.sprite.IsVisible(true);
    animation_.DelayTime(Ms(delay));
    Configure(animation_,
              {kForm.enter_damping, motion.Duration(kForm.exit_ms)});
    layer.effect.StartAnimation(L"Blur.BlurAmount", animation_);
  }

  void Reset(std::span<const controls::Border> sources) {
    for (std::size_t i = 0; i < layers_.size(); ++i) {
      auto& layer = layers_[i];
      if (!layer.sprite)
        continue;
      layer.sprite.IsVisible(false);
      layer.effect.StopAnimation(L"Blur.BlurAmount");
      layer.surface.SourceVisual(nullptr);
      sources[i].Opacity(1);
    }
  }

 private:
  struct Layer {
    composition::CompositionVisualSurface surface{nullptr};
    composition::CompositionEffectBrush effect{nullptr};
    composition::SpriteVisual sprite{nullptr};
  };
  std::vector<Layer> layers_;
  composition::CompositionEffectFactory factory_{nullptr};
  composition::SpringScalarNaturalMotionAnimation animation_;
};

SidebarSpaceCreation::SidebarSpaceCreation(ViewContext& context)
    : context_(context),
      glyph_(context, true),
      profile_(context),
      container_(context) {
  Show(root_, false);
  root_.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
  root_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  root_.HorizontalScrollMode(controls::ScrollMode::Disabled);
  root_.Content(content_);
  content_.Padding({kForm.padding_inline, kForm.padding_block,
                    kForm.padding_inline, kForm.padding_block});
  viewport_changed_ =
      root_.SizeChanged(winrt::auto_revoke,
                        [this](auto&&, const xaml::SizeChangedEventArgs& args) {
                          content_.MinHeight(args.NewSize().Height);
                        });
  controls::StackPanel introduction, fields, footer;
  introduction.Spacing(kForm.heading_gap);
  fields.Margin({0, kForm.section_gap, 0, 0});
  fields.Spacing(kForm.row_gap);
  footer.Spacing(kForm.footer_gap);
  AddRow(content_, 0, xaml::GridUnitType::Auto);
  AddRow(content_, 0, xaml::GridUnitType::Auto);
  AddRow(content_, 1, xaml::GridUnitType::Star);
  AddRow(content_, 0, xaml::GridUnitType::Auto);
  controls::Grid::SetRow(fields, 1);
  controls::Grid::SetRow(footer, 3);
  content_.Children().Append(introduction);
  content_.Children().Append(fields);
  content_.Children().Append(footer);
  const xaml::CornerRadius field_radius{kForm.field_radius, kForm.field_radius,
                                        kForm.field_radius, kForm.field_radius};
  heading_ = Label(L"", kForm.heading_size);
  heading_.FontWeight(kMedium);
  heading_.TextWrapping(xaml::TextWrapping::Wrap);
  heading_.TextAlignment(xaml::TextAlignment::Center);
  xaml::Automation::AutomationProperties::SetHeadingLevel(
      heading_, xaml::Automation::Peers::AutomationHeadingLevel::Level1);
  description_ = Label(L"", kTokens.type.size);
  description_.Foreground(context_.brushes.chrome_text);
  description_.TextWrapping(xaml::TextWrapping::Wrap);
  description_.TextAlignment(xaml::TextAlignment::Center);
  controls::Border description_slot;
  description_slot.Child(description_);
  error_ = Label(L"", kTokens.type.size);
  error_.TextWrapping(xaml::TextWrapping::Wrap);
  Show(error_, false);

  name_row_.ColumnSpacing(kForm.field_gap);
  AddColumn(name_row_, 0, xaml::GridUnitType::Auto);
  AddColumn(name_row_, 1, xaml::GridUnitType::Star);
  glyph_.SetCompactButton(kForm.icon_button_size, true,
                          kForm.icon_button_height);
  glyph_.SetPreviewGlyphSize(kForm.icon_size);
  controls::Grid icon_slot;
  icon_slot.VerticalAlignment(xaml::VerticalAlignment::Center);
  icon_slot.Width(kForm.icon_button_size);
  icon_slot.Height(kForm.icon_button_height);
  glyph_.Root().HorizontalAlignment(xaml::HorizontalAlignment::Center);
  glyph_.Root().VerticalAlignment(xaml::VerticalAlignment::Center);
  const xaml::Shapes::Rectangle outline;
  icon_outline_ = outline;
  outline.IsHitTestVisible(false);
  outline.Margin(UniformThickness(-kForm.icon_outline_pad));
  const auto icon_corner = ChromeRadius(icon_slot, kForm.choice_button_radius);
  outline.RadiusX(icon_corner);
  outline.RadiusY(icon_corner);
  outline.Stroke(outline_ink_);
  outline.StrokeThickness(kForm.icon_outline_width);
  const media::DoubleCollection dash;
  dash.Append(kForm.icon_outline_pad);
  dash.Append(kForm.icon_outline_pad);
  outline.StrokeDashArray(dash);
  icon_slot.Children().Append(outline);
  icon_slot.Children().Append(glyph_.Root());
  name_row_.Children().Append(icon_slot);
  // The name sits on the row's field fill like the form's other rows, so its
  // surface keeps only the text inset and height.
  controls::Border input_surface;
  input_surface.MinHeight(kTokens.spacing.pill_height);
  input_surface.Padding(SearchInputPadding(true));
  input_surface.VerticalAlignment(xaml::VerticalAlignment::Center);
  input_surface.Child(name_);
  controls::Grid::SetColumn(input_surface, 1);
  name_row_.Children().Append(input_surface);
  controls::Border name_field;
  name_field.Background(field_fill_);
  SetChromeCorners(name_field, field_radius);
  name_field.Padding({kForm.field_padding_leading, kForm.field_padding_block,
                      kForm.field_padding_inline, kForm.field_padding_block});
  name_field.Child(name_row_);
  StyleBareInput(name_, context_.brushes, context_.brushes.chrome_text,
                 context_.brushes.chrome_muted);
  SetChromeFontSize(name_, SearchInputFontSize(true));
  name_.AllowFocusOnInteraction(true);
  BindInterfaceFont(new_profile_, InterfaceFontDefault::kSystem);
  new_profile_.AllowFocusOnInteraction(true);
  new_profile_.MinHeight(kForm.row_min_height);
  for (const auto& button : {theme_, create_, cancel_}) {
    button.AllowFocusOnInteraction(false);
    button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    button.MinHeight(kForm.row_min_height);
    SetChromeCorners(button, field_radius);
  }
  theme_.Padding(UniformThickness(kForm.theme_padding));
  theme_.Background(field_fill_);
  theme_.Resources().Insert(winrt::box_value(L"ButtonBackgroundPointerOver"),
                            secondary_fill_);
  cancel_.Background(secondary_fill_);
  profile_.SetFills(field_fill_, secondary_fill_);
  container_.SetFills(field_fill_, secondary_fill_);
  if (const auto application = xaml::Application::Current()) {
    const auto resources = application.Resources();
    const auto key = winrt::box_value(winrt::hstring(L"AccentButtonStyle"));
    if (resources.HasKey(key))
      create_.Style(resources.Lookup(key).try_as<xaml::Style>());
  }
  profile_row_.Spacing(kForm.row_gap);
  profile_row_.Children().Append(profile_.Root());
  profile_row_.Children().Append(new_profile_);
  const std::array<xaml::UIElement, 9> elements{
      heading_, description_slot, name_field, profile_row_, container_.Root(),
      theme_,   error_,           create_,    cancel_};
  const std::array panels{introduction, introduction, fields, fields, fields,
                          fields,       fields,       footer, footer};
  for (std::size_t i = 0; i < elements.size(); ++i) {
    const controls::Grid row;
    const controls::Border source;
    source.Child(elements[i]);
    row.Children().Append(source);
    panels[i].Children().Append(row);
    rows_[i] = row;
    row_sources_[i] = source;
  }

  const std::weak_ptr<int> weak = lifetime_;
  container_.on_close = [this, weak] {
    if (!weak.expired())
      PopupClosed();
  };
  glyph_.on_close = [this, weak] {
    if (!weak.expired())
      PopupClosed();
  };
  glyph_.on_selection_changed = [this, weak] {
    if (!weak.expired())
      Show(icon_outline_, glyph_.Value().empty());
  };
  profile_.on_close = [this, weak] {
    if (!weak.expired())
      PopupClosed();
  };
  name_changed_ = name_.TextChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) { RefreshControls(); });
  profile_name_changed_ = new_profile_.TextChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) { RefreshControls(); });
  profile_.on_select = [this, weak] {
    if (weak.expired() || !open_)
      return;
    RefreshControls();
    const auto profile = SelectedProfile();
    container_.Select(0);
    container_.Enable(false);
    if (profile && container_supported_)
      context_.delegate.OnContainerCatalogRequested(profile);
  };
  std::size_t input = 0;
  for (const auto& box : {name_, new_profile_}) {
    ime_start_[input] = box.TextCompositionStarted(
        winrt::auto_revoke, [this](auto&&, auto&&) { composing_ = true; });
    ime_end_[input++] = box.TextCompositionEnded(
        winrt::auto_revoke, [this](auto&&, auto&&) { composing_ = false; });
  }
  theme_click_ = theme_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
    if (draft_)
      context_.delegate.OnSpaceCreationThemeRequested(serial_);
    else
      OpenAccent();
  });
  create_click_ = create_.Click(winrt::auto_revoke,
                                [this](auto&&, auto&&) { RequestClose(true); });
  cancel_click_ = cancel_.Click(
      winrt::auto_revoke, [this](auto&&, auto&&) { RequestClose(false); });
  keys_ = root_.PreviewKeyDown(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
        using winrt::Windows::System::VirtualKey;
        if (composing_ || PopupOwnsInput() || closing_ ||
            GetKeyState(VK_CONTROL) < 0 || GetKeyState(VK_MENU) < 0 ||
            args.Key() != VirtualKey::Escape)
          return;
        RequestClose(false);
        args.Handled(true);
      });
  name_keys_ = name_.PreviewKeyDown(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::KeyRoutedEventArgs& args) {
        using winrt::Windows::System::VirtualKey;
        if (args.Key() != VirtualKey::Enter || !create_.IsEnabled() ||
            composing_ || PopupOwnsInput() || closing_ ||
            GetKeyState(VK_CONTROL) < 0 || GetKeyState(VK_MENU) < 0)
          return;
        RequestClose(true);
        args.Handled(true);
      });
}

SidebarSpaceCreation::~SidebarSpaceCreation() {
  lifetime_.reset();
  exit_.Cancel();
  ClosePopups();
}

bool SidebarSpaceCreation::CreatingProfile() const {
  return profiles_shown_ &&
         profile_.SelectedIndex() == static_cast<int>(profile_ids_.size());
}

ProfileId SidebarSpaceCreation::SelectedProfile() const {
  if (!profiles_shown_)
    return primary_profile_;
  const int index = profile_.SelectedIndex();
  return index >= 0 && static_cast<std::size_t>(index) < profile_ids_.size()
             ? profile_ids_[static_cast<std::size_t>(index)]
             : ProfileId{};
}

void SidebarSpaceCreation::RefreshContainerPicker(
    const ContainerState* containers,
    UiTextView text) {
  const auto profile = SelectedProfile();
  const auto* catalog = containers ? containers->Catalog(profile) : nullptr;
  const bool available = catalog && catalog->available;
  Show(container_.Root(), available);
  container_.Enable(available);
  if (container_.OwnsInput())
    return;
  const auto none = text[UiText::kSpaceCreationDefault];
  const auto entries = available ? std::span<const Container>(catalog->entries)
                                 : std::span<const Container>{};
  if (container_profile_ == profile &&
      container_ids_.size() == entries.size() + 1 &&
      container_names_.front() == none &&
      std::ranges::equal(entries, std::span(container_ids_).subspan(1), {},
                         &Container::id) &&
      std::ranges::equal(entries, std::span(container_names_).subspan(1), {},
                         &Container::name))
    return;
  const std::string selected(
      container_profile_ == profile ? SelectedContainer() : std::string_view{});
  container_profile_ = profile;
  container_ids_.clear();
  container_names_.clear();
  container_ids_.emplace_back();
  container_names_.emplace_back(none);
  std::vector<winrt::hstring> labels{winrt::to_hstring(none)};
  int index = 0;
  for (const auto& entry : entries) {
    if (entry.id == selected)
      index = static_cast<int>(container_ids_.size());
    container_ids_.push_back(entry.id);
    container_names_.push_back(entry.name);
    labels.push_back(winrt::to_hstring(entry.name));
  }
  container_.Replace(labels, index);
}

std::string_view SidebarSpaceCreation::SelectedContainer() const {
  const auto index = container_.SelectedIndex();
  return index > 0 && static_cast<std::size_t>(index) < container_ids_.size()
             ? std::string_view(container_ids_[static_cast<std::size_t>(index)])
             : std::string_view{};
}

void SidebarSpaceCreation::RefreshControls() {
  const auto make_profile = CreatingProfile();
  Show(new_profile_, make_profile);
  create_.IsEnabled(open_ && !closing_ && HasName(name_.Text()) &&
                    (!profiles_shown_ || profile_.SelectedIndex() >= 0) &&
                    (!make_profile || HasName(new_profile_.Text())));
}

void SidebarSpaceCreation::SetText(UiTextView text) {
  heading_.Text(NativeText(UiText::kSpaceCreationTitle, text));
  description_.Text(NativeText(UiText::kSpaceCreationDescription, text));
  Accessible(name_, NativeText(UiText::kSpaceCreationName, text));
  name_.PlaceholderText(NativeText(UiText::kSpaceCreationName, text));
  profile_.SetLabel(NativeText(UiText::kWorkspaceProfile, text));
  container_.SetLabel(NativeText(
      draft_ ? UiText::kWorkspaceProfile : UiText::kContainerDefault, text));
  new_profile_.Header(
      winrt::box_value(NativeText(UiText::kWorkspaceProfileName, text)));
  const auto new_profile = NativeText(UiText::kWorkspaceNewProfile, text);
  if (new_profile != new_profile_label_) {
    new_profile_label_ = new_profile;
    profiles_text_changed_ = true;
  }
  glyph_.SetText(text);
  theme_.Content(
      winrt::box_value(NativeText(UiText::kSpaceCreationTheme, text)));
  create_.Content(
      winrt::box_value(NativeText(UiText::kSpaceCreationCreate, text)));
  cancel_.Content(winrt::box_value(NativeText(UiText::kWorkspaceCancel, text)));
  error_.Text(NativeText(UiText::kSpaceCreationFailed, text));
  accent_label_ = NativeText(UiText::kSpaceCreationAccent, text);
  if (accent_picker_)
    Accessible(accent_picker_, accent_label_);
}

void SidebarSpaceCreation::SetProfiles(const WorkspaceEditorVm& vm) {
  profiles_shown_ = !draft_ && !vm.profiles.empty();
  Show(profile_row_, profiles_shown_);
  if (draft_)
    return;
  profile_.Enable(!closing_ && !vm.profile_locked);
  if (profile_.OwnsInput())
    return;
  if (!std::exchange(profiles_text_changed_, false) &&
      std::ranges::equal(vm.profiles, profile_ids_, {}, &ProfileChoice::id) &&
      std::ranges::equal(vm.profiles, profile_names_, {}, &ProfileChoice::name))
    return;
  const int previous = profile_.SelectedIndex();
  const bool make_profile =
      previous >= 0 && previous == static_cast<int>(profile_ids_.size());
  const ProfileId selected =
      previous >= 0 && !make_profile
          ? profile_ids_[static_cast<std::size_t>(previous)]
          : vm.profile;
  profile_ids_.clear();
  profile_names_.clear();
  std::vector<winrt::hstring> labels;
  int selection = -1, current = -1;
  for (const auto& choice : vm.profiles) {
    const int index = static_cast<int>(profile_ids_.size());
    if (choice.current)
      current = index;
    if (choice.id == selected)
      selection = index;
    profile_ids_.push_back(choice.id);
    profile_names_.push_back(choice.name);
    labels.push_back(winrt::to_hstring(choice.name));
  }
  if (profiles_shown_)
    labels.push_back(new_profile_label_);
  profile_.Replace(labels, make_profile && profiles_shown_
                               ? static_cast<int>(profile_ids_.size())
                           : selection >= 0 ? selection
                                            : current);
}

void SidebarSpaceCreation::Render(const WorkspaceEditorVm& vm,
                                  UiTextView text,
                                  bool text_changed) {
  const bool opening = !Matches(vm.serial);
  if (opening) {
    Interrupt();
    serial_ = vm.serial;
    draft_ = vm.id;
    open_ = true;
    name_.Text(draft_ ? winrt::hstring{} : winrt::to_hstring(vm.name));
    glyph_.SetValue(draft_ ? std::string_view{} : vm.glyph);
    new_profile_.Text(L"");
    profile_.Select(-1);
    profile_ids_.clear();
    profile_names_.clear();
    profile_.Replace({}, -1);
    container_.Select(0);
    Show(error_, false);
    content_.IsHitTestVisible(true);
  }
  if (opening || text_changed)
    SetText(text);
  const auto contrast = context_.brushes.high_contrast();
  const auto theme_ink =
      context_.brushes.dark() ? Color{kForm.dark_ink} : Color{kForm.light_ink};
  const auto recolor = [](const media::SolidColorBrush& brush, Color color) {
    const auto next = NativeColor(color);
    if (brush.Color() != next)
      brush.Color(next);
  };
  const auto field_ink = context_.brushes.pill.Color();
  const auto system_field =
      Color::FromArgb(field_ink.A, field_ink.R, field_ink.G, field_ink.B);
  const auto text_ink = context_.brushes.chrome_text.Color();
  recolor(field_fill_, contrast ? system_field
                                : theme_ink.WithAlpha(static_cast<std::uint8_t>(
                                      kForm.field_alpha)));
  recolor(secondary_fill_,
          contrast ? system_field
                   : theme_ink.WithAlpha(
                         static_cast<std::uint8_t>(kForm.secondary_alpha)));
  recolor(outline_ink_,
          contrast
              ? Color::FromArgb(text_ink.A, text_ink.R, text_ink.G, text_ink.B)
              : theme_ink.WithAlpha(
                    static_cast<std::uint8_t>(kForm.outline_alpha)));
  description_.Opacity(
      context_.brushes.high_contrast() ? 1.0 : kForm.description_opacity);
  primary_profile_ =
      vm.profile
          ? vm.profile
          : (vm.containers ? vm.containers->primary_profile : ProfileId{});
  container_supported_ = vm.containers != nullptr;
  SetProfiles(vm);
  RefreshContainerPicker(vm.containers, text);
  accent_ = vm.sidebar_creation->accent;
  RefreshControls();
  SyncAnimatedRows();
  if (!opening)
    return;
  Show(root_, true);
  if (context_.motion.Enabled(context_.brushes.high_contrast())) {
    auto visible = rows_;
    const auto end = std::ranges::remove_if(visible, [](const auto& row) {
                       return row.Visibility() == Visibility::Collapsed;
                     }).begin();
    motion_.Rise(
        std::span(visible.begin(), end),
        {{kForm.enter_damping, context_.motion.Duration(kForm.enter_period_ms)},
         0,
         context_.motion.Duration(kForm.stagger_ms),
         {0, kForm.offset, 0}});
  } else {
    Choreography::Snap(rows_, true);
  }
}

void SidebarSpaceCreation::SyncAnimatedRows() {
  for (std::size_t i = 0; i < rows_.size(); ++i) {
    const auto visibility = row_sources_[i].Child().Visibility();
    if (rows_[i].Visibility() != visibility)
      rows_[i].Visibility(visibility);
  }
}

bool SidebarSpaceCreation::FocusName(std::uint32_t serial) {
  if (!Matches(serial) || closing_)
    return false;
  root_.UpdateLayout();
  return name_.Focus(xaml::FocusState::Programmatic);
}

void SidebarSpaceCreation::OpenAccent() {
  if (!open_ || closing_ || accent_open_)
    return;
  if (!accent_flyout_) {
    accent_flyout_ = controls::Flyout();
    accent_flyout_.AreOpenCloseAnimationsEnabled(false);
    accent_flyout_.ShouldConstrainToRootBounds(false);
    accent_picker_ = controls::ColorPicker();
    accent_picker_.IsAlphaEnabled(false);
    Accessible(accent_picker_, accent_label_);
    accent_flyout_.Content(accent_picker_);
    const std::weak_ptr<int> weak = lifetime_;
    accent_closed_ =
        accent_flyout_.Closed(winrt::auto_revoke, [this, weak](auto&&, auto&&) {
          if (weak.expired() || accent_flyout_.IsOpen())
            return;
          accent_open_ = false;
          PopupClosed();
        });
    accent_changed_ = accent_picker_.ColorChanged(
        winrt::auto_revoke,
        [this](auto&&, const controls::ColorChangedEventArgs& args) {
          if (open_ && !closing_ && accent_open_) {
            const auto next = args.NewColor();
            context_.delegate.OnSpaceCreationAccentChanged(
                serial_, Color::FromArgb(255, next.R, next.G, next.B));
          }
        });
  }
  accent_picker_.Color(NativeColor(accent_));
  accent_open_ = true;
  try {
    ShowChromeFlyout(accent_flyout_, theme_);
  } catch (...) {
    accent_open_ = false;
    throw;
  }
}

bool SidebarSpaceCreation::PopupOwnsInput() const {
  return profile_.OwnsInput() || glyph_.OwnsInput() || accent_open_ ||
         container_.OwnsInput();
}

void SidebarSpaceCreation::ClosePopups() {
  glyph_.Close();
  container_.Close();
  profile_.Close();
  if (accent_flyout_ && accent_flyout_.IsOpen())
    accent_flyout_.Hide();
}

void SidebarSpaceCreation::PopupClosed() {
  context_.hover_changed();
  TryFinishClose();
}

void SidebarSpaceCreation::RequestClose(bool create) {
  if (!open_ || closing_ || composing_ ||
      (create && (!create_.IsEnabled() || PopupOwnsInput())))
    return;
  closing_ = true;
  create_on_close_ = create && !draft_;
  close_interaction_ = context_.input_generation();
  if (create && draft_) {
    const auto result = context_.delegate.OnSidebarSpaceCreationSubmitted(
        serial_, winrt::to_string(name_.Text()), glyph_.Value(), false,
        SelectedProfile(), {}, SelectedContainer());
    if (!result) {
      closing_ = false;
      Show(error_, true);
      SyncAnimatedRows();
      RefreshControls();
      return;
    }
  }
  content_.IsHitTestVisible(false);
  ClosePopups();
  if (!create || !context_.motion.Enabled(context_.brushes.high_contrast())) {
    FinishClose();
    return;
  }
  AnimateExit();
}

void SidebarSpaceCreation::AnimateExit() {
  const auto compositor = CompositorFor(content_);
  if (!exit_move_) {
    exit_move_ = compositor.CreateSpringVector3Animation();
    exit_move_.Target(L"Translation");
    exit_move_.FinalValue(
        winrt::Windows::Foundation::Numerics::float3{0, kForm.offset, 0});
    exit_move_.DelayBehavior(
        composition::AnimationDelayBehavior::SetInitialValueAfterDelay);
    exit_fade_ = compositor.CreateSpringScalarAnimation();
    exit_fade_.Target(L"Opacity");
    exit_fade_.FinalValue(0.0f);
    exit_fade_.DelayBehavior(
        composition::AnimationDelayBehavior::SetInitialValueAfterDelay);
  }
  const SpringSpec spring{kForm.enter_damping,
                          context_.motion.Duration(kForm.exit_ms)};
  Configure(exit_move_, spring);
  Configure(exit_fade_, spring);
  exit_.Begin(compositor);
  bool blur_available = true;
  if (!exit_blur_) {
    try {
      exit_blur_ =
          std::make_unique<SidebarCreationBlur>(compositor, rows_.size());
    } catch (const winrt::hresult_error&) {
      blur_available = false;
    }
  }
  float delay = 0;
  for (std::size_t i = rows_.size(); i-- > 0;) {
    const auto& row = rows_[i];
    if (row.Visibility() == Visibility::Collapsed)
      continue;
    if (blur_available) {
      try {
        exit_blur_->Start(i, row, row_sources_[i], delay, context_.motion);
      } catch (const winrt::hresult_error&) {
        ResetExitBlur();
        blur_available = false;
      }
    }
    exit_move_.DelayTime(Ms(delay));
    exit_fade_.DelayTime(Ms(delay));
    row.StartAnimation(exit_move_);
    row.StartAnimation(exit_fade_);
    delay += context_.motion.Duration(kForm.stagger_ms);
  }
  exit_.End([this] { FinishClose(); });
}

void SidebarSpaceCreation::ResetExitBlur() {
  if (exit_blur_)
    exit_blur_->Reset(row_sources_);
}

void SidebarSpaceCreation::FinishClose() {
  waiting_for_popups_ = true;
  TryFinishClose();
}

void SidebarSpaceCreation::TryFinishClose() {
  if (!waiting_for_popups_ || PopupOwnsInput())
    return;
  waiting_for_popups_ = false;
  const bool eligible_return =
      close_interaction_ == context_.input_generation();
  if (create_on_close_ && !eligible_return) {
    context_.delegate.OnSidebarSpaceCreationCanceled(serial_);
    Interrupt();
    return;
  }
  if (create_on_close_) {
    const auto result = context_.delegate.OnSidebarSpaceCreationSubmitted(
        serial_, winrt::to_string(name_.Text()), glyph_.Value(),
        profiles_shown_, SelectedProfile(),
        CreatingProfile() ? winrt::to_string(new_profile_.Text())
                          : std::string{},
        SelectedContainer());
    if (!result) {
      closing_ = false;
      content_.IsHitTestVisible(true);
      ResetExitBlur();
      Choreography::Snap(rows_, true);
      Show(error_, true);
      SyncAnimatedRows();
      RefreshControls();
      return;
    }
  } else {
    context_.delegate.OnSidebarSpaceCreationCanceled(serial_);
  }
  if (eligible_return)
    completed_interaction_ = close_interaction_;
}

std::optional<std::uint64_t> SidebarSpaceCreation::TakeCompletedInteraction() {
  return std::exchange(completed_interaction_, std::nullopt);
}

void SidebarSpaceCreation::Interrupt() {
  if (!open_)
    return;
  open_ = false;
  waiting_for_popups_ = false;
  closing_ = false;
  composing_ = false;
  exit_.Cancel();
  if (exit_move_) {
    for (const auto& row : rows_) {
      row.StopAnimation(exit_move_);
      row.StopAnimation(exit_fade_);
    }
  }
  ResetExitBlur();
  ClosePopups();
  Show(root_, false);
  Choreography::Snap(rows_, true);
}

}  // namespace kr::win
