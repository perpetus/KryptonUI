#pragma once

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>

#include "krypton/ui/presentation/page_menu_commands.hpp"

namespace kr::win {
struct ViewContext;

class PageMenuHeader {
 public:
  using Button = winrt::Microsoft::UI::Xaml::Controls::Button;
  using Grid = winrt::Microsoft::UI::Xaml::Controls::Grid;
  using Border = winrt::Microsoft::UI::Xaml::Controls::Border;
  using PathIcon = winrt::Microsoft::UI::Xaml::Controls::PathIcon;
  using TextBlock = winrt::Microsoft::UI::Xaml::Controls::TextBlock;

  PageMenuHeader(
      ViewContext& context,
      std::move_only_function<void(std::optional<std::int32_t>,
                                   std::optional<NavCommand>)> execute);
  void Update(const PageMenuCells& cells,
              const std::array<winrt::hstring, 6>& labels,
              bool symbols);
  [[nodiscard]] const Grid& Root() const noexcept { return root_; }
  bool FocusCell(bool first) const;
  bool Traverse(const winrt::Microsoft::UI::Xaml::DependencyObject& element,
                bool forward) const;
  [[nodiscard]] bool Owns(const winrt::Microsoft::UI::Xaml::DependencyObject&
                              element) const noexcept;

 private:
  struct Cell {
    Button button{nullptr};
    PathIcon icon{nullptr};
    TextBlock label{nullptr};
    Border divider{nullptr};
    Button::Click_revoker click;
    Button::KeyDown_revoker key;
    std::optional<NavCommand> navigation;
    std::optional<std::int32_t> command_id;
    winrt::hstring accessible;
  };

  void Key(std::size_t index,
           const winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs& args);
  bool MoveFocus(std::size_t from, bool forward, bool wrap) const;
  ViewContext& context_;
  std::move_only_function<void(std::optional<std::int32_t>,
                               std::optional<NavCommand>)>
      execute_;
  Grid root_;
  std::array<Cell, 6> cells_;
};
}  // namespace kr::win
