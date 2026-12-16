#include "uecore/mesh.hpp"
#include <cmath>

namespace ue {
namespace {

template <class T> std::vector<T> read_arr(Reader& r) {                  // i32 count + raw T[]
  int32_t n = r.i32();
  if (n < 0 || n > 50000000) throw Error("bad array count " + std::to_string(n) + " @" + std::to_string(r.pos()));
  const uint8_t* p = r.raw(static_cast<int64_t>(n) * static_cast<int64_t>(sizeof(T)));
  std::vector<T> v(static_cast<size_t>(n)); if (n) std::memcpy(v.data(), p, static_cast<size_t>(n) * sizeof(T));
  return v;
}

struct Bulk { int32_t es = 0, n = 0; std::vector<uint8_t> data; };
Bulk bulk(Reader& r) {                                                    // i32 elemSize, i32 count, bytes
  Bulk b; b.es = r.i32(); b.n = r.i32();
  if (b.es < 0 || b.n < 0 || static_cast<int64_t>(b.es) * b.n > static_cast<int64_t>(r.size())) throw Error("bad bulk header es=" + std::to_string(b.es) + " n=" + std::to_string(b.n));
  const uint8_t* p = r.raw(static_cast<int64_t>(b.es) * b.n); b.data.assign(p, p + static_cast<size_t>(b.es) * b.n);
  return b;
}

SkSection parse_section(Reader& r) {
  SkSection s; r.u8(); r.u8();
  s.material = r.u16(); s.base_index = r.u32(); s.num_tris = r.u32();
  r.raw(20);
  int32_t nb = r.i32(); if (nb < 0 || nb > 1024) throw Error("bad bonemap count " + std::to_string(nb));
  const uint8_t* p = r.raw(static_cast<int64_t>(nb) * 2); s.bonemap.resize(nb); if (nb) std::memcpy(s.bonemap.data(), p, static_cast<size_t>(nb) * 2);
  s.num_verts = r.i32(); s.max_infl = r.i32();
  r.raw(12); r.raw(2); r.raw(16);
  s.cloth_lod = r.i32();
  return s;
}

SkLod parse_sk_lod(Reader& r, bool has_vertex_colors) {
  SkLod L; r.u8(); r.u8();
  int32_t ns = r.i32(); if (!(ns > 0 && ns < 256)) throw Error("bad section count " + std::to_string(ns));
  for (int i = 0; i < ns; ++i) L.sections.push_back(parse_section(r));
  uint8_t isz = r.u8(); int32_t es = r.i32(), cnt = r.i32();
  if ((isz != 2 && isz != 4) || es != isz || cnt < 0) throw Error("bad index container isz=" + std::to_string(isz) + " es=" + std::to_string(es));
  const uint8_t* ip = r.raw(static_cast<int64_t>(cnt) * isz); L.indices.resize(cnt);
  for (int32_t i = 0; i < cnt; ++i) { if (isz == 2) { uint16_t v; std::memcpy(&v, ip + 2 * static_cast<size_t>(i), 2); L.indices[i] = v; } else { uint32_t v; std::memcpy(&v, ip + 4 * static_cast<size_t>(i), 4); L.indices[i] = v; } }
  L.active_bones = read_arr<uint16_t>(r);
  L.size = r.u32(); L.num_verts = r.u32();
  L.required_bones = read_arr<uint16_t>(r); L.import_map = read_arr<int32_t>(r);
  L.max_import = r.i32(); L.num_uv = r.i32();
  r.raw(2);                                                            // vertex buffer strip flags
  int32_t nuv = r.i32(), full = r.i32();
  for (int i = 0; i < 3; ++i) L.ext[i] = r.f32();
  for (int i = 0; i < 3; ++i) L.origin[i] = r.f32();
  Bulk vb = bulk(r); int uvsz = full ? 8 : 4;
  if (nuv < 0 || nuv > 8 || vb.es != 20 + nuv * uvsz) throw Error("unexpected vertex stride " + std::to_string(vb.es) + " (uv=" + std::to_string(nuv) + " full=" + std::to_string(full) + ")");
  if (static_cast<int64_t>(vb.n) != static_cast<int64_t>(L.num_verts)) throw Error("vertex count mismatch " + std::to_string(vb.n) + " vs " + std::to_string(L.num_verts));
  L.full_uv = full != 0; L.n_uv = nuv; L.vstride = vb.es; L.vdata = std::move(vb.data);
  r.raw(2);                                                            // skin weight buffer strip flags
  r.i32(); r.i32();                                                    // extra influences, vertex count
  Bulk sb = bulk(r);
  if (static_cast<int64_t>(sb.n) != static_cast<int64_t>(L.num_verts) || (sb.es != 8 && sb.es != 16)) throw Error("unexpected skin stride " + std::to_string(sb.es));
  L.skin_stride = sb.es; L.skin = std::move(sb.data);
  if (has_vertex_colors) {
    r.raw(2); r.i32(); int32_t nv = r.i32();
    if (nv > 0) { Bulk cb = bulk(r); if (cb.es == 4 && static_cast<int64_t>(cb.n) == static_cast<int64_t>(L.num_verts)) { L.has_colors = true; L.colors = std::move(cb.data); } }
  }
  return L;
}

std::vector<uint32_t> parse_index_buffer(Reader& r) {
  int32_t is32 = r.i32(), es = r.i32(), nbytes = r.i32(); std::vector<uint32_t> out;
  if (nbytes == 0) return out;                                          // empty buffers keep es=0 or 1
  if (es != 1 || nbytes < 0 || nbytes % (is32 ? 4 : 2)) throw Error("bad index buffer es=" + std::to_string(es) + " bytes=" + std::to_string(nbytes));
  const uint8_t* p = r.raw(nbytes); size_t n = static_cast<size_t>(nbytes) / (is32 ? 4 : 2); out.resize(n);
  for (size_t i = 0; i < n; ++i) { if (is32) std::memcpy(&out[i], p + 4 * i, 4); else { uint16_t v; std::memcpy(&v, p + 2 * i, 2); out[i] = v; } }
  return out;
}

StLod parse_st_lod(Reader& r) {
  StLod L; r.u8(); r.u8();
  int32_t ns = r.i32(); if (!(ns >= 0 && ns < 256)) throw Error("bad section count " + std::to_string(ns));
  for (int i = 0; i < ns; ++i) { StSection s; s.material = r.i32(); s.first_index = r.i32(); s.num_tris = r.i32(); s.min_v = r.i32(); s.max_v = r.i32(); s.collision = r.i32(); s.shadow = r.i32(); L.sections.push_back(s); }
  r.f32();                                                              // MaxDeformation
  int32_t stride = r.i32(), nv = r.i32(); Bulk pb = bulk(r);
  if (stride != 12 || pb.es != 12 || pb.n != nv || nv < 0) throw Error("bad position buffer");
  L.num_verts = static_cast<uint32_t>(nv); L.pos = std::move(pb.data);
  r.raw(2); int32_t nuv = r.i32(); r.i32(); int32_t nv2 = r.i32(), full = r.i32(), high = r.i32();
  Bulk vb = bulk(r); int32_t expect = (high ? 16 : 8) + nuv * (full ? 8 : 4);
  if (nuv < 0 || nuv > 8 || nv2 != nv || vb.es != expect || vb.n != nv) throw Error("unexpected vertex stride " + std::to_string(vb.es) + " (expected " + std::to_string(expect) + ")");
  L.n_uv = nuv; L.full_uv = full != 0; L.high_tan = high != 0; L.vstride = vb.es; L.vdata = std::move(vb.data);
  r.raw(2); r.i32(); int32_t cn = r.i32();
  if (cn > 0) { Bulk cb = bulk(r); if (cb.es == 4 && cb.n == nv) { L.has_colors = true; L.colors = std::move(cb.data); } }
  L.indices = parse_index_buffer(r);
  for (int i = 0; i < 5; ++i) parse_index_buffer(r);                    // reversed, depth-only, rev-depth-only, wireframe, adjacency
  return L;
}

}  // namespace

SkeletalMesh parse_skeletal_mesh(const Package& pk, const Export& e) {
  size_t start, end; pk.export_range(e, &start, &end);
  Reader r = pk.reader(start); SkeletalMesh m; m.name = e.name;
  PropResult pr = read_props(pk, r, end); m.props = std::move(pr.props);
  if (r.i32()) r.raw(16);
  r.u8(); r.u8();
  for (int i = 0; i < 7; ++i) m.bounds[i] = r.f32();
  int32_t nmat = r.i32(); if (nmat < 0 || nmat > 4096) throw Error("bad material count");
  for (int i = 0; i < nmat; ++i) {
    int32_t ref = r.i32(); std::string slot = pk.fname(r); r.i32(); r.i32(); for (int k = 0; k < 4; ++k) r.f32();
    std::string nm = (ref < 0 && static_cast<size_t>(-static_cast<int64_t>(ref) - 1) < pk.imports.size()) ? pk.imports[-static_cast<int64_t>(ref) - 1].object_name : std::to_string(ref);
    m.materials.push_back({nm, slot});
  }
  int32_t nb = r.i32(); if (nb < 0 || nb > 65535) throw Error("bad bone count");
  for (int i = 0; i < nb; ++i) { Bone b; b.name = pk.fname(r); b.parent = r.i32(); m.bones.push_back(std::move(b)); }
  int32_t npz = r.i32(); if (npz != nb) throw Error("pose count " + std::to_string(npz) + " != bones " + std::to_string(nb));
  for (int i = 0; i < npz; ++i) { BoneTransform t; for (float& v : t.q) v = r.f32(); for (float& v : t.t) v = r.f32(); for (float& v : t.s) v = r.f32(); m.pose.push_back(t); }
  int32_t nmap = r.i32(); if (nmap < 0 || nmap > 65535) throw Error("bad name map count");
  for (int i = 0; i < nmap; ++i) { pk.fname(r); r.i32(); }               // name -> index map (redundant)
  int32_t nl = r.i32(); if (!(nl > 0 && nl < 16)) throw Error("bad LOD count " + std::to_string(nl));
  bool vc = m.props.contains("bHasVertexColors") && m.props["bHasVertexColors"].is_boolean() && m.props["bHasVertexColors"].get<bool>();
  for (int i = 0; i < nl; ++i) m.lods.push_back(parse_sk_lod(r, vc));
  m.end = r.pos(); m.export_end = end;
  return m;
}

StaticMesh parse_static_mesh(const Package& pk, const Export& e) {
  size_t start, end; pk.export_range(e, &start, &end);
  Reader r = pk.reader(start); StaticMesh m; m.name = e.name;
  PropResult pr = read_props(pk, r, end); m.props = std::move(pr.props);
  if (r.i32()) r.raw(16);
  r.u8(); r.u8(); r.i32();                                              // strip flags, bCooked
  r.i32(); r.i32(); r.raw(16);                                          // BodySetup, NavCollision, LightingGuid
  int32_t nsock = r.i32(); if (nsock < 0 || nsock > 100000) throw Error("bad socket count");
  for (int i = 0; i < nsock; ++i) r.i32();
  int32_t nl = r.i32(); if (!(nl > 0 && nl < 16)) throw Error("bad LOD count " + std::to_string(nl));
  for (int i = 0; i < nl; ++i) m.lods.push_back(parse_st_lod(r));
  m.end = r.pos(); m.export_end = end;
  return m;
}

std::vector<std::string> material_names(const Package& pk) {
  std::vector<std::string> v;
  for (const auto& im : pk.imports) if (im.class_name == "MaterialInstanceConstant" || im.class_name == "Material") v.push_back(im.object_name);
  return v;
}

}  // namespace ue
