#pragma once

#include <algorithm>
#include <span>

#include "krypton/ui/model/model.hpp"

namespace kr {
// Visit the rows of one menu page. Compact pages normalize separators only
// when filtering, so legacy and fully expanded pages keep their exact order.
template <class Append, class Skip>
bool AppendContextMenuRows(std::span<const MenuItem> items,
                           bool full,
                           Append append,
                           Skip skip) {
  const bool compact =
      !full && std::ranges::any_of(items, [&](const MenuItem& item) {
        return item.more && item.IsVisible() && !skip(item);
      });
  const bool normalize = compact || std::ranges::any_of(items, skip);
  const MenuItem* separator = nullptr;
  bool has_action = false;
  for (const auto& item : items) {
    if (!item.IsVisible() || skip(item) || (compact && item.more))
      continue;
    if (normalize && item.type == MenuItemType::kSeparator) {
      if (has_action && !separator)
        separator = &item;
      continue;
    }
    if (separator)
      append(*separator);
    append(item);
    separator = nullptr;
    has_action = true;
  }
  return compact;
}
}  // namespace kr
