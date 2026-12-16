#include "uecore/package.hpp"
#include <fstream>
#include <sys/stat.h>

namespace ue {

static bool file_exists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }

static std::vector<uint8_t> read_file(const std::string& p) {
  std::ifstream f(p, std::ios::binary | std::ios::ate);
  if (!f) throw Error("cannot open " + p);
  std::streamsize n = f.tellg(); f.seekg(0);
  std::vector<uint8_t> v(static_cast<size_t>(n));
  if (n > 0 && !f.read(reinterpret_cast<char*>(v.data()), n)) throw Error("read failed " + p);
  return v;
}

std::shared_ptr<Package> Package::open(const std::string& path) {
  auto pk = std::make_shared<Package>();
  size_t dot = path.find_last_of('.'), slash = path.find_last_of("/\\");
  pk->base = (dot != std::string::npos && (slash == std::string::npos || dot > slash)) ? path.substr(0, dot) : path;
  std::string hdr = file_exists(pk->base + ".uasset") ? pk->base + ".uasset" : pk->base + ".umap";
  pk->buf = read_file(hdr); pk->uasset_size = pk->buf.size();
  if (file_exists(pk->base + ".uexp")) {
    std::vector<uint8_t> ue = read_file(pk->base + ".uexp");
    pk->has_uexp = !ue.empty(); pk->buf.insert(pk->buf.end(), ue.begin(), ue.end());
  }
  pk->ubulk_path = pk->base + ".ubulk"; pk->uptnl_path = pk->base + ".uptnl";
  pk->parse_summary(); pk->parse_names(); pk->parse_imports(); pk->parse_exports();
  return pk;
}

void Package::parse_summary() {
  Reader r = reader();
  if (r.u32() != kPackageTag) throw Error("not a UE4 package (bad magic)");
  legacy = r.i32();
  if (legacy != -4) r.i32();                       // legacy ue3 version
  ue4ver = r.i32(); licensee = r.i32();
  int32_t cvc = r.i32();
  if (cvc < 0 || cvc > 512) throw Error("bad custom version count");
  r.raw(static_cast<int64_t>(cvc) * 20);
  total_header = r.i32(); (void)r.fstr();          // folder name
  pkg_flags = r.u32();
  name_count = r.i32(); name_off = r.i32();
  r.i32(); r.i32();                                // gatherable text data count/offset
  export_count = r.i32(); export_off = r.i32();
  import_count = r.i32(); import_off = r.i32();
  depends_off = r.i32();
  bulk_start = 0;
  try {                                            // optional tail (4.18 layout); trusted only if sane
    r.raw(16); r.raw(16);                          // asset-ref strings, package guid
    int32_t gen = r.i32(); r.raw(static_cast<int64_t>(gen) * 8);
    r.raw(14); r.raw(14); r.raw(8); r.raw(4); r.raw(4); r.raw(4);
    int64_t bs = r.i64();
    if (bs > 0 && static_cast<uint64_t>(bs) <= buf.size()) bulk_start = bs;
  } catch (const Error&) {}
}

void Package::parse_names() {
  if (name_off < 0 || static_cast<size_t>(name_off) > buf.size() || name_count < 0 || static_cast<size_t>(name_count) > (buf.size() - name_off) / 4) throw Error("bad name table range");
  for (int pass = 0; pass < 2; ++pass) {
    bool hashed = pass == 0;
    try {
      Reader r = reader(static_cast<size_t>(name_off)); std::vector<std::string> out;
      if (name_count < 0 || name_count > 4000000) continue;
      out.reserve(name_count);
      for (int i = 0; i < name_count; ++i) { out.push_back(r.fstr()); if (hashed) r.raw(4); }
      if (static_cast<int64_t>(r.pos()) <= import_off || import_off == 0) { names = std::move(out); name_hash = hashed; return; }
    } catch (const Error&) { continue; }
  }
  throw Error("cannot parse name table");
}

std::string Package::fname(Reader& r) const {
  int32_t i = r.i32(), n = r.i32();
  std::string s = (i >= 0 && static_cast<size_t>(i) < names.size()) ? names[i] : "<bad:" + std::to_string(i) + ">";
  return n == 0 ? s : s + "_" + std::to_string(static_cast<int64_t>(n) - 1);
}

void Package::parse_imports() {
  if (import_off < 0 || static_cast<size_t>(import_off) > buf.size() || import_count < 0 || static_cast<size_t>(import_count) > (buf.size() - import_off) / 28) throw Error("bad import table range");
  Reader r = reader(static_cast<size_t>(import_off));
  imports.reserve(import_count);
  for (int i = 0; i < import_count; ++i) {
    Import im; im.class_package = fname(r); im.class_name = fname(r); im.outer = r.i32(); im.object_name = fname(r);
    imports.push_back(std::move(im));
  }
}

void Package::parse_exports() {
  if (export_count <= 0) return;
  int esz = depends_off > export_off ? (depends_off - export_off) / export_count : 104;
  if (esz < 68) esz = 104;
  if (export_off < 0 || static_cast<size_t>(export_off) > buf.size() || static_cast<uint64_t>(export_count) * esz > buf.size() - static_cast<size_t>(export_off)) throw Error("bad export table range");
  export_entry_size = esz; exports.reserve(export_count);
  for (int i = 0; i < export_count; ++i) {
    Reader r = reader(static_cast<size_t>(export_off) + static_cast<size_t>(i) * esz);
    Export e; e.cls_idx = r.i32(); e.super_idx = r.i32(); e.tmpl_idx = r.i32(); e.outer_idx = r.i32();
    e.name = fname(r); e.flags = r.u32(); e.size = r.i64(); e.offset = r.i64();
    exports.push_back(std::move(e));
  }
  for (auto& e : exports) e.cls = class_name(e.cls_idx);      // after all exports exist (class may be an export)
}

void Package::export_range(const Export& e, size_t* start, size_t* end) const {
  if (e.offset < 0 || e.size < 0 || static_cast<uint64_t>(e.offset) > buf.size() || static_cast<uint64_t>(e.size) > buf.size() - static_cast<uint64_t>(e.offset)) throw Error("export '" + e.name + "' out of range");
  *start = static_cast<size_t>(e.offset); *end = *start + static_cast<size_t>(e.size);
}

std::string Package::class_name(int32_t idx) const {
  if (idx < 0 && static_cast<size_t>(-static_cast<int64_t>(idx) - 1) < imports.size()) return imports[-static_cast<int64_t>(idx) - 1].object_name;
  if (idx > 0 && static_cast<size_t>(idx - 1) < exports.size()) return exports[idx - 1].name;
  return "Class";
}

std::string Package::ref(int32_t idx, bool* ok) const {
  if (ok) *ok = true;
  if (idx < 0 && static_cast<size_t>(-static_cast<int64_t>(idx) - 1) < imports.size()) { const auto& im = imports[-static_cast<int64_t>(idx) - 1]; return im.class_name + ":" + im.object_name; }
  if (idx > 0 && static_cast<size_t>(idx - 1) < exports.size()) return "export:" + exports[idx - 1].name;
  if (ok) *ok = false;
  return "";
}

}  // namespace ue
