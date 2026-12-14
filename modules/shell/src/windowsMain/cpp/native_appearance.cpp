#include "native_appearance.hpp"

#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <algorithm>
#include <array>
#include <optional>
#include <unordered_map>

#include "krypton/ui/design/appearance_controls.generated.hpp"
#include "native_input.hpp"

namespace kr::win {
namespace {
namespace media = xaml::Media;
constexpr auto& kAppearance =
    design::kAppearanceControlsTokens.appearance_controls;

// Only shell addresses are registered here. Their destructors unlink them
// while XAML is alive, and the CRT owns no framework references.
thread_local NativeAppearance* first = nullptr;
thread_local NativeAppearance* current_appearance = nullptr;

xaml::CornerRadius Scale(xaml::CornerRadius radius, CornerStyle corners) {
  const auto resolve = [corners](double value) {
    return ResolveRadius(static_cast<float>(value), corners);
  };
  return {resolve(radius.TopLeft), resolve(radius.TopRight),
          resolve(radius.BottomRight), resolve(radius.BottomLeft)};
}

bool Same(const xaml::CornerRadius& a, const xaml::CornerRadius& b) {
  return a.TopLeft == b.TopLeft && a.TopRight == b.TopRight &&
         a.BottomRight == b.BottomRight && a.BottomLeft == b.BottomLeft;
}
}  // namespace

struct NativeAppearance::State {
  struct Element {
    winrt::weak_ref<xaml::DependencyObject> owner;
    xaml::CornerRadius authored_radius{}, applied_radius{};
    double authored_size = 0, applied_size = 0;
    bool radius = false, font = false;
    // The owner set a radius already resolved for the current style.
    bool resolved = false;
  };

  CornerStyle corners = CornerStyle::kRounded;
  // The style before the latest change; parts templated earlier show it.
  CornerStyle previous = CornerStyle::kRounded;
  std::uint32_t font_size = 0;
  std::unordered_map<void*, Element> elements;

  Element& Record(const xaml::DependencyObject& object) {
    auto& entry = elements[winrt::get_abi(object)];
    if (entry.owner.get() != object)
      entry = {.owner = winrt::make_weak(object)};
    return entry;
  }

  double ScaleFont(double size) const noexcept {
    return font_size ? size * font_size / kTokens.settings.body_size : size;
  }

  void Radius(const xaml::DependencyObject& object,
              const xaml::DependencyProperty& property) {
    const auto local =
        object.ReadLocalValue(property)
            .try_as<
                winrt::Windows::Foundation::IReference<xaml::CornerRadius>>();
    if (!local)
      return;
    auto& entry = Record(object);
    const auto current = local.Value();
    // The owner sets the next resolved value when it lays out again.
    if (entry.resolved && Same(current, entry.applied_radius))
      return;
    entry.resolved = false;
    if (!entry.radius || !Same(current, entry.applied_radius))
      entry.authored_radius = current;
    entry.radius = true;
    entry.applied_radius = Scale(entry.authored_radius, corners);
    if (!Same(current, entry.applied_radius))
      object.SetValue(property, winrt::box_value(entry.applied_radius));
  }

  void Font(const xaml::DependencyObject& object,
            const xaml::DependencyProperty& property,
            const media::FontFamily& family) {
    if (family) {
      const auto source = family.Source();
      if (source == winrt::to_hstring(kTokens.type.icon_family) ||
          source == winrt::to_hstring(kTokens.workspace_picker.emoji_family) ||
          source == L"Consolas")
        return;
    }
    const auto local =
        object.ReadLocalValue(property)
            .try_as<winrt::Windows::Foundation::IReference<double>>();
    if (!local)
      return;
    auto& entry = Record(object);
    const double current = local.Value();
    if (!entry.font || current != entry.applied_size)
      entry.authored_size = current;
    entry.font = true;
    entry.applied_size = ScaleFont(entry.authored_size);
    if (entry.applied_size != current)
      object.SetValue(property, winrt::box_value(entry.applied_size));
  }

  // WinUI templates take their corners from ControlCornerRadius and
  // OverlayCornerRadius, which Root() overrides. A part templated before the
  // override keeps the value it resolved then, so a corner that shows either
  // resource under this style, the previous one or the default maps back to
  // that resource. Any other template radius, such as a toggle knob's circle,
  // is the control's own geometry and stays as it is.
  std::optional<double> ResourceRadius(double value) const noexcept {
    if (value == 0)
      return 0.0;
    for (const auto style : {corners, previous, CornerStyle::kRounded})
      for (const float base : {kAppearance.control_resource_radius,
                               kAppearance.overlay_resource_radius})
        if (value == ResolveRadius(base, style))
          return base;
    return std::nullopt;
  }

  void TemplateRadius(const xaml::DependencyObject& object,
                      const xaml::DependencyProperty& property) {
    const auto local =
        object.ReadLocalValue(property)
            .try_as<
                winrt::Windows::Foundation::IReference<xaml::CornerRadius>>();
    if (!local)
      return;
    const auto current = local.Value();
    xaml::CornerRadius authored{};
    const auto found = elements.find(winrt::get_abi(object));
    if (found != elements.end() && found->second.radius &&
        found->second.owner.get() == object &&
        Same(current, found->second.applied_radius)) {
      authored = found->second.authored_radius;
    } else {
      const std::array mapped{ResourceRadius(current.TopLeft),
                              ResourceRadius(current.TopRight),
                              ResourceRadius(current.BottomRight),
                              ResourceRadius(current.BottomLeft)};
      if (!std::ranges::all_of(
              mapped, [](const auto& value) { return value.has_value(); }))
        return;
      authored = {*mapped[0], *mapped[1], *mapped[2], *mapped[3]};
      // A square part can't tell which resource it came from.
      if (Same(authored, {}))
        return;
    }
    auto& entry = Record(object);
    entry.radius = true;
    entry.resolved = false;
    entry.authored_radius = authored;
    entry.applied_radius = Scale(authored, corners);
    if (!Same(current, entry.applied_radius))
      object.SetValue(property, winrt::box_value(entry.applied_radius));
  }

  void Corner(const xaml::DependencyObject& object,
              const xaml::DependencyProperty& property,
              bool authored) {
    if (authored)
      Radius(object, property);
    else
      TemplateRadius(object, property);
  }

  // A popup inside a control's template, such as a ComboBox's, holds
  // template parts; a popup Krypton creates holds Krypton's own content.
  static bool InTemplate(const xaml::DependencyObject& node) {
    for (auto parent = media::VisualTreeHelper::GetParent(node); parent;
         parent = media::VisualTreeHelper::GetParent(parent)) {
      if (parent.try_as<controls::ContentPresenter>() ||
          parent.try_as<controls::ItemsPresenter>())
        return false;
      if (parent.try_as<controls::Control>())
        return true;
    }
    return false;
  }

  // Composition shapes and clips are left alone. Their owners already resolve
  // radii through ChromeRadius whenever they lay out, so scaling them here
  // would apply the style twice, and composition objects don't support weak
  // references.
  // `authored` is false inside a control's template: its visual children come
  // from WinUI, and its own content comes back through a presenter.
  void Walk(const xaml::DependencyObject& root, bool authored) {
    if (const auto element = root.try_as<xaml::FrameworkElement>()) {
      if (const auto control = element.try_as<controls::Control>()) {
        if (corners != CornerStyle::kRounded || !elements.empty())
          Corner(root, controls::Control::CornerRadiusProperty(), authored);
        if (font_size || !elements.empty())
          Font(root, controls::Control::FontSizeProperty(),
               control.FontFamily());
      } else if (const auto text = element.try_as<controls::TextBlock>()) {
        if (font_size || !elements.empty())
          Font(root, controls::TextBlock::FontSizeProperty(),
               text.FontFamily());
        for (const auto& item : text.Inlines())
          Inline(item);
      } else if (const auto rich = element.try_as<controls::RichTextBlock>()) {
        Font(root, controls::RichTextBlock::FontSizeProperty(),
             rich.FontFamily());
        for (const auto& block : rich.Blocks())
          if (const auto paragraph = block.try_as<xaml::Documents::Paragraph>())
            for (const auto& item : paragraph.Inlines())
              Inline(item);
      } else if (element.try_as<controls::Border>()) {
        Corner(root, controls::Border::CornerRadiusProperty(), authored);
      } else if (element.try_as<controls::Grid>()) {
        Corner(root, controls::Grid::CornerRadiusProperty(), authored);
      } else if (element.try_as<controls::StackPanel>()) {
        Corner(root, controls::StackPanel::CornerRadiusProperty(), authored);
      }
    }
    bool children = authored;
    if (root.try_as<controls::ContentPresenter>() ||
        root.try_as<controls::ItemsPresenter>())
      children = true;
    else if (root.try_as<controls::Control>())
      children = false;
    const auto count = media::VisualTreeHelper::GetChildrenCount(root);
    for (int i = 0; i < count; ++i)
      Walk(media::VisualTreeHelper::GetChild(root, i), children);
  }

  void Inline(const xaml::Documents::Inline& item) {
    Font(item, xaml::Documents::TextElement::FontSizeProperty(),
         item.FontFamily());
    if (const auto span = item.try_as<xaml::Documents::Span>())
      for (const auto& child : span.Inlines())
        Inline(child);
  }

  void Root(const xaml::FrameworkElement& root) {
    const auto resources = root.Resources();
    const auto control = winrt::box_value(L"ControlCornerRadius");
    const auto overlay = winrt::box_value(L"OverlayCornerRadius");
    if (corners == CornerStyle::kRounded) {
      if (resources.HasKey(control))
        resources.Remove(control);
      if (resources.HasKey(overlay))
        resources.Remove(overlay);
    } else {
      // Relative to WinUI's own values, so Rounded keeps today's controls.
      resources.Insert(control,
                       winrt::box_value(UniformCorners(ResolveRadius(
                           kAppearance.control_resource_radius, corners))));
      resources.Insert(overlay,
                       winrt::box_value(UniformCorners(ResolveRadius(
                           kAppearance.overlay_resource_radius, corners))));
    }
    Walk(root, true);
    if (const auto xaml_root = root.XamlRoot())
      for (const auto& popup :
           media::VisualTreeHelper::GetOpenPopupsForXamlRoot(xaml_root))
        if (const auto child = popup.Child())
          Walk(child, !InTemplate(popup));
  }
};

NativeAppearance::NativeAppearance(const NativeInput& input,
                                   NativeTypography& typography) noexcept
    : input_(input), typography_(typography), next_(first) {
  first = this;
}

NativeAppearance::Scope::Scope(NativeAppearance* appearance) noexcept
    : previous_(current_appearance) {
  if (appearance)
    current_appearance = appearance;
}

NativeAppearance::Scope::~Scope() {
  current_appearance = previous_;
}

NativeAppearance* NativeAppearance::For(const xaml::FrameworkElement& element) {
  if (current_appearance)
    return current_appearance;
  if (!element)
    return nullptr;
  const auto root = element.XamlRoot();
  if (!root)
    return nullptr;
  for (const auto& target : NativeInputTarget::Roots())
    if (target.XamlRoot() == root)
      for (auto* item = first; item; item = item->next_)
        if (item->input_.Owns(target.window))
          return item;
  return nullptr;
}

xaml::CornerRadius NativeAppearance::Corners(
    const xaml::FrameworkElement& element,
    xaml::CornerRadius radius) {
  if (!state_ || state_->corners == CornerStyle::kRounded)
    return radius;
  const auto applied = Scale(radius, state_->corners);
  auto& entry = state_->Record(element);
  entry.radius = true;
  entry.resolved = false;
  entry.authored_radius = radius;
  entry.applied_radius = applied;
  return applied;
}

void NativeAppearance::Resolved(const xaml::FrameworkElement& element,
                                xaml::CornerRadius radius) {
  if (!state_)
    return;
  auto& entry = state_->Record(element);
  entry.radius = true;
  entry.resolved = true;
  entry.authored_radius = radius;
  entry.applied_radius = radius;
}

double NativeAppearance::FontSize(const xaml::DependencyObject& element,
                                  double size) {
  if (!state_ || !state_->font_size)
    return size;
  const auto applied = state_->ScaleFont(size);
  auto& entry = state_->Record(element);
  entry.font = true;
  entry.authored_size = size;
  entry.applied_size = applied;
  return applied;
}

double NativeAppearance::Radius(double radius) const noexcept {
  return state_ ? ResolveRadius(static_cast<float>(radius), state_->corners)
                : radius;
}

xaml::CornerRadius ChromeCorners(const xaml::FrameworkElement& element,
                                 xaml::CornerRadius radius) {
  if (auto* appearance = NativeAppearance::For(element))
    return appearance->Corners(element, radius);
  return radius;
}

void NoteResolvedCorners(const xaml::FrameworkElement& element,
                         xaml::CornerRadius radius) {
  if (auto* appearance = NativeAppearance::For(element))
    appearance->Resolved(element, radius);
}

double ChromeFontSize(const xaml::DependencyObject& element, double size) {
  if (auto* appearance = NativeAppearance::For(
          current_appearance ? nullptr
                             : element.try_as<xaml::FrameworkElement>()))
    return appearance->FontSize(element, size);
  return size;
}

double ChromeRadius(const xaml::FrameworkElement& element, double radius) {
  if (const auto* appearance = NativeAppearance::For(element))
    return appearance->Radius(radius);
  return radius;
}

NativeAppearance::~NativeAppearance() {
  for (auto** entry = &first; *entry; entry = &(*entry)->next_) {
    if (*entry == this) {
      *entry = next_;
      return;
    }
  }
}

void NativeAppearance::Apply(CornerStyle corners, std::uint32_t font_size) {
  if (!state_ && corners == CornerStyle::kRounded && !font_size)
    return;
  if (!state_)
    state_ = std::make_unique<State>();
  if (state_->corners == corners && state_->font_size == font_size)
    return;
  state_->previous = state_->corners;
  state_->corners = corners;
  state_->font_size = font_size;
  std::erase_if(state_->elements,
                [](const auto& entry) { return !entry.second.owner.get(); });
  for (const auto& target : NativeInputTarget::Roots())
    if (target.element && input_.Owns(target.window))
      state_->Root(target.element);
  if (corners == CornerStyle::kRounded && !font_size)
    state_.reset();
}

void NativeAppearance::RootAdded(HWND window,
                                 const xaml::FrameworkElement& root) noexcept {
  for (auto* current = first; current; current = current->next_) {
    if (current->state_ && current->input_.Owns(window)) {
      try {
        current->state_->Root(root);
      } catch (const winrt::hresult_error&) {
        // An island can be registered before its native tree is connected.
      }
      return;
    }
  }
}
}  // namespace kr::win
