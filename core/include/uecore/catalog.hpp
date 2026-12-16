// catalog.hpp - folder scan (what exists), smart filter (what is useful), fingerprint (what changed).
#pragma once
#include <map>
#include <string>
#include <vector>
#include "uecore/props.hpp"

namespace ue {

struct Asset {
  std::string id, name, cls, cat, rel, path; int64_t size = 0;
  int x = 1;                                    // 0 = .uexp missing (header only)
};
struct ScanResult { std::vector<Asset> assets; std::map<std::string, int> counts; int unreadable_zstd = 0, unreadable_other = 0; };

// cat for a class (Models/Textures/Animations/Skeletons) or "" if the class is not browsable
std::string category_for_class(const std::string& cls);
ScanResult scan_roots(const std::vector<std::string>& roots);
std::string fingerprint(const std::vector<std::string>& roots);          // changes when files are added / removed / modified

struct CleanItem { std::string path, root, group; bool keep; };
std::vector<CleanItem> classify_roots(const std::vector<std::string>& roots);
Json clean_summary(const std::vector<CleanItem>& items);                  // {keep{group:n}, unused{group:n}, unused_mb}
int clean_apply(const std::vector<CleanItem>& items, bool delete_files);  // moves unused files to <root>/_unused/<group>/ (or deletes)

}  // namespace ue
