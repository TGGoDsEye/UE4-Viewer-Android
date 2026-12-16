// package.hpp - ONE reader for every UE4 package (.uasset/.umap + .uexp as one virtual buffer, .ubulk/.uptnl located lazily).
// Layout facts verified on 856 real packages: legacy -7, FileVersionUE4 0, hashed name table, export entry 104 B, tail tag 0x9E2A83C1.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "uecore/reader.hpp"

namespace ue {

constexpr uint32_t kPackageTag = 0x9E2A83C1u;

struct Import { std::string class_package, class_name; int32_t outer = 0; std::string object_name; };
struct Export {
  int32_t cls_idx = 0, super_idx = 0, tmpl_idx = 0, outer_idx = 0;
  std::string name; uint32_t flags = 0; int64_t size = 0, offset = 0; std::string cls;
};

class Package {
 public:
  // Throws ue::Error("not a UE4 package (bad magic)") for encrypted / zstd-compressed headers.
  static std::shared_ptr<Package> open(const std::string& uasset_or_base_path);

  std::string base, ubulk_path, uptnl_path;
  bool has_uexp = false;
  std::vector<uint8_t> buf;                    // .uasset + .uexp
  size_t uasset_size = 0;
  int32_t legacy = 0, ue4ver = 0, licensee = 0, total_header = 0;
  uint32_t pkg_flags = 0;
  int32_t name_count = 0, name_off = 0, export_count = 0, export_off = 0, import_count = 0, import_off = 0, depends_off = 0;
  int64_t bulk_start = 0;                       // 0 = unknown
  bool name_hash = true; int export_entry_size = 104;
  std::vector<std::string> names; std::vector<Import> imports; std::vector<Export> exports;

  Reader reader(size_t at = 0) const { return Reader(buf.data(), buf.size(), at); }
  // Validated byte range of an export inside buf (throws ue::Error on negative / overflowing / out-of-range values from corrupt files).
  void export_range(const Export& e, size_t* start, size_t* end) const;
  std::string fname(Reader& r) const;           // FName = index i32 + number i32 ("Name_<number-1>")
  std::string class_name(int32_t idx) const;
  std::string ref(int32_t idx, bool* ok = nullptr) const;   // "Class:Object" for imports, "export:Name" for exports

 private:
  void parse_summary(); void parse_names(); void parse_imports(); void parse_exports();
};

}  // namespace ue
