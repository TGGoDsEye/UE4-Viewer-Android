#include "uecore/anim.hpp"
#include <algorithm>
#include <map>

namespace ue {

SkeletonAsset parse_skeleton(const Package& pk, const Export& e) {
  size_t start, end; pk.export_range(e, &start, &end); Reader r = pk.reader(start); read_props(pk, r, end);
  if (r.i32()) r.raw(16);
  int32_t n = r.i32(); if (n < 0 || n > 65535) throw Error("bad bone count");
  SkeletonAsset s;
  for (int i = 0; i < n; ++i) { Bone b; b.name = pk.fname(r); b.parent = r.i32(); s.bones.push_back(std::move(b)); }
  if (r.i32() != n) throw Error("skeleton pose count mismatch");
  for (int i = 0; i < n; ++i) { BoneTransform t; for (float& v : t.q) v = r.f32(); for (float& v : t.t) v = r.f32(); for (float& v : t.s) v = r.f32(); s.pose.push_back(t); }
  return s;
}

AnimClip parse_anim(const Package& pk, const Export& e) {
  size_t start, end; pk.export_range(e, &start, &end); Reader r = pk.reader(start);
  AnimClip c; c.name = e.name; PropResult pr = read_props(pk, r, end); c.props = std::move(pr.props);
  if (c.props.contains("TrackToSkeletonMapTable") && c.props["TrackToSkeletonMapTable"].is_array())
    for (const auto& el : c.props["TrackToSkeletonMapTable"]) c.track_table.push_back(el.is_object() && el.contains("BoneTreeIndex") && el["BoneTreeIndex"].is_number_integer() ? el["BoneTreeIndex"].get<int32_t>() : -1);
  const uint8_t tag[4] = {0x10, 0xAC, 0x10, 0xAC};                         // 0xAC10AC10 little endian
  const uint8_t* b = pk.buf.data(); size_t n = pk.buf.size(), t = std::string::npos;
  for (size_t i = start; i + 4 <= n; ++i) if (std::memcmp(b + i, tag, 4) == 0) { t = i; break; }
  if (t == std::string::npos || t < 8) throw Error("no ACL clip found (different compression scheme?)");
  size_t s = t - 8; uint32_t size; std::memcpy(&size, b + s, 4);
  if (size < 40 || static_cast<uint64_t>(s) + size > n) throw Error("ACL size field out of range");
  AclHeader& h = c.hdr; h.offset = s; h.size = size; std::memcpy(&h.version, b + s + 12, 2); h.algo = b[s + 14];
  std::memcpy(&h.num_bones, b + s + 16, 2); std::memcpy(&h.num_segments, b + s + 18, 2); h.rot_fmt = b[s + 20]; h.trans_fmt = b[s + 21]; h.scale_fmt = b[s + 22];
  std::memcpy(&h.num_samples, b + s + 28, 4); std::memcpy(&h.sample_rate, b + s + 32, 4);
  c.blob.assign(b + s, b + s + size);
  return c;
}

std::vector<uint8_t> animated_to_glb(const SkeletalMesh& m, int lod, const std::vector<Bone>* skeleton_bones, const AnimClip& clip, Json* stats) {
  lod = std::min<int>(lod, static_cast<int>(m.lods.size()) - 1);
  std::vector<uint8_t> glb = skeletal_to_glb(m, lod, true);
  const bool fallback = skeleton_bones == nullptr; const std::vector<Bone>& sb = fallback ? m.bones : *skeleton_bones;
  DecodedClip A = acl_decode(clip.blob.data(), clip.blob.size());
  std::map<std::string, int> name2mesh; for (size_t i = 0; i < m.bones.size(); ++i) name2mesh[m.bones[i].name] = static_cast<int>(i);   // later duplicates win (dict semantics)
  uint32_t jl, bl; std::memcpy(&jl, &glb[12], 4); Json g = Json::parse(glb.begin() + 20, glb.begin() + 20 + jl); std::memcpy(&bl, &glb[20 + jl], 4);
  std::vector<uint8_t> bin(glb.begin() + 28 + jl, glb.begin() + 28 + jl + bl);
  auto add = [&](const std::vector<float>& data, int ctype, size_t count, const char* type, const Json* mn = nullptr, const Json* mx = nullptr) {
    while (bin.size() % 4) bin.push_back(0);
    g["bufferViews"].push_back(Json{{"buffer", 0}, {"byteOffset", bin.size()}, {"byteLength", data.size() * 4}});
    const uint8_t* p = reinterpret_cast<const uint8_t*>(data.data()); bin.insert(bin.end(), p, p + data.size() * 4);
    Json a = Json::object(); a["bufferView"] = g["bufferViews"].size() - 1; a["componentType"] = ctype; a["count"] = count; a["type"] = type;
    if (mn) { a["min"] = *mn; a["max"] = *mx; }
    g["accessors"].push_back(a); return g["accessors"].size() - 1;
  };
  const size_t ns = A.num_samples, nb = A.num_bones;
  std::vector<double> times(ns); std::vector<float> tf(ns); for (size_t i = 0; i < ns; ++i) { times[i] = static_cast<double>(i) / static_cast<double>(A.rate); tf[i] = static_cast<float>(times[i]); }
  Json tmin = Json::array({times.front()}), tmax = Json::array({times.back()});
  size_t t_acc = add(tf, 5126, ns, "SCALAR", &tmin, &tmax);
  Json samplers = Json::array(), channels = Json::array(), skipped = Json::array();
  for (size_t b = 0; b < nb; ++b) {
    int sidx = b < clip.track_table.size() ? clip.track_table[b] : static_cast<int>(b);
    if (sidx < 0 || static_cast<size_t>(sidx) >= sb.size()) { skipped.push_back(sidx); continue; }
    auto it = name2mesh.find(sb[sidx].name); if (it == name2mesh.end()) { skipped.push_back(sb[sidx].name); continue; }
    int node = it->second; std::vector<float> tr, ro, sc; tr.reserve(ns * 3); ro.reserve(ns * 4); sc.reserve(ns * 3);
    for (size_t s = 0; s < ns; ++s) {
      const float* v = &A.data[(s * nb + b) * 10]; double q[4] = {v[0], v[1], v[2], v[3]};
      auto p = ue_to_gl(v[4], v[5], v[6]); auto rq = ue_to_gl_quat(q);
      for (double c : p) tr.push_back(static_cast<float>(c));
      for (double c : rq) ro.push_back(static_cast<float>(c));
      sc.push_back(v[7]); sc.push_back(v[9]); sc.push_back(v[8]);
    }
    struct Ch { const char* path; const std::vector<float>* vals; const char* type; };
    for (const Ch& c : {Ch{"translation", &tr, "VEC3"}, Ch{"rotation", &ro, "VEC4"}, Ch{"scale", &sc, "VEC3"}}) {
      size_t a = add(*c.vals, 5126, ns, c.type);
      samplers.push_back(Json{{"input", t_acc}, {"output", a}, {"interpolation", "LINEAR"}});
      channels.push_back(Json{{"sampler", samplers.size() - 1}, {"target", Json{{"node", node}, {"path", c.path}}}});
    }
  }
  g["animations"] = Json::array({Json{{"name", clip.name}, {"samplers", samplers}, {"channels", channels}}});
  g["buffers"][0]["byteLength"] = bin.size();                                // unpadded, like the reference
  std::string js = g.dump(); while (js.size() % 4) js += ' '; while (bin.size() % 4) bin.push_back(0);
  std::vector<uint8_t> out; auto u32 = [&](uint32_t v) { for (int k = 0; k < 4; ++k) out.push_back(static_cast<uint8_t>(v >> (8 * k))); };
  out.insert(out.end(), {'g', 'l', 'T', 'F'}); u32(2); u32(static_cast<uint32_t>(12 + 8 + js.size() + 8 + bin.size()));
  u32(static_cast<uint32_t>(js.size())); out.insert(out.end(), {'J', 'S', 'O', 'N'}); out.insert(out.end(), js.begin(), js.end());
  u32(static_cast<uint32_t>(bin.size())); out.insert(out.end(), {'B', 'I', 'N', 0}); out.insert(out.end(), bin.begin(), bin.end());
  if (stats) *stats = Json{{"mesh", m.name}, {"anim", clip.name}, {"frames", ns}, {"rate", A.rate}, {"channels", channels.size()}, {"skipped", skipped}, {"mesh_bones", m.bones.size()}, {"skeleton_bones", sb.size()}, {"skeleton_fallback", fallback}};
  return out;
}

}  // namespace ue
