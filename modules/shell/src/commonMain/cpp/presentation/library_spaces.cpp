#include "krypton/ui/presentation/library_spaces.hpp"

#include "krypton/ui/state/store.hpp"

namespace kr {
void LibrarySpacesPresenter::Present(const Store& store) {
  spaces_.clear();
  rows_.clear();
  std::erase_if(by_space_,
                [&](const auto& item) { return !store.FindSpace(item.first); });
  std::erase_if(by_folder_, [&](const auto& item) {
    return !store.FindFolder(item.first);
  });
  for (auto& [id, list] : by_space_) {
    list.pinned.clear();
    list.free.clear();
    list.roots.clear();
    list.count = 0;
  }
  for (auto& [id, list] : by_folder_) {
    list.tabs.clear();
    list.children.clear();
  }
  for (const auto& folder : store.folders()) {
    if (folder.parent && store.FindFolder(folder.parent))
      by_folder_[folder.parent].children.push_back(&folder);
    else
      by_space_[folder.space].roots.push_back(&folder);
  }
  for (const auto& tab : store.tabs()) {
    if (tab.flags.Has(TabFlag::kFavorite))
      continue;
    auto& list = by_space_[tab.space];
    const auto index = list.count++;
    if (store.IsTransientTab(tab.id))
      continue;
    if (tab.folder && store.FindFolder(tab.folder))
      by_folder_[tab.folder].tabs.push_back({&tab, index});
    else if (tab.flags.Has(TabFlag::kPinned))
      list.pinned.push_back({&tab, index});
    else
      list.free.push_back({&tab, index});
  }
  for (const auto& space : store.spaces()) {
    const auto start = rows_.size();
    std::size_t tab_count = 0;
    std::size_t pinned_row_count = 0;
    if (const auto search = by_space_.find(space.id);
        search != by_space_.end()) {
      const auto& list = search->second;
      tab_count = list.count;
      for (const auto* folder : list.roots)
        AppendFolder(store, *folder, 0);
      for (const auto& [tab, index] : list.pinned)
        AppendTab(store, *tab, 0, index);
      pinned_row_count = rows_.size() - start;
      for (const auto& [tab, index] : list.free)
        AppendTab(store, *tab, 0, index);
    }
    spaces_.push_back({space.id, space.name, space.glyph, space.color,
                       store.WorkspaceThemeFor(space.id), start,
                       rows_.size() - start, tab_count, pinned_row_count,
                       space.id == store.active_space()});
  }
}

void LibrarySpacesPresenter::AppendFolder(const Store& store,
                                          const Folder& folder,
                                          std::size_t depth) {
  if (depth >= kMaxFolderDepth)
    return;
  rows_.push_back({.folder = folder.id,
                   .parent = folder.parent,
                   .title = folder.name,
                   .glyph = folder.glyph,
                   .depth = depth});
  if (const auto search = by_folder_.find(folder.id);
      search != by_folder_.end()) {
    for (const auto& [tab, index] : search->second.tabs)
      AppendTab(store, *tab, depth + 1, index);
    for (const auto* child : search->second.children)
      AppendFolder(store, *child, depth + 1);
  }
}

void LibrarySpacesPresenter::AppendTab(const Store& store,
                                       const Tab& tab,
                                       std::size_t depth,
                                       std::size_t index) {
  rows_.push_back({
      .tab = tab.id,
      .parent = tab.folder,
      .title = tab.title.empty() ? std::string_view(tab.url) : tab.title,
      .image = tab.favicon,
      .depth = depth,
      .index = index,
      .active = tab.id == store.active_tab(),
      .movable = !tab.folder &&
                 !tab.flags.HasAny(TabFlag::kFavorite | TabFlag::kPinned) &&
                 !store.SplitForTab(tab.id),
  });
}
}  // namespace kr
