#include <algorithm>

#include "krypton/ui/shell/shell.hpp"

namespace kr {
namespace {
bool ShowsSpaces(const LibraryState& library) noexcept {
  return library.open && library.section == LibrarySection::kSpaces;
}
}  // namespace

void BrowserPort::MoveLibrarySpace(SpaceId space, std::size_t index) const {
  if (KR_HAS_SLOT(&table_, KrBrowser, move_space) && table_.move_space)
    (void)table_.move_space(table_.self, space.value, index);
}

void BrowserPort::MoveLibrarySpaceTab(TabId tab,
                                      SpaceId space,
                                      std::size_t index) const {
  if (KR_HAS_SLOT(&table_, KrBrowser, move_space_tab) && table_.move_space_tab)
    (void)table_.move_space_tab(table_.self, tab.value, space.value, index);
}

void Shell::OnLibrarySpaceCreate() {
  const auto& library = store_.library();
  if (library.open || library.section != LibrarySection::kSpaces ||
      !browser_.CanEditWorkspaces() ||
      !view_->AutomaticAddressFocusGeneration(true))
    return;
  (void)ShowWorkspaceEditor({});
}

void Shell::OnLibraryViewportChanged() {
  if (ShowsSpaces(store_.library())) {
    (void)store_.EditLibrary();
    ScheduleRender();
  }
}

void Shell::OnLibrarySpaceEdit(SpaceId id,
                               std::string_view name,
                               std::string_view glyph) {
  if (!ShowsSpaces(store_.library()) || !browser_.CanEditWorkspaces())
    return;
  const auto* space = store_.FindSpace(id);
  if (!space || (space->name == name && space->glyph == glyph))
    return;
  if (const auto value = PrepareWorkspaceEdit(WorkspaceEditKind::kUpsert, space,
                                              false, name, glyph, space->color))
    browser_.EditWorkspace(WorkspaceEditKind::kUpsert, *value);
}

void Shell::OnLibrarySpaceTheme(SpaceId id) {
  if (!ShowsSpaces(store_.library()) || !store_.FindSpace(id) ||
      !browser_.CanEditTheme())
    return;
  OnLibraryDismissed();
  (void)ShowThemeEditor(id);
}

void Shell::OnLibrarySpaceMove(SpaceId id, std::size_t index) {
  const auto spaces = store_.spaces();
  const auto found = std::ranges::find(spaces, id, &Space::id);
  if (ShowsSpaces(store_.library()) && found != spaces.end() &&
      index < spaces.size() &&
      static_cast<std::size_t>(found - spaces.begin()) != index)
    browser_.MoveLibrarySpace(id, index);
}

void Shell::OnLibrarySpaceTabMove(TabId id, SpaceId space, std::size_t index) {
  const auto* tab = store_.FindTab(id);
  if (!ShowsSpaces(store_.library()) || !tab || !store_.FindSpace(space) ||
      tab->space == space || tab->folder || store_.SplitForTab(id) ||
      store_.IsTransientTab(id) ||
      tab->flags.HasAny(TabFlag::kFavorite | TabFlag::kPinned))
    return;
  const auto source_profile = ContainerProfile(tab->space);
  const auto destination_profile = ContainerProfile(space);
  if (!source_profile || source_profile != destination_profile)
    return;
  if (id != store_.active_tab()) {
    browser_.MoveLibrarySpaceTab(id, space, index);
    return;
  }
  // The active-tab path follows the tab and takes a strip-global index.
  std::size_t global = 0, local = 0, after = 0;
  for (const auto& item : store_.tabs()) {
    if (item.id == id)
      continue;
    const bool peer =
        item.space == space && !item.flags.Has(TabFlag::kFavorite);
    if (peer && local++ == index) {
      browser_.MoveTab(id, space, global);
      return;
    }
    ++global;
    if (peer)
      after = global;
  }
  browser_.MoveTab(id, space, local ? after : global);
}
}  // namespace kr
