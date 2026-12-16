#include "uecore/model.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include "uecore/util.hpp"

namespace fs = std::filesystem;
namespace ue {
namespace {

std::optional<ObjRef> to_ref(const Json& j) {
  if (!j.is_object()) return std::nullopt;
  return ObjRef{j.value("name", ""), j.value("cls", ""), j.value("package", "")};
}
std::string outer_name(const Package& pk, const Import& im) {
  if (im.outer < 0 && static_cast<size_t>(-static_cast<int64_t>(im.outer) - 1) < pk.imports.size()) return pk.imports[-static_cast<int64_t>(im.outer) - 1].object_name;
  return "";
}
const Export* first_export(const Package& pk, std::initializer_list<const char*> classes) {
  for (const auto& e : pk.exports) for (const char* c : classes) if (e.cls == c) return &e;
  return nullptr;
}
std::string param_kind(const std::string& param) {                            // port of ue4model.classify (names only - the material graph is not evaluated)
  std::string p = lower(param);
  if (p == "basecolor" || p == "albedo" || p == "diffuse" || p == "base color" || p == "basecolor_a" || p.rfind("basecolor", 0) == 0 || p.rfind("albedo", 0) == 0) return "base";
  if (p.find("normal") != std::string::npos || p == "nrm" || p == "n") return "normal";
  if (p == "rma" || p == "orm" || p == "rmo" || p == "mrao" || p.rfind("rma", 0) == 0) return "rma";
  return "";
}

}  // namespace

Material parse_material(const Package& pk, const Export& e) {
  size_t start, end; pk.export_range(e, &start, &end); Reader r = pk.reader(start);
  PropOptions opt; opt.rich_refs = true; PropResult pr = read_props(pk, r, end, opt); const Json& p = pr.props;
  Material m; m.name = e.name;
  if (p.contains("Parent")) m.parent = to_ref(p["Parent"]);
  auto pname = [](const Json& el) -> std::string {
    if (el.contains("ParameterInfo") && el["ParameterInfo"].is_object() && el["ParameterInfo"].contains("Name") && el["ParameterInfo"]["Name"].is_string() && !el["ParameterInfo"]["Name"].get<std::string>().empty()) return el["ParameterInfo"]["Name"].get<std::string>();
    if (el.contains("ParameterName") && el["ParameterName"].is_string()) return el["ParameterName"].get<std::string>();
    return "";
  };
  auto each = [&](const char* key, auto fn) { if (p.contains(key) && p[key].is_array()) for (const auto& el : p[key]) if (el.is_object() && el.contains("ParameterValue")) fn(pname(el), el["ParameterValue"]); };
  each("TextureParameterValues", [&](const std::string& n, const Json& v) {
    for (auto& kv : m.textures) if (kv.first == n) { kv.second = to_ref(v); return; }
    m.textures.push_back({n, to_ref(v)});
  });
  each("ScalarParameterValues", [&](const std::string& n, const Json& v) {
    if (!v.is_number()) return;
    for (auto& kv : m.scalars) if (kv.first == n) { kv.second = v.get<double>(); return; }
    m.scalars.push_back({n, v.get<double>()});
  });
  each("VectorParameterValues", [&](const std::string& n, const Json& v) {
    if (!v.is_array() || v.size() < 4) return;
    std::array<double, 4> a = {v[0].get<double>(), v[1].get<double>(), v[2].get<double>(), v[3].get<double>()};
    for (auto& kv : m.vectors) if (kv.first == n) { kv.second = a; return; }
    m.vectors.push_back({n, a});
  });
  return m;
}

AssetIndex::AssetIndex(const std::vector<std::string>& roots) : roots_(roots) {
  std::vector<std::string> files;
  for (const auto& rt : roots) {
    std::error_code ec; fs::recursive_directory_iterator it(rt, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
      std::error_code e2;
      if (it->is_directory(e2)) { if (it->path().filename() == "_unused") it.disable_recursion_pending(); continue; }
      if (it->path().extension() == ".uasset") files.push_back(it->path().string());
    }
  }
  std::sort(files.begin(), files.end());                      // deterministic: first path wins for duplicate names
  for (const auto& f : files) by_name_.emplace(lower(fs::path(f).stem().string()), f);
}

std::string AssetIndex::locate(const std::string& pkg, const std::string& name) const {
  if (pkg.rfind("/Game/", 0) == 0) {
    std::string rel = pkg.substr(6) + ".uasset";
    for (const auto& root : roots_) for (const fs::path& base : {fs::path(root) / "Content", fs::path(root), fs::path(root) / "ShadowTrackerExtra" / "Content"}) {
      fs::path p = base / rel; std::error_code ec; if (fs::exists(p, ec)) return p.string();
    }
  }
  auto it = by_name_.find(lower(name));
  return it == by_name_.end() ? "" : it->second;
}

std::vector<MatSlotRef> skeletal_slots(const Package& pk, const SkeletalMesh& m) {
  std::vector<MatSlotRef> out;
  for (const auto& mt : m.materials) {
    const Import* hit = nullptr; for (const auto& im : pk.imports) if (im.object_name == mt.ref) { hit = &im; break; }
    out.push_back(hit ? MatSlotRef{mt.slot, hit->object_name, outer_name(pk, *hit)} : MatSlotRef{mt.slot, mt.ref, ""});
  }
  return out;
}
std::vector<MatSlotRef> static_slots(const Package& pk) {
  std::vector<MatSlotRef> out;
  for (const auto& im : pk.imports) if (im.class_name == "MaterialInstanceConstant" || im.class_name == "Material") out.push_back({im.object_name, im.object_name, outer_name(pk, im)});
  return out;
}

std::vector<MaterialSpec> material_defs(const std::vector<MatSlotRef>& slots, const AssetIndex& idx, std::vector<std::string>* log) {
  auto say = [&](const std::string& s) { if (log) log->push_back(s); };
  std::vector<MaterialSpec> defs;
  for (const auto& sl : slots) {
    MaterialSpec spec; spec.name = !sl.slot.empty() ? sl.slot : (!sl.material.empty() ? sl.material : "mat");
    std::string mp = sl.material.empty() ? "" : idx.locate(sl.package, sl.material);
    if (mp.empty()) { say("material " + sl.material + ": file not found"); defs.push_back(std::move(spec)); continue; }
    std::shared_ptr<Package> mpk; try { mpk = Package::open(mp); } catch (const std::exception& ex) { say("material " + sl.material + ": " + ex.what()); defs.push_back(std::move(spec)); continue; }
    const Export* me = first_export(*mpk, {"MaterialInstanceConstant", "Material"});
    if (!me || me->cls != "MaterialInstanceConstant") { defs.push_back(std::move(spec)); continue; }
    Material mat = parse_material(*mpk, *me); Json texinfo = Json::object();
    for (auto& kv : mat.textures) texinfo[kv.first] = kv.second ? Json(kv.second->name) : Json(nullptr);
    spec.info = Json{{"material", sl.material}, {"textures", texinfo}};
    for (auto& kv : mat.textures) {
      std::string kind = param_kind(kv.first); if (kind.empty() || !kv.second) continue;
      std::string tp = idx.locate(kv.second->package, kv.second->name);
      if (tp.empty()) { say("texture " + kv.second->name + " (" + kv.first + "): file not found"); continue; }
      try {
        auto tpk = Package::open(tp); const Export* te = first_export(*tpk, {"Texture2D"}); if (!te) throw Error("no Texture2D export");
        Texture t = parse_texture(*tpk, *te); const Mip& m0 = t.mips.at(0); if (!m0.has_data) throw Error(m0.err.empty() ? "no pixel data" : m0.err);
        spec.images[kind] = decode_mip(t.fmt, m0.data.data(), m0.data.size(), m0.w, m0.h);
      } catch (const std::exception& ex) { say("texture " + kv.second->name + " failed: " + ex.what()); }
    }
    defs.push_back(std::move(spec));
  }
  return defs;
}

void inject_materials(std::vector<uint8_t>& glb, const std::vector<MaterialSpec>& defs, bool fix_nz) {
  if (glb.size() < 28) throw Error("bad GLB");
  uint32_t jl, bl; std::memcpy(&jl, &glb[12], 4); Json g = Json::parse(glb.begin() + 20, glb.begin() + 20 + jl);
  std::memcpy(&bl, &glb[20 + jl], 4); std::vector<uint8_t> bin(glb.begin() + 28 + jl, glb.begin() + 28 + jl + bl);
  if (!g.contains("images")) g["images"] = Json::array();
  if (!g.contains("textures")) g["textures"] = Json::array();
  g["samplers"] = Json::array({Json{{"magFilter", 9729}, {"minFilter", 9987}, {"wrapS", 10497}, {"wrapT", 10497}}});
  auto add_image = [&](const std::vector<uint8_t>& png) {
    while (bin.size() % 4) bin.push_back(0);
    g["bufferViews"].push_back(Json{{"buffer", 0}, {"byteOffset", bin.size()}, {"byteLength", png.size()}}); bin.insert(bin.end(), png.begin(), png.end());
    g["images"].push_back(Json{{"bufferView", g["bufferViews"].size() - 1}, {"mimeType", "image/png"}});
    g["textures"].push_back(Json{{"source", g["images"].size() - 1}, {"sampler", 0}}); return g["textures"].size() - 1;
  };
  for (size_t i = 0; i < defs.size() && i < g["materials"].size(); ++i) {
    const MaterialSpec& spec = defs[i]; Json& mat = g["materials"][i]; mat["name"] = spec.name;
    if (!mat.contains("pbrMetallicRoughness")) mat["pbrMetallicRoughness"] = Json::object();
    auto pbr = [&mat]() -> Json& { return mat["pbrMetallicRoughness"]; };        // never keep a reference: ordered_json reallocates on insert
    auto it = spec.images.find("base");
    if (it != spec.images.end()) { pbr()["baseColorTexture"] = Json{{"index", add_image(encode_png(it->second, 3))}}; pbr()["metallicFactor"] = 0.0; }
    it = spec.images.find("normal");
    if (it != spec.images.end()) { Image n = it->second; if (fix_nz) fix_normal(n); mat["normalTexture"] = Json{{"index", add_image(encode_png(n, 3))}}; }
    it = spec.images.find("rma");
    if (it != spec.images.end()) {                                                    // R=Roughness G=Metallic B=AO (UE) -> glTF R=AO G=Roughness B=Metallic
      Image o = it->second; for (size_t k = 0; k + 3 < o.rgba.size(); k += 4) { uint8_t r = it->second.rgba[k], gg = it->second.rgba[k + 1], b = it->second.rgba[k + 2]; o.rgba[k] = b; o.rgba[k + 1] = r; o.rgba[k + 2] = gg; }
      size_t idx = add_image(encode_png(o, 3));
      pbr()["metallicRoughnessTexture"] = Json{{"index", idx}}; pbr()["metallicFactor"] = 1.0; pbr()["roughnessFactor"] = 1.0; mat["occlusionTexture"] = Json{{"index", idx}};
    }
    mat["extras"] = spec.info;
  }
  g["buffers"][0]["byteLength"] = bin.size();                                          // (unpadded, like the reference)
  std::string js = g.dump(); while (js.size() % 4) js += ' '; while (bin.size() % 4) bin.push_back(0);
  std::vector<uint8_t> out; auto u32 = [&](uint32_t v) { for (int k = 0; k < 4; ++k) out.push_back(static_cast<uint8_t>(v >> (8 * k))); };
  out.insert(out.end(), {'g', 'l', 'T', 'F'}); u32(2); u32(static_cast<uint32_t>(12 + 8 + js.size() + 8 + bin.size()));
  u32(static_cast<uint32_t>(js.size())); out.insert(out.end(), {'J', 'S', 'O', 'N'}); out.insert(out.end(), js.begin(), js.end());
  u32(static_cast<uint32_t>(bin.size())); out.insert(out.end(), {'B', 'I', 'N', 0}); out.insert(out.end(), bin.begin(), bin.end());
  glb.swap(out);
}

ModelResult convert_model(const Package& pk, const AssetIndex& idx, int lod, bool skin, bool fix_nz) {
  ModelResult res; std::vector<MatSlotRef> slots; std::string kind, name;
  if (const Export* sk = first_export(pk, {"SkeletalMesh"})) {
    SkeletalMesh m = parse_skeletal_mesh(pk, *sk); lod = std::min<int>(lod, static_cast<int>(m.lods.size()) - 1); res.glb = skeletal_to_glb(m, lod, skin);
    slots = skeletal_slots(pk, m); kind = "SkeletalMesh"; name = m.name;
  } else if (const Export* st = first_export(pk, {"StaticMesh"})) {
    StaticMesh m = parse_static_mesh(pk, *st); lod = std::min<int>(lod, static_cast<int>(m.lods.size()) - 1); slots = static_slots(pk);
    std::vector<std::string> names; for (auto& s : slots) names.push_back(s.material); res.glb = static_to_glb(m, lod, names); kind = "StaticMesh"; name = m.name;
  } else throw Error("no mesh export");
  std::vector<MaterialSpec> defs = material_defs(slots, idx); inject_materials(res.glb, defs, fix_nz);
  Json sl = Json::array(), tx = Json::array(); for (auto& s : slots) sl.push_back(s.material); for (auto& d : defs) if (!d.images.empty()) tx.push_back(d.name);
  res.info = Json{{"kind", kind}, {"name", name}, {"lod", lod}, {"slots", sl}, {"textured", tx}};
  return res;
}

// ------------------------------------------------------------------ Library
Library::Library(std::vector<std::string> roots) : roots_(std::move(roots)), scan_(scan_roots(roots_)), idx_(roots_) {
  for (const auto& a : scan_.assets) {
    if (a.cls == "Texture2D") { tex_by_name_[lower(a.name)] = &a; tex_by_path_[a.path] = &a; }
    if (a.cls == "Skeleton") skel_by_name_[lower(a.name)] = &a;
    by_id_[a.id] = &a;
  }
}

const Asset* Library::by_id(const std::string& id) const { auto it = by_id_.find(id); return it == by_id_.end() ? nullptr : it->second; }

Image Library::texture_image(const Asset& a, int mip, const std::string& nzq, Json* meta) const {
  if (!a.x) throw Error(a.name + " .uexp missing");
  if (a.cls == "PaperSprite") {
    auto pk = Package::open(a.path); const Export* e = nullptr; for (auto& x : pk->exports) if (x.name == a.name && x.cls == "PaperSprite") e = &x;
    if (!e) throw Error("sprite export not found");
    Json p = dump_export(*pk, *e).props; std::string ref = p.value("SourceTexture", ""); std::string tn = ref.substr(ref.find(':') + 1);
    auto it = tex_by_name_.find(lower(tn)); if (it == tex_by_name_.end()) throw Error("atlas texture " + tn + " not in folder");
    auto tpk = Package::open(it->second->path); const Export* te = nullptr; for (auto& x : tpk->exports) if (x.name == it->second->name && x.cls == "Texture2D") te = &x;
    if (!te) throw Error("atlas export not found");
    Texture t = parse_texture(*tpk, *te); if (t.mips.empty() || !t.mips[0].has_data) throw Error("atlas pixel data missing");
    Image atlas = decode_mip(t.fmt, t.mips[0].data.data(), t.mips[0].data.size(), t.mips[0].w, t.mips[0].h);
    if (!p.contains("SourceUV") || !p.contains("SourceDimension")) throw Error("sprite has no UV rect");
    auto clampi = [](double v) { return static_cast<int>(std::nearbyint(std::max(-1e6, std::min(1e6, v)))); };
    double u = p["SourceUV"][0].get<double>(), v = p["SourceUV"][1].get<double>(), dw = p["SourceDimension"][0].get<double>(), dh = p["SourceDimension"][1].get<double>();
    int x0 = clampi(u), y0 = clampi(v), x1 = clampi(u + dw), y1 = clampi(v + dh);
    Image out; out.w = x1 - x0; out.h = y1 - y0; if (out.w <= 0 || out.h <= 0 || static_cast<int64_t>(out.w) * out.h > (1 << 26)) throw Error("bad sprite rect");
    out.rgba.assign(static_cast<size_t>(out.w) * out.h * 4, 0);
    for (int y = 0; y < out.h; ++y) for (int x = 0; x < out.w; ++x) { int sx = x0 + x, sy = y0 + y; if (sx < 0 || sy < 0 || sx >= atlas.w || sy >= atlas.h) continue; std::memcpy(&out.rgba[(static_cast<size_t>(y) * out.w + x) * 4], &atlas.rgba[(static_cast<size_t>(sy) * atlas.w + sx) * 4], 4); }
    if (meta) (*meta)["format"] = "PaperSprite";
    return out;
  }
  auto pk = Package::open(a.path); const Export* e = nullptr; for (auto& x : pk->exports) if (x.name == a.name && x.cls == "Texture2D") e = &x;
  if (!e) throw Error("Texture2D export not found");
  Texture t = parse_texture(*pk, *e); int i = best_mip(t, mip); if (i < 0) throw Error("no pixel data (bulk file missing?)");
  Image im = decode_mip(t.fmt, t.mips[i].data.data(), t.mips[i].data.size(), t.mips[i].w, t.mips[i].h);
  if (nzq == "a" ? is_normal_map(t) : nzq == "1") fix_normal(im);
  if (meta) { (*meta)["format"] = t.fmt; (*meta)["mip"] = i; }
  return im;
}

std::vector<uint8_t> Library::thumbnail_png(const Asset& a, int max_dim) const {
  Image im = texture_image(a, 0, "a", nullptr); if (max_dim < 1) max_dim = 1;
  if (im.w > max_dim || im.h > max_dim) { double k = static_cast<double>(max_dim) / std::max(im.w, im.h); im = resize_box(im, std::max(1, static_cast<int>(im.w * k)), std::max(1, static_cast<int>(im.h * k))); }
  return encode_png(im, 4);
}

const Asset* Library::find(const std::string& name, const std::string& cls) const {
  for (const auto& a : scan_.assets) if (a.name == name && (cls.empty() || a.cls == cls)) return &a;
  return nullptr;
}

std::string Library::skeleton_name(const Asset& a) const {
  auto it = skel_cache_.find(a.id); if (it != skel_cache_.end()) return it->second;
  std::string n;
  if (a.x && (a.cls == "SkeletalMesh" || a.cls == "AnimSequence")) {
    try {
      auto pk = Package::open(a.path);
      for (const auto& e : pk->exports) if (e.name == a.name && e.cls == a.cls) {
        Json p = dump_export(*pk, e).props;
        if (p.contains("Skeleton") && p["Skeleton"].is_string()) { std::string s = p["Skeleton"].get<std::string>(); if (s.rfind("export:", 0) != 0) { size_t c = s.find(':'); if (c != std::string::npos) n = s.substr(c + 1); } }
        break;
      }
    } catch (const std::exception&) {}
  }
  skel_cache_[a.id] = n; return n;
}

Json Library::model_info(const Asset& a) const {
  auto pk = Package::open(a.path); std::string kind; std::vector<MatSlotRef> slots; Json lods = Json::array(), bones = Json::array(); std::string skel;
  if (const Export* sk = first_export(*pk, {"SkeletalMesh"})) {
    SkeletalMesh m = parse_skeletal_mesh(*pk, *sk); kind = "SkeletalMesh"; slots = skeletal_slots(*pk, m);
    for (auto& b : m.bones) bones.push_back(Json::array({b.name, b.parent}));
    for (auto& l : m.lods) lods.push_back({{"verts", l.num_verts}, {"tris", l.indices.size() / 3}});
    skel = skeleton_name(a);
  } else if (const Export* st = first_export(*pk, {"StaticMesh"})) {
    StaticMesh m = parse_static_mesh(*pk, *st); kind = "StaticMesh"; slots = static_slots(*pk);
    for (auto& l : m.lods) lods.push_back({{"verts", l.num_verts}, {"tris", l.indices.size() / 3}});
  } else throw Error("no mesh export");
  Json mats = Json::array(); std::vector<std::string> missing;
  for (const auto& sl : slots) {
    Json d = {{"slot", sl.slot}, {"material", sl.material}, {"textures", Json::array()}, {"scalars", Json::object()}, {"vectors", Json::object()}};
    std::string mp = sl.material.empty() ? "" : idx_.locate(sl.package, sl.material);
    if (!sl.material.empty() && mp.empty()) missing.push_back("material " + sl.material);
    if (!mp.empty()) {
      try {
        auto mpk = Package::open(mp);
        if (const Export* me = first_export(*mpk, {"MaterialInstanceConstant"})) {
          Material mt = parse_material(*mpk, *me);
          for (auto& kv : mt.scalars) d["scalars"][kv.first] = kv.second;
          for (auto& kv : mt.vectors) d["vectors"][kv.first] = Json::array({kv.second[0], kv.second[1], kv.second[2], kv.second[3]});
          for (auto& kv : mt.textures) if (kv.second) {
            std::string tp = idx_.locate(kv.second->package, kv.second->name); auto ti = tp.empty() ? tex_by_path_.end() : tex_by_path_.find(tp);
            d["textures"].push_back({{"param", kv.first}, {"name", kv.second->name}, {"id", ti == tex_by_path_.end() ? Json(nullptr) : Json(ti->second->id)}});
            if (ti == tex_by_path_.end()) missing.push_back("texture " + kv.second->name);
          }
        }
      } catch (const std::exception& ex) { d["error"] = ex.what(); }
    }
    mats.push_back(d);
  }
  std::sort(missing.begin(), missing.end()); missing.erase(std::unique(missing.begin(), missing.end()), missing.end());
  Json anims = Json::array();
  if (!skel.empty()) for (const auto& x : scan_.assets) if (x.cls == "AnimSequence" && skeleton_name(x) == skel) anims.push_back({{"id", x.id}, {"name", x.name}});
  return Json{{"name", a.name}, {"kind", kind}, {"skeleton", skel.empty() ? Json(nullptr) : Json(skel)}, {"bones", bones}, {"anims", anims}, {"materials", mats}, {"missing", missing}, {"lods", lods}};
}


namespace {
using Quat = std::array<double, 4>; using Vec3 = std::array<double, 3>;
Quat qmul(const Quat& a, const Quat& b) {
  double x1 = a[0], y1 = a[1], z1 = a[2], w1 = a[3], x2 = b[0], y2 = b[1], z2 = b[2], w2 = b[3];
  return {w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2, w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2, w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2, w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2};
}
Vec3 qrot(const Quat& q, const Vec3& v) {
  double x = q[0], y = q[1], z = q[2], w = q[3];
  Vec3 t = {2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])};
  return {v[0] + w * t[0] + (y * t[2] - z * t[1]), v[1] + w * t[1] + (z * t[0] - x * t[2]), v[2] + w * t[2] + (x * t[1] - y * t[0])};
}
double r4(double v) { return std::round(v * 1e4) / 1e4; }
}  // namespace

Json Library::skeleton_info(const Asset& a) const {
  auto pk = Package::open(a.path); const Export* sk = nullptr; for (const auto& e : pk->exports) if (e.cls == "Skeleton" && e.name == a.name) { sk = &e; break; }
  if (!sk) throw Error("Skeleton export not found");
  ExportDump d = dump_export(*pk, *sk); SkeletonAsset s = parse_skeleton(*pk, *sk);
  std::vector<std::string> modes;
  if (d.props.contains("BoneTree") && d.props["BoneTree"].is_array())
    for (const auto& b : d.props["BoneTree"]) { std::string m = b.is_object() && b.contains("TranslationRetargetingMode") && b["TranslationRetargetingMode"].is_string() ? b["TranslationRetargetingMode"].get<std::string>() : ""; size_t p = m.rfind("::"); modes.push_back(p == std::string::npos ? m : m.substr(p + 2)); }
  std::vector<std::pair<Vec3, Quat>> W; Json points = Json::array(), bones = Json::array();
  for (size_t i = 0; i < s.bones.size(); ++i) {
    const BoneTransform& bt = s.pose[i]; Quat qq = {bt.q[0], bt.q[1], bt.q[2], bt.q[3]}; Vec3 t = {bt.t[0], bt.t[1], bt.t[2]}; int par = s.bones[i].parent;
    if (par >= 0 && static_cast<size_t>(par) < i) { auto& pp = W[par]; Vec3 r = qrot(pp.second, t); W.push_back({{pp.first[0] + r[0], pp.first[1] + r[1], pp.first[2] + r[2]}, qmul(pp.second, qq)}); }
    else W.push_back({t, qq});
    bones.push_back(Json::array({s.bones[i].name, s.bones[i].parent, i < modes.size() ? modes[i] : std::string()}));
  }
  for (const auto& w : W) { auto g = ue_to_gl(w.first[0], w.first[1], w.first[2]); points.push_back(Json::array({r4(g[0]), r4(g[1]), r4(g[2])})); }
  Json socks = Json::array();
  for (const auto& e : pk->exports) if (e.cls == "SkeletalMeshSocket") {
    Json p = dump_export(*pk, e).props; auto get = [&](const char* k) { return p.contains(k) ? p[k] : Json(nullptr); };
    socks.push_back({{"name", get("SocketName")}, {"bone", get("BoneName")}, {"loc", get("RelativeLocation")}, {"rot", get("RelativeRotation")}, {"scale", get("RelativeScale")}});
  }
  int nm = 0, na = 0;
  for (const auto& x : scan_.assets) { if (x.cls == "SkeletalMesh" && skeleton_name(x) == a.name) ++nm; if (x.cls == "AnimSequence" && skeleton_name(x) == a.name) ++na; }
  return Json{{"name", a.name}, {"bones", bones}, {"points", points}, {"sockets", socks}, {"slot_groups", d.props.contains("SlotGroups") ? d.props["SlotGroups"] : Json::array()}, {"meshes", nm}, {"anims", na}, {"issues", d.issues}};
}

Json Library::anim_info(const Asset& a) const {
  auto pk = Package::open(a.path); const Export* e = nullptr; for (const auto& x : pk->exports) if (x.cls == "AnimSequence" && x.name == a.name) { e = &x; break; }
  if (!e) throw Error("AnimSequence export not found");
  Json p = dump_export(*pk, *e).props; std::string sk = skeleton_name(a); Json meshes = Json::array();
  if (!sk.empty()) for (const auto& x : scan_.assets) if (x.cls == "SkeletalMesh" && skeleton_name(x) == sk) meshes.push_back({{"id", x.id}, {"name", x.name}});
  Json o = {{"name", a.name}, {"skeleton", sk.empty() ? Json(nullptr) : Json(sk)}, {"frames", p.contains("NumFrames") ? p["NumFrames"] : Json(nullptr)}, {"length", p.contains("SequenceLength") ? p["SequenceLength"] : Json(nullptr)},
            {"meshes", meshes}, {"skeleton_asset", !sk.empty() && skel_by_name_.count(lower(sk)) > 0}};
  try { AnimClip c = parse_anim(*pk, *e); o["tracks"] = c.track_table.size(); o["acl"] = {{"version", c.hdr.version}, {"bones", c.hdr.num_bones}, {"samples", c.hdr.num_samples}, {"rate", c.hdr.sample_rate}, {"size", c.hdr.size}, {"segments", c.hdr.num_segments}}; }
  catch (const std::exception& ex) { o["acl_error"] = ex.what(); }
  return o;
}

std::vector<uint8_t> Library::animated_glb(const Asset& anim, const Asset& mesh, int lod, bool textured, bool allow_fallback, Json* stats) const {
  std::string sk = skeleton_name(anim); auto it = sk.empty() ? skel_by_name_.end() : skel_by_name_.find(lower(sk));
  if (it == skel_by_name_.end() && !allow_fallback)
    throw Error("Skeleton asset " + (sk.empty() ? std::string("None") : sk) + ".uasset + .uexp is not in the folders - add it (without it the bones would be mapped wrongly)");
  auto apk = Package::open(anim.path); const Export* ae = nullptr; for (const auto& x : apk->exports) if (x.cls == "AnimSequence" && x.name == anim.name) { ae = &x; break; }
  if (!ae) throw Error("AnimSequence export not found");
  AnimClip clip = parse_anim(*apk, *ae);
  auto mpk = Package::open(mesh.path); const Export* me = first_export(*mpk, {"SkeletalMesh"}); if (!me) throw Error("not a SkeletalMesh");
  SkeletalMesh m = parse_skeletal_mesh(*mpk, *me); SkeletonAsset sa; bool have = it != skel_by_name_.end();
  if (have) { auto spk = Package::open(it->second->path); const Export* se = first_export(*spk, {"Skeleton"}); if (!se) throw Error("Skeleton export not found"); sa = parse_skeleton(*spk, *se); }
  std::vector<uint8_t> glb = animated_to_glb(m, lod, have ? &sa.bones : nullptr, clip, stats);
  if (textured) inject_materials(glb, material_defs(skeletal_slots(*mpk, m), idx_), true);
  return glb;
}

Json Library::views(const Asset& a) const {
  auto V = [](const std::string& id, const std::string& label, bool ok = true, bool partial = false, std::vector<std::string> needs = {}) { return Json{{"id", id}, {"label", label}, {"available", ok}, {"partial", partial}, {"needs", needs}}; };
  std::string base = fs::path(a.path).stem().string(); Json views = Json::array(); std::vector<std::string> missing; const std::string& cat = a.cat;
  auto done = [&](bool complete, Json vs, std::vector<std::string> ms) { return Json{{"name", a.name}, {"cat", cat}, {"complete", complete}, {"views", vs}, {"missing", ms}}; };
  if (cat == "Audio" || cat == "Files") return done(true, Json::array({cat == "Audio" ? V("play", "Play") : V("text", "Text")}), {});
  if (!a.x) return done(false, Json::array({V("info", "Info only", true, true, {base + ".uexp"})}), {base + ".uexp"});
  auto str_or_none = [](const std::string& s) { return s.empty() ? std::string("None") : s; };
  if (cat == "Models") {
    Json i = model_info(a); missing = i["missing"].get<std::vector<std::string>>(); size_t nb = i["bones"].size(); std::string sk = i["skeleton"].is_null() ? "" : i["skeleton"].get<std::string>();
    views.push_back(V("mesh", "Mesh")); views.push_back(V("wireframe", "Wireframe"));
    if (nb) views.push_back(V("bones", "Bones (" + std::to_string(nb) + ")"));
    views.push_back(V("textured", "Textured", true, !missing.empty(), missing));
    if (i["kind"] == "SkeletalMesh") {
      bool has_skel = !sk.empty() && skel_by_name_.count(lower(sk)); std::vector<std::string> need;
      if (!has_skel) need.push_back("skeleton asset " + str_or_none(sk));
      if (i["anims"].empty()) need.push_back("AnimSequence for " + str_or_none(sk));
      views.push_back(V("animated", "Animated (" + std::to_string(i["anims"].size()) + " anims)", need.empty(), false, need));
    }
  } else if (cat == "Textures") {
    auto pk = Package::open(a.path);
    if (a.cls == "PaperSprite") {
      std::string tn; for (const auto& e : pk->exports) if (e.name == a.name && e.cls == "PaperSprite") { Json p = dump_export(*pk, e).props; std::string s = p.value("SourceTexture", ""); tn = s.substr(s.find(':') + 1); }
      bool ok = tex_by_name_.count(lower(tn)) > 0; missing = ok ? std::vector<std::string>{} : std::vector<std::string>{"atlas texture " + tn}; views.push_back(V("sprite", "Sprite", ok, false, missing));
    } else {
      const Export* te = nullptr; for (const auto& e : pk->exports) if (e.name == a.name && e.cls == "Texture2D") te = &e;
      if (!te) throw Error("Texture2D export not found");
      Texture t = parse_texture(*pk, *te); bool ok = false; for (auto& m : t.mips) if (m.has_data) ok = true; const Mip& top = t.mips.at(0); bool low = ok && !top.has_data;
      if (ok) { if (low) missing = {base + ".ubulk (mip0 " + std::to_string(top.w) + "x" + std::to_string(top.h) + ")"}; } else missing = {"pixel data (" + base + ".ubulk)"};
      views.push_back(V("image", "Image", ok, low, missing)); views.push_back(V("channels", "Channels R/G/B/A", ok, low, missing)); views.push_back(V("mips", "Mip chain (" + std::to_string(t.mips.size()) + ")", ok));
      if (t.fmt.find("crunched") != std::string::npos) views[0]["note"] = "crunch format (needs crn decoder)";
    }
  } else if (cat == "Skeletons") {
    bool any = false; for (const auto& x : scan_.assets) if (x.cls == "SkeletalMesh" && skeleton_name(x) == a.name) { any = true; break; }
    views.push_back(V("bones", "Bones + sockets")); views.push_back(V("with_mesh", "On mesh", any, false, {"SkeletalMesh using " + a.name}));
  } else if (cat == "Animations") {
    std::string sk = skeleton_name(a); bool has_skel = !sk.empty() && skel_by_name_.count(lower(sk)); int nm = 0;
    for (const auto& x : scan_.assets) if (x.cls == "SkeletalMesh" && !sk.empty() && skeleton_name(x) == sk) ++nm;
    views.push_back(V("info", "Info (frames, length, tracks)"));
    views.push_back(V("skeleton_anim", "Skeleton only", has_skel, false, has_skel ? std::vector<std::string>{} : std::vector<std::string>{"skeleton asset " + str_or_none(sk)}));
    std::vector<std::string> need; if (!has_skel) need.push_back("skeleton asset " + str_or_none(sk)); if (!nm) need.push_back("SkeletalMesh using " + str_or_none(sk));
    views.push_back(V("mesh_anim", "On mesh (" + std::to_string(nm) + ")", has_skel && nm > 0, false, need));
    for (const auto& v : views) for (const auto& n : v["needs"]) missing.push_back(n.get<std::string>());
  }
  std::vector<std::string> sorted = missing; std::sort(sorted.begin(), sorted.end()); sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
  return done(missing.empty(), views, sorted);
}

}  // namespace ue
