// uecore_cli - command line front-end of the core (used by the golden tests; the Android app calls the same functions through JNI).
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <iostream>
#include <set>
#include "uecore/catalog.hpp"
#include "uecore/mesh.hpp"
#include "uecore/datetime.hpp"
#include "uecore/model.hpp"
#include "uecore/text.hpp"
#include "uecore/texture.hpp"
#include "uecore/util.hpp"

using namespace ue;

static std::vector<std::string> roots_of(const std::string& t) { std::vector<std::string> r; size_t p = 0; while (true) { size_t q = t.find(';', p); r.push_back(t.substr(p, q == std::string::npos ? std::string::npos : q - p)); if (q == std::string::npos) break; p = q + 1; } return r; }

static const Asset* find_asset(const ScanResult& s, const std::string& name, const std::string& cls = "") {
  for (const auto& a : s.assets) if (a.name == name && (cls.empty() || a.cls == cls)) return &a;
  return nullptr;
}

int main(int argc, char** argv) {
  if (argc < 3) { std::cerr << "usage: uecore_cli scan|classify|audit|props|tex|texinfo <dir|file> [name] [--png out] [--mip n] [--nz a|0|1]\n"; return 2; }
  std::string cmd = argv[1], target = argv[2];
  try {
    if (cmd == "scan") {
      ScanResult s = scan_roots({target}); Json o = Json::object(); o["counts"] = s.counts; o["unreadable"] = {{"zstd", s.unreadable_zstd}, {"other", s.unreadable_other}};
      Json arr = Json::array(); for (auto& a : s.assets) arr.push_back({{"name", a.name}, {"cls", a.cls}, {"cat", a.cat}, {"rel", a.rel}, {"size", a.size}, {"x", a.x}});
      o["assets"] = arr; std::cout << o.dump() << "\n"; return 0;
    }
    if (cmd == "classify") { std::cout << clean_summary(classify_roots({target})).dump() << "\n"; return 0; }
    if (cmd == "props") { auto pk = Package::open(target); Json a = Json::array(); for (auto& e : pk->exports) a.push_back(dump_export_json(*pk, e)); std::cout << a.dump(1) << "\n"; return 0; }
    if (cmd == "audit") {                                                    // byte accounting over a folder (port of ue4audit.py)
      struct C { int n = 0; std::map<std::string, int> props, issues; int nonzero = 0; int64_t mn = INT64_MAX, mx = 0; };
      std::map<std::string, C> cls; std::map<std::string, int> unread; std::error_code ec;
      for (auto& de : std::filesystem::recursive_directory_iterator(target, ec)) {
        std::string p = de.path().string(); if (!ends_with_any(p, {".uasset", ".umap"})) continue;
        std::shared_ptr<Package> pk;
        try { pk = Package::open(p); } catch (const std::exception&) { std::ifstream f(p, std::ios::binary); uint8_t b[4] = {0}; f.read(reinterpret_cast<char*>(b), 4); unread[(b[0] == 0x28 && b[1] == 0xb5 && b[2] == 0x2f && b[3] == 0xfd) ? "zstd+dict header" : "encrypted/other header"]++; continue; }
        for (auto& e : pk->exports) {
          ExportDump d; try { d = dump_export(*pk, e); } catch (const std::exception& ex) { cls[e.cls].issues[std::string("EXC ") + ex.what()]++; continue; }
          C& c = cls[e.cls]; ++c.n; c.mn = std::min(c.mn, d.native_size); c.mx = std::max(c.mx, d.native_size); if (d.native_size > 4) ++c.nonzero;
          for (auto it = d.props.begin(); it != d.props.end(); ++it) { std::string k = it.key(); size_t b = k.find('['); c.props[b == std::string::npos ? k : k.substr(0, b)]++; }
          for (auto& i : d.issues) { size_t b = i.find(" consumed"); c.issues[(b == std::string::npos ? i : i.substr(0, b)).substr(0, 80)]++; }
        }
      }
      Json o = Json::object(); Json cj = Json::object();
      for (auto& kv : cls) cj[kv.first] = {{"exports", kv.second.n}, {"props", kv.second.props}, {"native_bytes", {{"min", kv.second.mn == INT64_MAX ? 0 : kv.second.mn}, {"max", kv.second.mx}, {"nonzero", kv.second.nonzero}}}, {"issues", kv.second.issues}};
      o["classes"] = cj; o["unreadable"] = unread; std::cout << o.dump() << "\n"; return 0;
    }
    if (cmd == "texall") {                                                  // hash every texture + sprite (one scan) - used for the full bit-exact comparison
      Library lib(roots_of(target)); Json o = Json::array();
      for (const auto& a : lib.scan().assets) {
        if (a.cls != "Texture2D" && a.cls != "PaperSprite") continue;
        Json r = {{"name", a.name}, {"rel", a.rel}, {"cls", a.cls}};
        try { if (!a.x) throw Error(".uexp missing"); Json meta; Image im = lib.texture_image(a, 0, "a", &meta); r["w"] = im.w; r["h"] = im.h; r["sha256"] = sha256_hex(im.rgba.data(), im.rgba.size()); }
        catch (const std::exception& e) { r["error"] = e.what(); }
        o.push_back(r);
      }
      std::cout << o.dump() << "\n"; return 0;
    }
    if (cmd == "tex" || cmd == "texinfo") {
      if (argc < 4) throw Error("need asset name");
      std::string name = argv[3], png; int mip = 0; std::string nzq = "a";
      for (int i = 4; i + 1 < argc; i += 2) { std::string k = argv[i]; if (k == "--png") png = argv[i + 1]; else if (k == "--mip") mip = std::atoi(argv[i + 1]); else if (k == "--nz") nzq = argv[i + 1]; }
      Library lib(roots_of(target)); const Asset* a = lib.find(name); if (!a) throw Error("asset not found: " + name);
      if (!a->x) throw Error(name + " .uexp missing");
      if (cmd == "texinfo") {
        auto pk = Package::open(a->path); const Export* e = nullptr; for (auto& x : pk->exports) if (x.name == a->name && x.cls == "Texture2D") e = &x;
        if (!e) throw Error("not a Texture2D");
        Texture t = parse_texture(*pk, *e); Json mips = Json::array(); for (auto& m : t.mips) mips.push_back(Json::array({m.w, m.h, m.has_data})); Json pr = Json::object();
        for (auto it = t.props.begin(); it != t.props.end(); ++it) if (!it.value().is_array() && !it.value().is_object()) pr[it.key()] = it.value();
        std::cout << Json{{"name", a->name}, {"format", t.fmt}, {"w", t.sx}, {"h", t.sy}, {"auto_nz", is_normal_map(t)}, {"mips", mips}, {"props", pr}}.dump() << "\n"; return 0;
      }
      Json o = Json::object(); Image im = lib.texture_image(*a, mip, nzq, &o);
      if (!png.empty() && !write_png(png, im)) throw Error("cannot write " + png);
      o["name"] = a->name; o["cls"] = a->cls; o["w"] = im.w; o["h"] = im.h; o["sha256"] = sha256_hex(im.rgba.data(), im.rgba.size()); std::cout << o.dump() << "\n"; return 0;
    }
    if (cmd == "glball" || cmd == "meshinfo") {                            // every mesh of the folder -> GLB (LOD0, skinned) + manifest / info
      std::string outdir = cmd == "glball" && argc > 3 ? argv[3] : ""; ScanResult s = scan_roots({target}); Json man = Json::array();
      if (!outdir.empty()) std::filesystem::create_directories(outdir);
      int idx = 0;
      for (const auto& a : s.assets) {
        if (a.cat != "Models") continue;
        Json r = {{"name", a.name}, {"rel", a.rel}, {"cls", a.cls}};
        try {
          if (!a.x) throw Error(".uexp missing");
          auto pk = Package::open(a.path); const Export* e = nullptr; for (auto& x : pk->exports) if (x.name == a.name && x.cls == a.cls) e = &x;
          if (!e) throw Error("export not found");
          std::vector<uint8_t> glb;
          if (a.cls == "SkeletalMesh") {
            SkeletalMesh m = parse_skeletal_mesh(*pk, *e); r["bones"] = m.bones.size(); r["lods"] = m.lods.size(); r["unparsed_tail"] = static_cast<int64_t>(m.export_end) - static_cast<int64_t>(m.end);
            r["lod0"] = {{"verts", m.lods[0].num_verts}, {"tris", m.lods[0].indices.size() / 3}, {"sections", m.lods[0].sections.size()}, {"uv", m.lods[0].n_uv}, {"colors", m.lods[0].has_colors}};
            if (!outdir.empty()) glb = skeletal_to_glb(m, 0, true);
          } else {
            StaticMesh m = parse_static_mesh(*pk, *e); r["lods"] = m.lods.size(); r["unparsed_tail"] = static_cast<int64_t>(m.export_end) - static_cast<int64_t>(m.end);
            r["lod0"] = {{"verts", m.lods[0].num_verts}, {"tris", m.lods[0].indices.size() / 3}, {"sections", m.lods[0].sections.size()}, {"uv", m.lods[0].n_uv}, {"colors", m.lods[0].has_colors}};
            if (!outdir.empty()) glb = static_to_glb(m, 0, material_names(*pk));
          }
          if (!outdir.empty()) { std::string f = outdir + "/" + std::to_string(idx++) + ".glb"; std::ofstream(f, std::ios::binary).write(reinterpret_cast<const char*>(glb.data()), static_cast<std::streamsize>(glb.size())); r["file"] = f; }
        } catch (const std::exception& ex) { r["error"] = ex.what(); }
        man.push_back(r);
      }
      std::cout << man.dump() << "\n"; return 0;
    }
    if (cmd == "glb") {                                                     // glb <dir> <name> --out f.glb [--lod n] [--no-skin] [--obj]
      if (argc < 4) throw Error("need asset name");
      std::string name = argv[3], out; int lod = 0; bool skin = true, obj = false;
      for (int i = 4; i < argc; ++i) { std::string k = argv[i]; if (k == "--out" && i + 1 < argc) out = argv[++i]; else if (k == "--lod" && i + 1 < argc) lod = std::atoi(argv[++i]); else if (k == "--no-skin") skin = false; else if (k == "--obj") obj = true; }
      ScanResult s = scan_roots({target}); const Asset* a = find_asset(s, name); if (!a || a->cat != "Models") throw Error("mesh not found: " + name);
      if (!a->x) throw Error(name + " .uexp missing");
      auto pk = Package::open(a->path); const Export* e = nullptr; for (auto& x : pk->exports) if (x.name == a->name && x.cls == a->cls) e = &x;
      std::vector<uint8_t> glb; std::string text;
      if (a->cls == "SkeletalMesh") { SkeletalMesh m = parse_skeletal_mesh(*pk, *e); lod = std::min<int>(lod, static_cast<int>(m.lods.size()) - 1); if (obj) text = skeletal_to_obj(m, lod); else glb = skeletal_to_glb(m, lod, skin); }
      else { StaticMesh m = parse_static_mesh(*pk, *e); lod = std::min<int>(lod, static_cast<int>(m.lods.size()) - 1); glb = static_to_glb(m, lod, material_names(*pk)); }
      if (!out.empty()) { std::ofstream f(out, std::ios::binary); if (obj) f << text; else f.write(reinterpret_cast<const char*>(glb.data()), static_cast<std::streamsize>(glb.size())); }
      std::cout << Json{{"name", a->name}, {"cls", a->cls}, {"lod", lod}, {"bytes", obj ? text.size() : glb.size()}}.dump() << "\n"; return 0;
    }
    if (cmd == "glbtexall" || cmd == "modelinfoall" || cmd == "viewsall") {   // textured GLBs / model info / views for every asset (one scan)
      Library lib(roots_of(target)); std::string outdir = cmd == "glbtexall" && argc > 3 ? argv[3] : ""; Json res = Json::object();
      if (!outdir.empty()) std::filesystem::create_directories(outdir);
      int idx = 0;
      for (const auto& a : lib.scan().assets) {
        bool want = cmd == "viewsall" ? true : a.cat == "Models"; if (!want) continue;
        std::string key = a.rel + "|" + a.name + "|" + a.cls; Json r;
        try {
          if (cmd == "viewsall") r = lib.views(a);
          else if (!a.x) throw Error(".uexp missing");
          else if (cmd == "modelinfoall") r = lib.model_info(a);
          else {
            auto pk = Package::open(a.path); ModelResult mr = convert_model(*pk, lib.index(), 0, true);
            std::string f = outdir + "/" + std::to_string(idx++) + ".glb"; std::ofstream(f, std::ios::binary).write(reinterpret_cast<const char*>(mr.glb.data()), static_cast<std::streamsize>(mr.glb.size()));
            r = mr.info; r["file"] = f;
          }
        } catch (const std::exception& ex) { r = {{"error", ex.what()}}; }
        res[key] = r;
      }
      std::cout << res.dump() << "\n"; return 0;
    }
    if (cmd == "skelinfoall" || cmd == "animinfoall" || cmd == "acldecode") {
      Library lib(roots_of(target)); Json res = Json::object();
      for (const auto& a : lib.scan().assets) {
        bool want = (cmd == "skelinfoall" && a.cat == "Skeletons") || ((cmd == "animinfoall" || cmd == "acldecode") && a.cls == "AnimSequence"); if (!want) continue;
        std::string key = a.rel + "|" + a.name + "|" + a.cls; Json r;
        try {
          if (!a.x) throw Error(".uexp missing");
          if (cmd == "skelinfoall") r = lib.skeleton_info(a);
          else if (cmd == "animinfoall") r = lib.anim_info(a);
          else {
            auto pk = Package::open(a.path); const Export* e = nullptr; for (auto& x : pk->exports) if (x.cls == "AnimSequence" && x.name == a.name) e = &x;
            AnimClip c = parse_anim(*pk, *e); DecodedClip d = acl_decode(c.blob.data(), c.blob.size());
            r = {{"bones", d.num_bones}, {"samples", d.num_samples}, {"rate", d.rate}, {"sha256", sha256_hex(reinterpret_cast<const uint8_t*>(d.data.data()), d.data.size() * 4)}, {"table", c.track_table}};
          }
        } catch (const std::exception& ex) { r = {{"error", ex.what()}}; }
        res[key] = r;
      }
      std::cout << res.dump() << "\n"; return 0;
    }
    if (cmd == "animglb") {                                                  // animglb <dirs;> <anim> <mesh> --out f.glb [--skeleton f.uasset] [--textured]
      if (argc < 5) throw Error("need anim and mesh name");
      std::string out, skel; bool textured = false, force_fallback = false;
      for (int i = 5; i < argc; ++i) { std::string k = argv[i]; if (k == "--out" && i + 1 < argc) out = argv[++i]; else if (k == "--skeleton" && i + 1 < argc) skel = argv[++i]; else if (k == "--textured") textured = true; else if (k == "--fallback") force_fallback = true; }
      Library lib(roots_of(target)); const Asset* an = lib.find(argv[3], "AnimSequence"); const Asset* ms = lib.find(argv[4], "SkeletalMesh"); if (!an || !ms) throw Error("anim or mesh not found");
      Json st; std::vector<uint8_t> glb;
      if (force_fallback) {                                                  // tests only: pretend there is no Skeleton asset (bone order == mesh order)
        auto apk = Package::open(an->path); const Export* ae = nullptr; for (auto& x : apk->exports) if (x.cls == "AnimSequence" && x.name == an->name) ae = &x;
        auto mpk = Package::open(ms->path); const Export* me = nullptr; for (auto& x : mpk->exports) if (x.cls == "SkeletalMesh") { me = &x; break; }
        SkeletalMesh m = parse_skeletal_mesh(*mpk, *me); glb = animated_to_glb(m, 0, nullptr, parse_anim(*apk, *ae), &st);
      } else if (skel.empty() && !textured) {                                // plain: uses the Skeleton asset found in the folders, else fallback
        glb = lib.animated_glb(*an, *ms, 0, false, true, &st);
      } else if (!skel.empty()) {                                            // explicit skeleton file
        auto apk = Package::open(an->path); const Export* ae = nullptr; for (auto& x : apk->exports) if (x.cls == "AnimSequence" && x.name == an->name) ae = &x;
        auto mpk = Package::open(ms->path); const Export* me = nullptr; for (auto& x : mpk->exports) if (x.cls == "SkeletalMesh") { me = &x; break; }
        auto spk = Package::open(skel); const Export* se = nullptr; for (auto& x : spk->exports) if (x.cls == "Skeleton") { se = &x; break; }
        SkeletalMesh m = parse_skeletal_mesh(*mpk, *me); SkeletonAsset sa = parse_skeleton(*spk, *se); glb = animated_to_glb(m, 0, &sa.bones, parse_anim(*apk, *ae), &st);
      } else glb = lib.animated_glb(*an, *ms, 0, true, false, &st);
      if (!out.empty()) std::ofstream(out, std::ios::binary).write(reinterpret_cast<const char*>(glb.data()), static_cast<std::streamsize>(glb.size()));
      st["bytes"] = glb.size(); std::cout << st.dump() << "\n"; return 0;
    }
    if (cmd == "scantext") {                                                // scantext <file with one test string per line>
      std::ifstream f(target); std::string line; Json all = Json::array();
      while (std::getline(f, line)) { Json r = Json::array(); for (auto& h : scan_text(line)) r.push_back({{"raw", h.raw}, {"iso", h.has_iso ? Json(h.iso) : Json(nullptr)}, {"confidence", h.confidence}, {"kind", h.kind}, {"note", h.note}, {"start", h.start}}); all.push_back(r); }
      std::cout << all.dump() << "\n"; return 0;
    }
    if (cmd == "ticks") { int64_t t = std::atoll(target.c_str()); std::cout << Json{{"iso", ticks_to_iso(t)}, {"span", span_to_text(t)}}.dump() << "\n"; return 0; }
    if (cmd == "timesall") {                                                // timesall <dir> [--deep file1,file2]: dates in every file (non-deep) ; deep only for the named files
      std::set<std::string> deep_files; for (int i = 3; i + 1 < argc; ++i) if (std::string(argv[i]) == "--deep") { std::string l = argv[i + 1]; size_t p = 0; while (p <= l.size()) { size_t q = l.find(',', p); deep_files.insert(l.substr(p, q == std::string::npos ? std::string::npos : q - p)); if (q == std::string::npos) break; p = q + 1; } }
      std::vector<std::string> files; std::error_code ec;
      for (auto& de : std::filesystem::recursive_directory_iterator(target, ec)) if (de.is_regular_file()) files.push_back(de.path().string());
      std::sort(files.begin(), files.end()); Json out = Json::object();
      for (auto& p : files) {
        std::string name = std::filesystem::path(p).filename().string(); bool deep = deep_files.count(name) > 0;
        std::ifstream f(p, std::ios::binary); std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); bool tr = false; auto hits = scan_bytes(b.data(), b.size(), deep, &tr);
        if (hits.empty() && !deep) continue; Json hj = Json::array();
        for (auto& h : hits) hj.push_back({{"kind", h.kind}, {"confidence", h.confidence}, {"offset", h.offset}, {"raw", h.raw}, {"iso", h.has_iso ? Json(h.iso) : Json(nullptr)}, {"note", h.note}, {"context", h.context}});
        out[name] = {{"hits", hj}, {"truncated", tr}};
      }
      std::cout << out.dump() << "\n"; return 0;
    }
    if (cmd == "textall") {                                                 // textall <dir>: text view of every .txt/.json/.ini/.lua/.locres
      std::vector<std::string> files; std::error_code ec;
      for (auto& de : std::filesystem::recursive_directory_iterator(target, ec)) if (de.is_regular_file() && ends_with_any(de.path().string(), {".json", ".txt", ".ini", ".lua", ".locres"})) files.push_back(de.path().string());
      std::sort(files.begin(), files.end()); Json out = Json::object();
      for (auto& p : files) { try { TextView v = text_view(p); out[std::filesystem::path(p).filename().string()] = {{"kind", v.kind}, {"sha256", sha256_hex(reinterpret_cast<const uint8_t*>(v.text.data()), v.text.size())}, {"bytes", v.text.size()}}; } catch (const std::exception& e) { out[p] = {{"error", e.what()}}; } }
      std::cout << out.dump() << "\n"; return 0;
    }
    if (cmd == "times") {                                                   // times <file.uasset|file> [--deep]: all findings of one asset (uasset + uexp + ubulk + typed properties)
      bool deep = argc > 3 && std::string(argv[3]) == "--deep"; std::vector<std::string> paths; std::shared_ptr<Package> pk;
      if (ends_with_any(target, {".uasset", ".umap"})) { std::string base = target.substr(0, target.find_last_of('.')); for (const char* e : {".uasset", ".umap", ".uexp", ".ubulk", ".uptnl"}) { std::ifstream t(base + e); if (t) paths.push_back(base + e); } try { pk = Package::open(target); } catch (const std::exception&) {} }
      else paths.push_back(target);
      std::cout << find_times(paths, deep, pk.get()).dump() << "\n"; return 0;
    }
    throw Error("unknown command " + cmd);
  } catch (const std::exception& e) { Json o = {{"error", e.what()}}; std::cout << o.dump() << "\n"; return 1; }
}
