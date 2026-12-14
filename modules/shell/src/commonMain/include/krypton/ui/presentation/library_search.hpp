#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace kr {
enum class LibrarySection : std::uint32_t;
enum class UiText : std::size_t;

[[nodiscard]] bool LibraryHasLocalSearch(LibrarySection section) noexcept;
[[nodiscard]] UiText LibrarySearchPlaceholder(LibrarySection section) noexcept;
[[nodiscard]] bool LibrarySearchMatches(std::string_view text,
                                        std::string_view query) noexcept;
}  // namespace kr
