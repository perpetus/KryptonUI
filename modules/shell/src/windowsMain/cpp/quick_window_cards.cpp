#include "quick_window_cards.hpp"

#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "icon_view.hpp"
#include "native_appearance.hpp"

namespace kr::win {
namespace {
constexpr auto& kQuick = kTokens.quick_window;

std::pair<std::wstring, std::wstring> AroundArgument(
    std::wstring_view pattern) {
  const auto marker = pattern.find(L"{0}");
  if (marker == std::wstring_view::npos)
    return {std::wstring(pattern) + L" ", {}};
  return {std::wstring(pattern.substr(0, marker)),
          std::wstring(pattern.substr(marker + 3))};
}

void SetText(const controls::TextBlock& label, const winrt::hstring& text) {
  if (label.Text() != text)
    label.Text(text);
}
}  // namespace

std::unique_ptr<QuickWindowCards::Card> QuickWindowCards::Create(
    DownloadId id) {
  auto card = std::make_unique<Card>(parent_);
  card->surface.Ensure();
  const auto& root = card->surface.Root();
  root.AllowFocusOnInteraction(false);
  card->frame = controls::Border();
  SetChromeCorners(card->frame, UniformCorners(id ? kQuick.download_radius
                                                  : kQuick.intro_radius));
  const auto x =
      id ? kQuick.download_padding_inline : kQuick.intro_padding_inline;
  const auto y =
      id ? kQuick.download_padding_block : kQuick.intro_padding_block;
  card->frame.Padding({x, y, x, y});

  controls::Grid content;
  if (id)
    AddColumn(content, 0, xaml::GridUnitType::Auto);
  AddColumn(content, 1, xaml::GridUnitType::Star);
  AddColumn(content, 0, xaml::GridUnitType::Auto);
  card->frame.Child(content);
  controls::StackPanel labels;
  labels.VerticalAlignment(xaml::VerticalAlignment::Center);
  labels.Spacing(id ? 0 : kQuick.intro_gap);
  card->title = Label(L"", id ? kTokens.type.size : kQuick.intro_title_size);
  card->title.FontWeight(id ? kMedium : kSemiBold);
  card->subtitle = Label(L"", kQuick.card_text_size);
  if (!id) {
    card->title.TextWrapping(xaml::TextWrapping::Wrap);
    card->subtitle.TextWrapping(xaml::TextWrapping::Wrap);
  }
  labels.Children().Append(card->title);
  labels.Children().Append(card->subtitle);
  controls::Grid::SetColumn(labels, id ? 1 : 0);
  content.Children().Append(labels);

  card->dismiss = PackButton(
      context_.icons, context_.brushes, IconRole::kClose, L"",
      [this, id] { context_.delegate.OnQuickWindowNoticeDismissed(id); },
      kQuick.chevron_size);
  const auto button = card->dismiss->control;
  button.ClearValue(xaml::FrameworkElement::WidthProperty());
  button.ClearValue(xaml::FrameworkElement::HeightProperty());
  button.MinWidth(0);
  button.MinHeight(0);
  button.Margin({});
  button.Padding(UniformThickness(kQuick.dismiss_padding));
  SetChromeCorners(button, UniformCorners(kQuick.dismiss_radius));
  button.IsTabStop(false);
  button.AllowFocusOnInteraction(false);
  button.VerticalAlignment(xaml::VerticalAlignment::Top);
  controls::Grid::SetColumn(button, id ? 2 : 1);
  card->entered = button.PointerEntered(
      winrt::auto_revoke,
      [this, glyph = card->dismiss->icon->Root(), button](auto&&, auto&&) {
        if (context_.pointer_over(button))
          glyph.Opacity(1);
      });
  card->exited = button.PointerExited(
      winrt::auto_revoke,
      [this, glyph = card->dismiss->icon->Root(), button](auto&&, auto&&) {
        if (!context_.pointer_over(button))
          glyph.Opacity(
              context_.brushes.high_contrast() ? 1 : kQuick.dismiss_opacity);
      });
  content.Children().Append(button);

  if (id) {
    controls::Grid progress;
    progress.Width(kQuick.download_ring);
    progress.Height(kQuick.download_ring);
    progress.Margin({0, 0, kQuick.download_icon_gap, 0});
    card->ring = controls::ProgressRing();
    card->ring.IsIndeterminate(false);
    card->ring.IsActive(true);
    card->ring.Maximum(1);
    card->ring.Width(kQuick.download_ring);
    card->ring.Height(kQuick.download_ring);
    card->ring.IsHitTestVisible(false);
    card->icon = Glyph(L"\uE8A5", kQuick.download_icon);
    card->icon.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    card->icon.VerticalAlignment(xaml::VerticalAlignment::Center);
    progress.Children().Append(card->ring);
    progress.Children().Append(card->icon);
    content.Children().Append(progress);
  }
  root.Children().Append(card->frame);
  return card;
}

void QuickWindowCards::SetGlow(Card& card, float width, float height) {
  const bool enabled =
      !context_.brushes.high_contrast() && context_.brushes.show_shadows();
  if (!enabled && !card.glow)
    return;
  if (!card.glow) {
    using winrt::Microsoft::UI::Composition::CompositionDropShadowSourcePolicy;
    using xaml::Hosting::ElementCompositionPreview;
    const auto& root = card.surface.Root();
    controls::Grid floor;
    floor.IsHitTestVisible(false);
    root.Children().InsertAt(0, floor);
    const auto compositor =
        ElementCompositionPreview::GetElementVisual(root).Compositor();
    card.glow = compositor.CreateLayerVisual();
    card.glow_shape = compositor.CreateRoundedRectangleGeometry();
    const auto shape = compositor.CreateSpriteShape(card.glow_shape);
    shape.FillBrush(compositor.CreateColorBrush(
        NativeColor(Color{kQuick.download_glow_ink})));
    const auto shapes = compositor.CreateShapeVisual();
    shapes.RelativeSizeAdjustment({1, 1});
    shapes.Shapes().Append(shape);
    card.glow.Children().InsertAtTop(shapes);
    const auto shadow = compositor.CreateDropShadow();
    shadow.SourcePolicy(
        CompositionDropShadowSourcePolicy::InheritFromVisualContent);
    shadow.BlurRadius(kQuick.download_glow_radius +
                      kQuick.download_glow_spread);
    shadow.Opacity(kQuick.download_glow_opacity);
    card.glow.Shadow(shadow);
    ElementCompositionPreview::SetElementChildVisual(floor, card.glow);
  }
  const auto inset = kQuick.overlay_inset;
  const winrt::Windows::Foundation::Numerics::float2 size{width + 2 * inset,
                                                          height + 2 * inset};
  if (card.glow.Size() != size) {
    card.glow.Size(size);
    card.glow_shape.Offset({inset, inset});
    card.glow_shape.Size({width, height});
  }
  const auto radius =
      static_cast<float>(ChromeRadius(card.frame, kQuick.download_radius));
  if (card.glow_shape.CornerRadius().x != radius)
    card.glow_shape.CornerRadius({radius, radius});
  if (card.glow.IsVisible() != enabled)
    card.glow.IsVisible(enabled);
}

void QuickWindowCards::Palette(Card& card,
                               bool intro,
                               Color accent,
                               Color primary) {
  auto& brushes = context_.brushes;
  const bool contrast = brushes.high_contrast();
  const auto ink =
      intro && !contrast ? brushes.For(Color{kQuick.intro_ink}) : brushes.text;
  const auto background = brushes.dark()
                              ? Mix(Color{kQuick.download_dark_base}, primary,
                                    kQuick.download_dark_accent_mix)
                              : Mix(Color{kQuick.download_light_base}, primary,
                                    kQuick.download_light_accent_mix);
  const auto fill =
      contrast ? brushes.overlay : brushes.For(intro ? accent : background);
  if (card.frame.Background() != fill)
    card.frame.Background(fill);
  if (card.title.Foreground() != ink) {
    card.title.Foreground(ink);
    card.subtitle.Foreground(ink);
    card.dismiss->icon->SetBrush(ink);
    if (card.icon)
      card.icon.Foreground(ink);
  }
  if (card.ring) {
    const auto ring = contrast ? brushes.text : brushes.For(accent);
    if (card.ring.Foreground() != ring)
      card.ring.Foreground(ring);
  }
  const double opacity = contrast ? 1
                         : intro  ? kQuick.intro_text_opacity
                                  : kQuick.download_status_opacity;
  if (card.subtitle.Opacity() != opacity)
    card.subtitle.Opacity(opacity);
  const double dismiss_opacity =
      contrast || context_.pointer_over(card.dismiss->control)
          ? 1
          : kQuick.dismiss_opacity;
  if (card.dismiss->icon->Root().Opacity() != dismiss_opacity)
    card.dismiss->icon->Root().Opacity(dismiss_opacity);
}

void QuickWindowCards::Hide(Card& card) {
  if (!std::exchange(card.shown, false))
    return;
  card.surface.Hide([this, weak = std::weak_ptr<int>(lifetime_)] {
    if (!weak.expired())
      context_.hover_changed();
  });
}

float QuickWindowCards::RenderIntro(const ShellViewModel& vm,
                                    Rect page,
                                    float scale) {
  if (!vm.quick_window.info->show_intro) {
    if (intro_)
      Hide(*intro_);
    return 0;
  }
  const auto& binding = vm.quick_window.info->close_shortcut;
  if (!intro_ || vm.changed.Has(Dirty::kText) ||
      intro_->subtitle_value != binding) {
    if (!intro_)
      intro_ = Create({});
    intro_->subtitle_value = binding;
    const auto [prefix, suffix] =
        AroundArgument(NativeText(UiText::kQuickWindowIntroPrefix, vm.text));
    auto inlines = intro_->title.Inlines();
    inlines.Clear();
    for (const auto& text :
         {winrt::hstring(prefix), NativeText(UiText::kQuickWindowName, vm.text),
          winrt::hstring(suffix)}) {
      xaml::Documents::Run run;
      run.Text(text);
      if (inlines.Size() == 1)
        run.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
      inlines.Append(run);
    }
    if (binding.empty()) {
      intro_->subtitle.Text(NativeText(UiText::kQuickWindowIntro, vm.text));
    } else {
      const auto [before, after] = AroundArgument(
          NativeText(UiText::kQuickWindowIntroWithShortcut, vm.text));
      intro_->subtitle.Text(
          winrt::hstring(before + winrt::to_hstring(binding).c_str() + after));
    }
    SetButtonText(*intro_->dismiss,
                  NativeText(UiText::kQuickWindowDismissIntro, vm.text));
  }
  Palette(*intro_, true, vm.library.palette.accent, vm.theme.accent);
  const auto width = std::min(kQuick.intro_width, page.width);
  intro_->frame.Measure({width, page.height});
  const auto height = std::min(page.height, intro_->frame.DesiredSize().Height);
  intro_->shown = height > 0;
  intro_->surface.Show({page.right() - width, page.y, width, height}, scale,
                       context_.brushes.element_theme());
  return height;
}

void QuickWindowCards::RenderDownloads(const ShellViewModel& vm,
                                       Rect page,
                                       float scale) {
  ++generation_;
  const auto width = std::min(page.width, kQuick.download_width);
  const auto height = kQuick.download_ring + 2 * kQuick.download_padding_block;
  const auto gap = kQuick.gap;
  const auto columns = std::max<std::size_t>(
      1, static_cast<std::size_t>((page.width + gap) / (width + gap)));
  const auto rows = static_cast<std::size_t>(
      std::max(0.0f, std::floor((page.height + gap) / (height + gap))));
  const auto all = vm.quick_window.downloads;
  const auto items = all.last(std::min(all.size(), columns * rows));
  for (std::size_t index = 0; index < items.size(); ++index) {
    const auto* it = &items[index];
    const float x =
        page.x + static_cast<float>(index % columns) * (width + gap);
    const float bottom =
        page.bottom() - static_cast<float>(index / columns) * (height + gap);
    auto& entry = downloads_[it->id];
    const bool created = !entry;
    if (created)
      entry = Create(it->id);
    auto& card = *entry;
    card.seen = generation_;
    if (created || vm.changed.Has(Dirty::kText))
      SetButtonText(*card.dismiss,
                    NativeText(UiText::kQuickWindowDismissDownload, vm.text));
    if (card.title_value != it->file_name) {
      card.title_value = it->file_name;
      SetText(card.title, winrt::to_hstring(card.title_value));
      SetToolTip(card.title, card.title.Text());
    }
    if (card.subtitle_value != it->status) {
      card.subtitle_value = it->status;
      SetText(card.subtitle, winrt::to_hstring(card.subtitle_value));
    }
    const auto ring = it->state == DownloadState::kInProgress
                          ? xaml::Visibility::Visible
                          : xaml::Visibility::Collapsed;
    if (card.ring.Visibility() != ring)
      card.ring.Visibility(ring);
    if (card.ring.Value() != it->progress)
      card.ring.Value(it->progress);
    const double opacity = it->state == DownloadState::kComplete ||
                                   context_.brushes.high_contrast()
                               ? 1
                               : kQuick.download_pending_opacity;
    if (card.icon.Opacity() != opacity)
      card.icon.Opacity(opacity);
    Palette(card, false, vm.library.palette.accent, vm.theme.accent);
    const auto inset = kQuick.overlay_inset;
    const auto margin = UniformThickness(inset);
    if (card.frame.Margin() != margin)
      card.frame.Margin(margin);
    SetGlow(card, width, height);
    card.shown = true;
    card.surface.Show({x - inset, bottom - height - inset, width + 2 * inset,
                       height + 2 * inset},
                      scale, context_.brushes.element_theme(), inset);
  }
  std::erase_if(downloads_, [this](auto& entry) {
    auto& card = *entry.second;
    if (card.seen == generation_)
      return false;
    Hide(card);
    return !card.surface.IsClosing();
  });
}

void QuickWindowCards::Render(const ShellViewModel& vm,
                              bool presented,
                              float scale) {
  auto page = vm.layout.card;
  page.x += kQuick.overlay_inset;
  page.y += kQuick.overlay_inset;
  page.width -= 2 * kQuick.overlay_inset;
  page.height -= 2 * kQuick.overlay_inset;
  if (!presented || vm.header.fullscreen || page.empty() ||
      !vm.quick_window.info || !vm.quick_window.info->notices_available) {
    Hide();
    return;
  }
  const float intro = RenderIntro(vm, page, scale);
  if (intro > 0) {
    page.y += intro + kQuick.gap;
    page.height -= intro + kQuick.gap;
  }
  RenderDownloads(vm, page, scale);
}

void QuickWindowCards::Hide() noexcept {
  if (intro_)
    Hide(*intro_);
  for (const auto& [id, card] : downloads_)
    Hide(*card);
}

void GlancePromptCard::Ensure() {
  if (frame_)
    return;
  surface_.Ensure();
  const auto& root = surface_.Root();
  context_.brushes.Install(root);
  root.AllowFocusOnInteraction(false);
  frame_ = controls::Border();
  SetChromeCorners(frame_, UniformCorners(kQuick.intro_radius));
  frame_.Padding({kQuick.intro_padding_inline, kQuick.intro_padding_block,
                  kQuick.intro_padding_inline, kQuick.intro_padding_block});
  controls::Grid columns;
  AddColumn(columns, 1, xaml::GridUnitType::Star);
  AddColumn(columns, 0, xaml::GridUnitType::Auto);
  columns.ColumnSpacing(kQuick.intro_gap);
  controls::StackPanel content;
  content.Spacing(kQuick.gap);
  title_ = Label(L"", kQuick.intro_title_size);
  title_.FontWeight(kSemiBold);
  title_.TextWrapping(xaml::TextWrapping::Wrap);
  detail_ = Label(L"", kQuick.card_text_size);
  detail_.TextWrapping(xaml::TextWrapping::Wrap);
  content.Children().Append(title_);
  content.Children().Append(detail_);
  controls::StackPanel actions;
  actions.Orientation(controls::Orientation::Horizontal);
  actions.Spacing(kQuick.gap);
  keep_ = controls::Button();
  turn_off_ = controls::Button();
  for (const auto& button : {keep_, turn_off_}) {
    button.AllowFocusOnInteraction(false);
    button.Padding({kTokens.settings.button_padding_inline,
                    kTokens.settings.button_padding_block,
                    kTokens.settings.button_padding_inline,
                    kTokens.settings.button_padding_block});
    actions.Children().Append(button);
  }
  kept_ =
      keep_.Click(winrt::auto_revoke, [this](auto&&, auto&&) { Answer(true); });
  turned_off_ = turn_off_.Click(winrt::auto_revoke,
                                [this](auto&&, auto&&) { Answer(false); });
  content.Children().Append(actions);
  columns.Children().Append(content);

  dismiss_ = PackButton(
      context_.icons, context_.brushes, IconRole::kClose, L"",
      [this] { Answer(true); }, kQuick.chevron_size);
  const auto& button = dismiss_->control;
  button.AllowFocusOnInteraction(false);
  button.ClearValue(xaml::FrameworkElement::WidthProperty());
  button.ClearValue(xaml::FrameworkElement::HeightProperty());
  button.MinWidth(0);
  button.MinHeight(0);
  button.Margin({});
  button.Padding(UniformThickness(kQuick.dismiss_padding));
  SetChromeCorners(button, UniformCorners(kQuick.dismiss_radius));
  button.VerticalAlignment(xaml::VerticalAlignment::Top);
  controls::Grid::SetColumn(button, 1);
  columns.Children().Append(button);
  frame_.Child(columns);
  root.Children().Append(frame_);
}

void GlancePromptCard::Render(const GlanceState* prompt,
                              const ShellViewModel& vm,
                              Rect client,
                              float scale) {
  if (!prompt || answered_ == prompt->identity) {
    Hide();
    return;
  }
  const auto page = prompt->prompt_bounds;
  const float x = std::max(client.x, page.x) + kQuick.overlay_inset;
  const float y = std::max(client.y, page.y) + kQuick.overlay_inset;
  const float right =
      std::min(client.right(), page.right()) - kQuick.overlay_inset;
  const float bottom =
      std::min(client.bottom(), page.bottom()) - kQuick.overlay_inset;
  if (right <= x || bottom <= y) {
    Hide();
    return;
  }
  const bool created = !frame_;
  Ensure();
  if (created || vm.changed.Has(Dirty::kText)) {
    SetText(title_, NativeText(UiText::kGlancePromptTitle, vm.text));
    SetText(detail_, NativeText(UiText::kGlancePromptDetail, vm.text));
    keep_.Content(
        winrt::box_value(NativeText(UiText::kGlancePromptKeep, vm.text)));
    turn_off_.Content(
        winrt::box_value(NativeText(UiText::kGlancePromptTurnOff, vm.text)));
    SetButtonText(*dismiss_, NativeText(UiText::kGlancePromptDismiss, vm.text));
  }
  auto& brushes = context_.brushes;
  const auto fill = brushes.high_contrast()
                        ? brushes.overlay
                        : brushes.For(vm.library.palette.accent);
  const auto ink = brushes.high_contrast()
                       ? brushes.text
                       : brushes.For(Color{kQuick.intro_ink});
  if (frame_.Background() != fill)
    frame_.Background(fill);
  if (title_.Foreground() != ink) {
    title_.Foreground(ink);
    detail_.Foreground(ink);
    dismiss_->icon->SetBrush(ink);
  }
  const auto width = std::min(kQuick.intro_width, right - x);
  frame_.Measure({width, bottom - y});
  const auto height = frame_.DesiredSize().Height;
  if (height <= 0 || height > bottom - y) {
    Hide();
    return;
  }
  const Rect bounds{right - width, y, width, height};
  const auto theme = brushes.element_theme();
  if (!visible_ || bounds_ != bounds || scale_ != scale || theme_ != theme) {
    surface_.Show(bounds, scale, theme);
    bounds_ = bounds;
    scale_ = scale;
    theme_ = theme;
  }
  identity_ = prompt->identity;
  visible_ = true;
}

void GlancePromptCard::Hide() noexcept {
  if (!std::exchange(visible_, false))
    return;
  identity_.reset();
  closing_();
  surface_.Hide([this, weak = std::weak_ptr<int>(lifetime_)] {
    if (!weak.expired())
      closed_();
  });
}

bool GlancePromptCard::Answer(bool keep) {
  if (!visible_ || !identity_)
    return false;
  const auto identity = *identity_;
  answered_ = identity;
  Hide();
  context_.delegate.OnGlancePromptAnswered(identity, keep);
  return true;
}

bool GlancePromptCard::Focus() {
  return visible_ && surface_.IsReady() &&
         keep_.Focus(xaml::FocusState::Keyboard);
}

}  // namespace kr::win
