// glb.cpp - GLB / OBJ writers. Every numeric step mirrors ue4mesh.py (double math, float32 storage) so the output is reproducible bit for bit.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include "uecore/mesh.hpp"

namespace ue {
namespace {

constexpr double SC = 0.01;
using Mat4 = std::array<std::array<double, 4>, 4>;

// ---- math (identical operation order to ue4mesh.py)
// CPython >= 3.12 sums floats with compensated (Neumaier) summation; the reference output was produced that way, so mirror it exactly.
struct PySum {
  double s = 0, c = 0;
  void add(double x) { double t = s + x; if (std::fabs(s) >= std::fabs(x)) c += (s - t) + x; else c += (x - t) + s; s = t; }
  double result() const { return std::isfinite(c) ? s + c : s; }
};
Mat4 mat_mul(const Mat4& a, const Mat4& b) { Mat4 o{}; for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) { PySum s; for (int k = 0; k < 4; ++k) s.add(a[i][k] * b[k][j]); o[i][j] = s.result(); } return o; }
std::array<std::array<double, 3>, 3> quat_to_mat(const double q[4]) {
  double x = q[0], y = q[1], z = q[2], w = q[3]; double n = std::sqrt(x*x + y*y + z*z + w*w); if (n == 0) n = 1.0; x /= n; y /= n; z /= n; w /= n;
  return {{{1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w)}, {2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w)}, {2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y)}}};
}
std::array<double, 4> mat_to_quat(const std::array<std::array<double, 3>, 3>& m) {
  double t = m[0][0] + m[1][1] + m[2][2], w, x, y, z, s;
  if (t > 0) { s = std::sqrt(t + 1) * 2; w = s / 4; x = (m[2][1] - m[1][2]) / s; y = (m[0][2] - m[2][0]) / s; z = (m[1][0] - m[0][1]) / s; }
  else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) { s = std::sqrt(1 + m[0][0] - m[1][1] - m[2][2]) * 2; w = (m[2][1] - m[1][2]) / s; x = s / 4; y = (m[0][1] + m[1][0]) / s; z = (m[0][2] + m[2][0]) / s; }
  else if (m[1][1] > m[2][2]) { s = std::sqrt(1 + m[1][1] - m[0][0] - m[2][2]) * 2; w = (m[0][2] - m[2][0]) / s; x = (m[0][1] + m[1][0]) / s; y = s / 4; z = (m[1][2] + m[2][1]) / s; }
  else { s = std::sqrt(1 + m[2][2] - m[0][0] - m[1][1]) * 2; w = (m[1][0] - m[0][1]) / s; x = (m[0][2] + m[2][0]) / s; y = (m[1][2] + m[2][1]) / s; z = s / 4; }
  return {x, y, z, w};
}
Mat4 mat_inv_rigid(const Mat4& m) {
  double R[3][3]; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) R[i][j] = m[j][i];
  double t[3]; for (int i = 0; i < 3; ++i) t[i] = -(R[i][0] * m[0][3] + R[i][1] * m[1][3] + R[i][2] * m[2][3]);
  return {{{R[0][0], R[0][1], R[0][2], t[0]}, {R[1][0], R[1][1], R[1][2], t[1]}, {R[2][0], R[2][1], R[2][2], t[2]}, {0, 0, 0, 1}}};
}
std::array<double, 3> to_gl(double x, double y, double z) { return {x * SC, z * SC, y * SC}; }
std::array<double, 4> to_gl_quat(const double q[4]) {
  auto r = quat_to_mat(q); const int sw[3] = {0, 2, 1}; std::array<std::array<double, 3>, 3> g{};
  for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) g[i][j] = r[sw[i]][sw[j]];
  return mat_to_quat(g);
}

double half_to_double(uint16_t h) {                                         // exact IEEE half -> double (python struct 'e')
  int s = (h >> 15) & 1, e = (h >> 10) & 31, f = h & 1023; double v;
  if (e == 0) v = std::ldexp(static_cast<double>(f), -24); else if (e == 31) v = f ? NAN : INFINITY; else v = std::ldexp(static_cast<double>(f + 1024), e - 25);
  return s ? -v : v;
}
inline float rdf(const uint8_t* p) { float f; std::memcpy(&f, p, 4); return f; }
inline uint16_t rdh(const uint8_t* p) { uint16_t h; std::memcpy(&h, p, 2); return h; }

// ---- GLB builder
struct Glb {
  std::vector<uint8_t> bin; Json views = Json::array(), accs = Json::array();
  void pad() { while (bin.size() % 4) bin.push_back(0); }
  int view(const uint8_t* d, size_t n, int target = 0) {
    pad(); Json v = Json::object(); v["buffer"] = 0; v["byteOffset"] = bin.size(); v["byteLength"] = n; if (target) v["target"] = target;
    bin.insert(bin.end(), d, d + n); views.push_back(v); return static_cast<int>(views.size()) - 1;
  }
  int acc(int view_, int ctype, size_t count, const char* type, const std::array<double, 3>* mn = nullptr, const std::array<double, 3>* mx = nullptr, bool norm = false) {
    Json a = Json::object(); a["bufferView"] = view_; a["componentType"] = ctype; a["count"] = count; a["type"] = type;
    if (mn) { a["min"] = Json::array({(*mn)[0], (*mn)[1], (*mn)[2]}); a["max"] = Json::array({(*mx)[0], (*mx)[1], (*mx)[2]}); }
    if (norm) a["normalized"] = true;
    accs.push_back(a); return static_cast<int>(accs.size()) - 1;
  }
  std::vector<uint8_t> finish(Json gltf) {
    gltf["accessors"] = accs; gltf["bufferViews"] = views; gltf["buffers"] = Json::array({Json{{"byteLength", 0}}});
    pad(); gltf["buffers"][0]["byteLength"] = bin.size();
    std::string js = gltf.dump(); while (js.size() % 4) js += ' ';
    std::vector<uint8_t> out; auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i))); };
    out.insert(out.end(), {'g', 'l', 'T', 'F'}); u32(2); u32(static_cast<uint32_t>(12 + 8 + js.size() + 8 + bin.size()));
    u32(static_cast<uint32_t>(js.size())); out.insert(out.end(), {'J', 'S', 'O', 'N'}); out.insert(out.end(), js.begin(), js.end());
    u32(static_cast<uint32_t>(bin.size())); out.insert(out.end(), {'B', 'I', 'N', 0}); out.insert(out.end(), bin.begin(), bin.end());
    return out;
  }
};

template <class T> int add_floats(Glb& g, const std::vector<T>& v, int target) { return g.view(reinterpret_cast<const uint8_t*>(v.data()), v.size() * sizeof(T), target); }

struct VertexData { std::vector<std::array<double, 3>> p, n; std::vector<std::array<double, 2>> uv; };   // glTF space (p) / swizzled (n)

void min_max(const std::vector<std::array<double, 3>>& gp, std::array<double, 3>* mn, std::array<double, 3>* mx) {
  *mn = gp.empty() ? std::array<double, 3>{0, 0, 0} : gp[0]; *mx = *mn;
  for (const auto& p : gp) for (int k = 0; k < 3; ++k) { (*mn)[k] = std::min((*mn)[k], p[k]); (*mx)[k] = std::max((*mx)[k], p[k]); }
}

Json material_json(const std::string& name) { Json m = Json::object(); m["name"] = name; m["pbrMetallicRoughness"] = Json{{"metallicFactor", 0.0}, {"roughnessFactor", 0.8}}; return m; }

void emit_geometry(Glb& g, const VertexData& v, bool has_uv, bool has_colors, const std::vector<uint8_t>& colors, size_t num_verts, Json* attrs) {
  std::array<double, 3> mn, mx; min_max(v.p, &mn, &mx);
  std::vector<float> fp; fp.reserve(v.p.size() * 3); for (auto& p : v.p) for (double c : p) fp.push_back(static_cast<float>(c));
  std::vector<float> fn; fn.reserve(v.n.size() * 3); for (auto& p : v.n) for (double c : p) fn.push_back(static_cast<float>(c));
  (*attrs)["POSITION"] = g.acc(add_floats(g, fp, 34962), 5126, v.p.size(), "VEC3", &mn, &mx);
  (*attrs)["NORMAL"] = g.acc(add_floats(g, fn, 34962), 5126, v.n.size(), "VEC3");
  if (has_uv) { std::vector<float> fu; fu.reserve(v.uv.size() * 2); for (auto& u : v.uv) { fu.push_back(static_cast<float>(u[0])); fu.push_back(static_cast<float>(u[1])); }
    (*attrs)["TEXCOORD_0"] = g.acc(add_floats(g, fu, 34962), 5126, v.uv.size(), "VEC2"); }
  if (has_colors) (*attrs)["COLOR_0"] = g.acc(g.view(colors.data(), colors.size(), 34962), 5121, num_verts, "VEC4", nullptr, nullptr, true);
}

void check_index_range(const std::vector<uint32_t>& idx, size_t first, size_t count, size_t nverts) {   // never emit a primitive that points outside the vertex buffer
  for (size_t i = first; i < first + count && i < idx.size(); ++i) if (idx[i] >= nverts) throw Error("index " + std::to_string(idx[i]) + " >= vertex count " + std::to_string(nverts));
}

}  // namespace

std::array<double, 3> ue_to_gl(double x, double y, double z) { return to_gl(x, y, z); }
std::array<double, 4> ue_to_gl_quat(const double q[4]) { return to_gl_quat(q); }

std::vector<uint8_t> skeletal_to_glb(const SkeletalMesh& m, int lod, bool with_skin) {
  if (lod < 0 || lod >= static_cast<int>(m.lods.size())) throw Error("LOD out of range");
  const SkLod& L = m.lods[lod]; const size_t NV = L.num_verts; Glb g; VertexData v;
  if (L.vdata.size() < NV * static_cast<size_t>(L.vstride)) throw Error("vertex data too short");
  const size_t uvstep = L.full_uv ? 8 : 4;
  for (size_t i = 0; i < NV; ++i) {
    const uint8_t* d = L.vdata.data() + i * L.vstride;
    v.p.push_back(to_gl(rdf(d + 8), rdf(d + 12), rdf(d + 16)));
    double nx = d[4] / 127.5 - 1.0, ny = d[5] / 127.5 - 1.0, nz = d[6] / 127.5 - 1.0; v.n.push_back({nx, nz, ny});   // to_gl_dir = (x,z,y)
    if (L.n_uv) { const uint8_t* u = d + 20; v.uv.push_back(L.full_uv ? std::array<double, 2>{rdf(u), rdf(u + 4)} : std::array<double, 2>{half_to_double(rdh(u)), half_to_double(rdh(u + 2))}); }
    (void)uvstep;
  }
  Json attrs = Json::object(); emit_geometry(g, v, L.n_uv > 0, L.has_colors, L.colors, NV, &attrs);
  if (with_skin) {
    // vertex -> section (first section whose triangles reference it), used to resolve section-local bone indices
    std::vector<int> vsec(NV, -1);
    for (size_t si = 0; si < L.sections.size(); ++si) { const auto& s = L.sections[si]; size_t first = s.base_index, cnt = static_cast<size_t>(s.num_tris) * 3;
      for (size_t k = first; k < first + cnt && k < L.indices.size(); ++k) { uint32_t vi = L.indices[k]; if (vi < NV && vsec[vi] < 0) vsec[vi] = static_cast<int>(si); } }
    if (L.skin.size() < NV * static_cast<size_t>(L.skin_stride)) throw Error("skin data too short");
    const int k4 = L.skin_stride / 2; std::vector<uint16_t> J; std::vector<uint8_t> W; J.reserve(NV * 4); W.reserve(NV * 4);
    for (size_t i = 0; i < NV; ++i) {
      const uint8_t* o = L.skin.data() + i * L.skin_stride; const SkSection& s = L.sections[vsec[i] >= 0 ? vsec[i] : 0];
      std::vector<std::pair<int, double>> inf;
      for (int k = 0; k < k4; ++k) { uint8_t b = o[k], w = o[k4 + k]; if (w) inf.push_back({b < s.bonemap.size() ? s.bonemap[b] : 0, w / 255.0}); }
      if (inf.empty()) inf.push_back({0, 1.0});
      std::stable_sort(inf.begin(), inf.end(), [](const auto& a, const auto& b) { return a.second > b.second; }); if (inf.size() > 4) inf.resize(4);
      PySum ps; for (auto& x : inf) ps.add(x.second); double tot = ps.result(); if (tot == 0) tot = 1;
      int ws[4] = {0, 0, 0, 0}; int sum = 0; for (size_t k = 0; k < inf.size(); ++k) { ws[k] = static_cast<int>(std::nearbyint(inf[k].second / tot * 255)); sum += ws[k]; }
      ws[0] += 255 - sum;
      for (int k = 0; k < 4; ++k) { J.push_back(k < static_cast<int>(inf.size()) ? static_cast<uint16_t>(inf[k].first) : 0); W.push_back(static_cast<uint8_t>(ws[k])); }
    }
    attrs["JOINTS_0"] = g.acc(g.view(reinterpret_cast<const uint8_t*>(J.data()), J.size() * 2, 34962), 5123, NV, "VEC4");
    attrs["WEIGHTS_0"] = g.acc(g.view(W.data(), W.size(), 34962), 5121, NV, "VEC4", nullptr, nullptr, true);
  }
  Json materials = Json::array(), prims = Json::array();
  for (const auto& s : L.sections) {
    size_t first = s.base_index, cnt = static_cast<size_t>(s.num_tris) * 3;
    size_t avail = first < L.indices.size() ? std::min(cnt, L.indices.size() - first) : 0;                 // python slice semantics
    check_index_range(L.indices, first, avail, NV);
    std::vector<uint32_t> seg(L.indices.begin() + (avail ? first : 0), L.indices.begin() + (avail ? first : 0) + avail);
    int iv = g.view(reinterpret_cast<const uint8_t*>(seg.data()), seg.size() * 4, 34963);
    while (materials.size() <= s.material) { size_t k = materials.size(); materials.push_back(material_json(k < m.materials.size() ? m.materials[k].slot : "mat" + std::to_string(k))); }
    Json p = Json::object(); p["attributes"] = attrs; p["indices"] = g.acc(iv, 5125, seg.size(), "SCALAR"); p["material"] = s.material; p["mode"] = 4; prims.push_back(p);
  }
  Json nodes = Json::array(), scene; Json gltf = Json::object(); Json skins;
  if (with_skin) {
    const size_t NB = m.bones.size(); std::vector<Mat4> G; G.reserve(NB);
    for (size_t i = 0; i < NB; ++i) {
      const auto& bt = m.pose[i]; double q[4] = {bt.q[0], bt.q[1], bt.q[2], bt.q[3]};
      Json n = Json::object(); n["name"] = m.bones[i].name; auto tr = to_gl(bt.t[0], bt.t[1], bt.t[2]); n["translation"] = Json::array({tr[0], tr[1], tr[2]});
      auto rq = to_gl_quat(q); n["rotation"] = Json::array({rq[0], rq[1], rq[2], rq[3]}); n["scale"] = Json::array({static_cast<double>(bt.s[0]), static_cast<double>(bt.s[2]), static_cast<double>(bt.s[1])});
      nodes.push_back(n);
      auto rm = quat_to_mat(q); Mat4 loc = {{{rm[0][0], rm[0][1], rm[0][2], static_cast<double>(bt.t[0])}, {rm[1][0], rm[1][1], rm[1][2], static_cast<double>(bt.t[1])}, {rm[2][0], rm[2][1], rm[2][2], static_cast<double>(bt.t[2])}, {0, 0, 0, 1}}};
      int par = m.bones[i].parent; if (par >= static_cast<int>(i)) throw Error("bone parent index must precede the bone"); 
      G.push_back(par < 0 ? loc : mat_mul(G[par], loc));
    }
    for (size_t i = 0; i < NB; ++i) { int par = m.bones[i].parent; if (par >= 0) { if (!nodes[par].contains("children")) nodes[par]["children"] = Json::array(); nodes[par]["children"].push_back(i); } }
    std::vector<float> ibm; ibm.reserve(NB * 16);
    for (const auto& gm : G) {
      Mat4 gg = {{{gm[0][0], gm[0][1], gm[0][2], gm[0][3] * SC}, {gm[1][0], gm[1][1], gm[1][2], gm[1][3] * SC}, {gm[2][0], gm[2][1], gm[2][2], gm[2][3] * SC}, {0, 0, 0, 1}}};
      const int sw[3] = {0, 2, 1}; Mat4 gl{}; for (int i = 0; i < 3; ++i) { for (int j = 0; j < 3; ++j) gl[i][j] = gg[sw[i]][sw[j]]; gl[i][3] = gg[sw[i]][3]; } gl[3] = {0, 0, 0, 1};
      Mat4 inv = mat_inv_rigid(gl); for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) ibm.push_back(static_cast<float>(inv[r][c]));       // column-major
    }
    int a_ibm = g.acc(g.view(reinterpret_cast<const uint8_t*>(ibm.data()), ibm.size() * 4), 5126, NB, "MAT4");
    std::vector<int> roots; for (size_t i = 0; i < NB; ++i) if (m.bones[i].parent < 0) roots.push_back(static_cast<int>(i));
    size_t mesh_node = nodes.size(); Json mn = Json::object(); mn["name"] = m.name; mn["mesh"] = 0; mn["skin"] = 0; nodes.push_back(mn);
    scene = Json::array(); for (int r : roots) scene.push_back(r); scene.push_back(mesh_node);
    Json sk = Json::object(); Json jl = Json::array(); for (size_t i = 0; i < NB; ++i) jl.push_back(i);
    sk["joints"] = jl; sk["inverseBindMatrices"] = a_ibm; sk["skeleton"] = roots.empty() ? 0 : roots[0]; skins = Json::array({sk});
  } else { Json mn = Json::object(); mn["name"] = m.name; mn["mesh"] = 0; nodes.push_back(mn); scene = Json::array({0}); }
  gltf["asset"] = Json{{"version", "2.0"}, {"generator", "uecore"}}; gltf["scene"] = 0; gltf["scenes"] = Json::array({Json{{"nodes", scene}}}); gltf["nodes"] = nodes;
  Json mesh = Json::object(); mesh["name"] = m.name; mesh["primitives"] = prims; gltf["meshes"] = Json::array({mesh}); gltf["materials"] = materials;
  if (!skins.is_null()) gltf["skins"] = skins;
  return g.finish(gltf);
}

std::vector<uint8_t> static_to_glb(const StaticMesh& m, int lod, const std::vector<std::string>& mat_names) {
  if (lod < 0 || lod >= static_cast<int>(m.lods.size())) throw Error("LOD out of range");
  const StLod& L = m.lods[lod]; const size_t NV = L.num_verts; Glb g; VertexData v;
  if (L.pos.size() < NV * 12 || L.vdata.size() < NV * static_cast<size_t>(L.vstride)) throw Error("vertex data too short");
  const size_t tb = L.high_tan ? 16 : 8;
  for (size_t i = 0; i < NV; ++i) {
    const uint8_t* p = L.pos.data() + i * 12; v.p.push_back(to_gl(rdf(p), rdf(p + 4), rdf(p + 8)));
    const uint8_t* d = L.vdata.data() + i * L.vstride;
    if (L.high_tan) { int16_t z[4]; std::memcpy(z, d + 8, 8); v.n.push_back({z[0] / 32767.0, z[2] / 32767.0, z[1] / 32767.0}); }
    else v.n.push_back({d[4] / 127.5 - 1.0, d[6] / 127.5 - 1.0, d[5] / 127.5 - 1.0});
    if (L.n_uv) { const uint8_t* u = d + tb; v.uv.push_back(L.full_uv ? std::array<double, 2>{rdf(u), rdf(u + 4)} : std::array<double, 2>{half_to_double(rdh(u)), half_to_double(rdh(u + 2))}); }
  }
  Json attrs = Json::object(); emit_geometry(g, v, L.n_uv > 0, L.has_colors, L.colors, NV, &attrs);
  Json prims = Json::array(), materials = Json::array();
  for (const auto& s : L.sections) {
    if (s.first_index < 0 || s.num_tris < 0 || s.material < 0 || s.material > 4096) throw Error("bad section");
    size_t first = static_cast<size_t>(s.first_index), cnt = static_cast<size_t>(s.num_tris) * 3;
    size_t avail = first < L.indices.size() ? std::min(cnt, L.indices.size() - first) : 0;
    check_index_range(L.indices, first, avail, NV);
    std::vector<uint32_t> seg(L.indices.begin() + (avail ? first : 0), L.indices.begin() + (avail ? first : 0) + avail);
    int iv = g.view(reinterpret_cast<const uint8_t*>(seg.data()), seg.size() * 4, 34963);
    while (static_cast<int>(materials.size()) <= s.material) { size_t k = materials.size(); materials.push_back(material_json(k < mat_names.size() ? mat_names[k] : "mat" + std::to_string(k))); }
    Json p = Json::object(); p["attributes"] = attrs; p["indices"] = g.acc(iv, 5125, seg.size(), "SCALAR"); p["material"] = s.material; p["mode"] = 4; prims.push_back(p);
  }
  Json gltf = Json::object(); gltf["asset"] = Json{{"version", "2.0"}, {"generator", "uecore"}}; gltf["scene"] = 0; gltf["scenes"] = Json::array({Json{{"nodes", Json::array({0})}}});
  gltf["nodes"] = Json::array({Json{{"name", m.name}, {"mesh", 0}}}); Json mesh = Json::object(); mesh["name"] = m.name; mesh["primitives"] = prims; gltf["meshes"] = Json::array({mesh}); gltf["materials"] = materials;
  return g.finish(gltf);
}

std::string skeletal_to_obj(const SkeletalMesh& m, int lod) {
  if (lod < 0 || lod >= static_cast<int>(m.lods.size())) throw Error("LOD out of range");
  const SkLod& L = m.lods[lod]; std::string o; char b[160];
  std::snprintf(b, sizeof b, "# %s LOD%d\n", m.name.c_str(), lod); o += b;
  for (size_t i = 0; i < L.num_verts; ++i) { const uint8_t* d = L.vdata.data() + i * L.vstride; std::snprintf(b, sizeof b, "v %.5f %.5f %.5f\n", rdf(d + 8) * SC, rdf(d + 16) * SC, rdf(d + 12) * SC); o += b; }
  for (size_t i = 0; i < L.num_verts; ++i) {
    if (!L.n_uv) { o += "vt 0 0\n"; continue; } const uint8_t* u = L.vdata.data() + i * L.vstride + 20;
    double a = L.full_uv ? rdf(u) : half_to_double(rdh(u)), c = L.full_uv ? rdf(u + 4) : half_to_double(rdh(u + 2)); std::snprintf(b, sizeof b, "vt %.6f %.6f\n", a, 1 - c); o += b; }
  for (size_t i = 0; i < L.num_verts; ++i) { const uint8_t* d = L.vdata.data() + i * L.vstride; std::snprintf(b, sizeof b, "vn %.5f %.5f %.5f\n", d[4] / 127.5 - 1.0, d[6] / 127.5 - 1.0, d[5] / 127.5 - 1.0); o += b; }
  for (size_t si = 0; si < L.sections.size(); ++si) {
    const auto& s = L.sections[si]; std::string mat = s.material < m.materials.size() ? m.materials[s.material].slot : "mat" + std::to_string(s.material);
    o += "o " + m.name + "_sec" + std::to_string(si) + "\nusemtl " + mat + "\n";
    for (uint32_t t = 0; t < s.num_tris; ++t) { size_t k = static_cast<size_t>(s.base_index) + t * 3; if (k + 2 >= L.indices.size()) break;
      uint32_t a = L.indices[k] + 1, c = L.indices[k + 1] + 1, d = L.indices[k + 2] + 1; std::snprintf(b, sizeof b, "f %u/%u/%u %u/%u/%u %u/%u/%u\n", a, a, a, c, c, c, d, d, d); o += b; }
  }
  return o;
}

}  // namespace ue
