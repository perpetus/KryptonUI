#include "krypton/ui/presentation/favorite_layout.hpp"

#include <algorithm>
#include <cmath>

namespace kr {

namespace {
std::size_t ColumnsFor(std::size_t count,
                       float width,
                       float gap,
                       float minimum,
                       const design::Tokens& tokens) noexcept {
  const auto& grid = tokens.essentials_grid;
  const bool paired = count == 2 || count == 4;
  const auto fraction = count == 6 || count == 9 ? grid.triple_fraction
                        : paired                 ? grid.paired_fraction
                        : count == 5 ? grid.five_fraction
                                     : tokens.spacing.favorite_min_fraction;
  if (count == 5)
    minimum = grid.five_minimum;
  const auto track = std::max(width * fraction, minimum);
  const auto fit =
      std::min(count, static_cast<std::size_t>(std::max(
                          1.0f, std::floor((width + gap) / (track + gap)))));
  return paired && fit > 1 ? fit - fit % 2 : fit;
}
}  // namespace

std::size_t FavoriteColumns(float width,
                            std::size_t count,
                            const design::Tokens& tokens) noexcept {
  if (count == 0)
    return 0;
  if (!std::isfinite(width) || width <= 0)
    return 1;
  const auto& spacing = tokens.spacing;
  const auto& grid = tokens.essentials_grid;
  return ColumnsFor(count, width, spacing.favorite_gap,
                    spacing.tab_height + grid.tab_height_outset, tokens);
}

}  // namespace kr
