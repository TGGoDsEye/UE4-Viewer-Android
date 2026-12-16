#include "uecore/catalog.hpp"
#include <algorithm>
#include <filesystem>
#include <cmath>
#include <fstream>
#include "uecore/util.hpp"

namespace fs = std::filesystem;
namespace ue {
namespace {

const std::map<std::string, std::string>& cat_map() {
  static const std::map<std::string, std::string> m = {
    {"SkeletalMesh", "Models"}, {"StaticMesh", "Models"}, {"Texture2D", "Textures"}, {"AnimSequence", "Animations"}, {"Skeleton", "Skeletons"}, {"PaperSprite", "Textures"}};
  return m;
}
const std::map<std::string, std::string>& keep_map() {      // class -> group (the smart filter's "useful" set)
  static const std::map<std::string, std::string> m = {
    {"Texture2D", "textures"}, {"PaperSprite", "sprites"}, {"SkeletalMesh", "models"}, {"StaticMesh", "models"}, {"MaterialInstanceConstant", "materials"},
    {"Material", "materials"}, {"Skeleton", "skeletons"}, {"AnimSequence", "animations"}};
  return m;
}
bool is_audio(const std::string& p) { return ends_with_any(p, {".wem", ".bnk"}); }
bool is_text(const std::string& p) { return ends_with_any(p, {".json", ".txt", ".ini", ".lua", ".locres"}); }
bool is_pkg(const std::string& p) { return ends_with_any(p, {".uasset", ".uexp", ".ubulk", ".uptnl", ".umap"}); }

template <class F> void walk(const std::string& root, F fn) {           // recursive, skips "_unused" (and hidden dirs when hidden_skip)
  std::error_code ec; fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    const fs::path& p = it->path(); std::string fn_ = p.filename().string();
    std::error_code e2; bool isdir = it->is_directory(e2);
    if (isdir) { if (fn_ == "_unused") it.disable_recursion_pending(); continue; }
    if (it->is_regular_file(e2)) fn(p);
  }
}
}  // namespace

std::string category_for_class(const std::string& cls) { auto it = cat_map().find(cls); return it == cat_map().end() ? "" : it->second; }

ScanResult scan_roots(const std::vector<std::string>& roots) {
  ScanResult res;
  for (const auto& rt : roots) {
    walk(rt, [&](const fs::path& p) {
      std::string ps = p.string(), rel = fs::relative(p, rt).string(); std::error_code ec; int64_t sz = static_cast<int64_t>(fs::file_size(p, ec));
      if (is_audio(ps) || is_text(ps)) {
        Asset a; a.id = fnv_hex(ps); a.name = p.filename().string(); a.cls = lower(p.extension().string().substr(1)); a.cat = is_audio(ps) ? "Audio" : "Files";
        a.rel = rel; a.path = ps; a.size = sz; res.assets.push_back(a); return;
      }
      if (!ends_with_any(ps, {".uasset", ".umap"})) return;
      std::shared_ptr<Package> pk;
      try { pk = Package::open(ps); }
      catch (const std::exception&) {
        std::ifstream f(ps, std::ios::binary); uint8_t b[4] = {0}; f.read(reinterpret_cast<char*>(b), 4);
        if (b[0] == 0x28 && b[1] == 0xb5 && b[2] == 0x2f && b[3] == 0xfd) ++res.unreadable_zstd; else ++res.unreadable_other;
        return;
      }
      for (const auto& e : pk->exports) {
        if (e.outer_idx != 0) continue;
        std::string cat = category_for_class(e.cls);
        if (cat.empty()) continue;
        Asset a; a.id = fnv_hex(ps + "|" + e.name); a.name = e.name; a.cls = e.cls; a.cat = cat; a.rel = rel; a.path = ps; a.size = e.size; a.x = pk->has_uexp ? 1 : 0;
        res.assets.push_back(std::move(a));
      }
    });
  }
  std::stable_sort(res.assets.begin(), res.assets.end(), [](const Asset& a, const Asset& b) { return lower(a.name) < lower(b.name); });
  for (const auto& a : res.assets) ++res.counts[a.cat];
  return res;
}

std::string fingerprint(const std::vector<std::string>& roots) {
  std::vector<std::string> lines;
  for (const auto& rt : roots) walk(rt, [&](const fs::path& p) {
    std::string ps = p.string(); if (!(is_pkg(ps) || is_audio(ps) || is_text(ps))) return;
    std::error_code ec; uint64_t sz = static_cast<uint64_t>(fs::file_size(p, ec)); int64_t mt = static_cast<int64_t>(fs::last_write_time(p, ec).time_since_epoch().count());
    lines.push_back(ps + "|" + std::to_string(sz) + "|" + std::to_string(mt));
  });
  std::sort(lines.begin(), lines.end()); std::string all; for (auto& l : lines) all += l + ";";
  return fnv_hex(all);
}

std::vector<CleanItem> classify_roots(const std::vector<std::string>& roots) {
  std::vector<CleanItem> out;
  for (const auto& rt : roots) {
    std::map<std::string, std::vector<std::string>> stems;                // key = dir + "/" + stem
    walk(rt, [&](const fs::path& p) {
      std::string ps = p.string(), name = p.filename().string();
      for (auto it = fs::relative(p, rt).begin(); it != fs::relative(p, rt).end(); ++it) { /* hidden dirs skipped below */ break; }
      bool hidden = false; for (const auto& part : fs::relative(p.parent_path(), rt)) { std::string s = part.string(); if (!s.empty() && s[0] == '.' && s != "." && s != "..") hidden = true; }
      if (hidden) return;
      if (is_pkg(ps)) stems[(p.parent_path() / p.stem()).string()].push_back(ps);
      else if (is_audio(ps)) out.push_back({ps, rt, "audio", true});
      else if (is_text(ps)) out.push_back({ps, rt, "text", true});
      else out.push_back({ps, rt, "other", false});
    });
    for (auto& kv : stems) {
      std::string ua; for (auto& p : kv.second) if (ends_with_any(p, {".uasset", ".umap"})) { ua = p; break; }
      if (ua.empty()) { for (auto& p : kv.second) out.push_back({p, rt, "orphan_uexp_ubulk", false}); continue; }
      std::string g; bool k;
      if (ends_with_any(ua, {".umap"})) { g = "maps"; k = false; }
      else {
        try {
          auto pk = Package::open(ua); std::vector<std::string> cl;
          for (auto& e : pk->exports) if (e.outer_idx == 0 && e.name.rfind("Default__", 0) != 0) cl.push_back(e.cls);
          if (cl.empty()) for (auto& e : pk->exports) cl.push_back(e.cls);
          std::string hit; for (auto& c : cl) if (keep_map().count(c)) { hit = c; break; }
          if (!hit.empty()) { g = keep_map().at(hit); k = true; } else { g = cl.empty() ? "empty" : cl[0]; k = false; }
        } catch (const std::exception&) {
          std::ifstream f(ua, std::ios::binary); uint8_t b[4] = {0}; f.read(reinterpret_cast<char*>(b), 4);
          g = (b[0] == 0x28 && b[1] == 0xb5 && b[2] == 0x2f && b[3] == 0xfd) ? "zstd_dict_header" : "encrypted"; k = false;
        }
      }
      for (auto& p : kv.second) out.push_back({p, rt, g, k});
    }
  }
  return out;
}

Json clean_summary(const std::vector<CleanItem>& items) {
  std::map<std::string, int> keep, unused; double bytes = 0;
  for (const auto& it : items) {
    if (ends_with_any(it.path, {".uexp", ".ubulk", ".uptnl"})) continue;            // count assets, not companion files
    (it.keep ? keep : unused)[it.group]++;
    if (!it.keep) { std::error_code ec; bytes += static_cast<double>(fs::file_size(it.path, ec)); }
  }
  Json o = Json::object(); o["keep"] = keep; o["unused"] = unused; o["unused_mb"] = std::round(bytes / 1e6 * 10) / 10;
  return o;
}

int clean_apply(const std::vector<CleanItem>& items, bool del) {
  int n = 0;
  for (const auto& it : items) {
    if (it.keep) continue;
    std::error_code ec;
    if (!fs::exists(it.path, ec)) continue;
    if (del) fs::remove(it.path, ec);
    else { fs::path dst = fs::path(it.root) / "_unused" / it.group / fs::relative(it.path, it.root); fs::create_directories(dst.parent_path(), ec); fs::rename(it.path, dst, ec); if (ec) { fs::copy_file(it.path, dst, fs::copy_options::overwrite_existing, ec); if (!ec) fs::remove(it.path, ec); } }
    if (!ec) ++n;
  }
  return n;
}

}  // namespace ue
