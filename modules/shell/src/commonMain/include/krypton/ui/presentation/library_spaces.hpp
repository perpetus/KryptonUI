#pragma once

#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "krypton/ui/core/color.hpp"
#include "krypton/ui/core/ids.hpp"

namespace kr {
class Store;
struct Tab;
struct Folder;
struct WorkspaceTheme;

struct LibrarySpaceRowVm {
  TabId tab;
  FolderId folder, parent;
  std::string_view title, glyph;
  ImageId image;
  std::size_t depth = 0, index = 0;
  bool active = false, movable = false;
};

struct LibrarySpaceVm {
  SpaceId id;
  std::string_view name, glyph;
  Color color;
  const WorkspaceTheme* theme = nullptr;
  std::size_t first = 0, count = 0, tab_count = 0;
  std::size_t pinned_row_count = 0;
  bool active = false;
};

class LibrarySpacesPresenter {
 public:
  void Present(const Store& store);
  [[nodiscard]] std::span<const LibrarySpaceVm> Spaces() const {
    return spaces_;
  }
  [[nodiscard]] std::span<const LibrarySpaceRowVm> Rows() const {
    return rows_;
  }

 private:
  void AppendFolders(const Store& store,
                     SpaceId space,
                     FolderId parent,
                     std::size_t depth);
  void AppendTab(const Store& store,
                 const Tab& tab,
                 std::size_t depth,
                 std::size_t index);
  struct IndexedTab {
    const Tab* tab;
    std::size_t index;
  };
  struct SpaceRows {
    std::vector<IndexedTab> pinned, free;
    std::vector<const Folder*> roots;
    std::size_t count = 0;
  };
  struct FolderRows {
    std::vector<IndexedTab> tabs;
    std::vector<const Folder*> children;
  };
  void AppendFolder(const Store& store,
                    const Folder& folder,
                    std::size_t depth);
  std::unordered_map<SpaceId, SpaceRows> by_space_;
  std::unordered_map<FolderId, FolderRows> by_folder_;
  std::vector<LibrarySpaceVm> spaces_;
  std::vector<LibrarySpaceRowVm> rows_;
};
}  // namespace kr
