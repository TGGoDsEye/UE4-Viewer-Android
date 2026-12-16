#include "uecore/texture.hpp"
#include <cmath>
#include <fstream>
#include <map>
#include <sys/stat.h>
#include "uecore/util.hpp"
extern "C++" {
#include "astc.h"
#include "atc.h"
#include "bcn.h"
#include "etc.h"
#include "pvrtc.h"
}

namespace ue {
namespace {

struct Fmt { int bw, bh, bpb; const char* kind; };
const std::map<std::string, Fmt>& formats() {
  static const std::map<std::string, Fmt> m = [] {
    std::map<std::string, Fmt> f = {
      {"PF_DXT1", {4,4,8,"bc1"}}, {"PF_DXT3", {4,4,16,"bc2"}}, {"PF_DXT5", {4,4,16,"bc3"}}, {"PF_BC4", {4,4,8,"bc4"}}, {"PF_BC5", {4,4,16,"bc5"}},
      {"PF_BC6H", {4,4,16,"bc6"}}, {"PF_BC7", {4,4,16,"bc7"}}, {"PF_ETC1", {4,4,8,"etc1"}}, {"PF_ETC2_RGB", {4,4,8,"etc2"}}, {"PF_ETC2_RGBA", {4,4,16,"etc2a8"}},
      {"PF_ETC2_R11", {4,4,8,"eacr"}}, {"PF_ETC2_RG11", {4,4,16,"eacrg"}}, {"PF_PVRTC2", {8,4,8,"pvr2"}}, {"PF_PVRTC4", {4,4,8,"pvr4"}},
      {"PF_ATC_RGB", {4,4,8,"atc4"}}, {"PF_ATC_RGBA_E", {4,4,16,"atc8"}}, {"PF_ATC_RGBA_I", {4,4,16,"atc8"}},
      {"PF_B8G8R8A8", {1,1,4,"bgra"}}, {"PF_R8G8B8A8", {1,1,4,"rgba"}}, {"PF_A8R8G8B8", {1,1,4,"argb"}},
      {"PF_G8", {1,1,1,"g8"}}, {"PF_A8", {1,1,1,"a8"}}, {"PF_G16", {1,1,2,"g16"}}, {"PF_FloatRGBA", {1,1,8,"rgba16f"}}, {"PF_R16F", {1,1,2,"r16f"}}};
    for (int n : {4, 5, 6, 8, 10, 12}) f["PF_ASTC_" + std::to_string(n) + "x" + std::to_string(n)] = {n, n, 16, "astc"};
    return f;
  }();
  return m;
}

int64_t cdiv(int64_t a, int64_t b) { return (a + b - 1) / b; }
size_t mip_bytes(const Fmt& f, int w, int h) {
  std::string k = f.kind;
  if (k == "pvr2" || k == "pvr4") { int bw = k == "pvr2" ? 8 : 4; return static_cast<size_t>(std::max<int64_t>(2, cdiv(w, bw)) * std::max<int64_t>(2, cdiv(h, 4)) * 8); }
  return static_cast<size_t>(cdiv(w, f.bw) * cdiv(h, f.bh) * f.bpb);
}

bool file_size(const std::string& p, int64_t* sz) { struct stat st; if (stat(p.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return false; *sz = st.st_size; return true; }
bool read_at(const std::string& p, int64_t off, int64_t n, std::vector<uint8_t>* out) {
  std::ifstream f(p, std::ios::binary); if (!f) return false;
  out->resize(static_cast<size_t>(n)); f.seekg(off); return n == 0 || static_cast<bool>(f.read(reinterpret_cast<char*>(out->data()), n));
}

// Offsets of non-inline bulk data are relative to the summary's BulkDataStartOffset unless BULKDATA_NoOffsetFixUp (0x10000) is set.
void external_bulk(const Package& pk, Mip& m) {
  int64_t n = m.disk, fix = pk.bulk_start;
  int64_t cands[2]; int nc = 0;
  if (m.flags & 0x10000) cands[nc++] = m.off; else { cands[nc++] = m.off + fix; cands[nc++] = m.off; }
  if (m.where == "unused") return;
  if (m.where == "ubulk" || m.where == "uptnl") {
    const std::string& path = m.where == "ubulk" ? pk.ubulk_path : pk.uptnl_path; int64_t sz;
    std::string base = path.substr(path.find_last_of("/\\") == std::string::npos ? 0 : path.find_last_of("/\\") + 1);
    if (!file_size(path, &sz)) { m.err = "missing " + base + " (copy it next to the .uasset)"; return; }
    for (int i = 0; i < nc; ++i) if (cands[i] >= 0 && cands[i] + n <= sz && read_at(path, cands[i], n, &m.data)) { m.has_data = true; return; }
    m.err = base + " too small / bad offset (off=" + std::to_string(m.off) + " need=" + std::to_string(n) + " have=" + std::to_string(sz) + ")"; return;
  }
  if (m.where == "end") {
    for (int i = 0; i < nc; ++i) if (cands[i] >= 0 && static_cast<uint64_t>(cands[i] + n) <= pk.buf.size()) { m.data.assign(pk.buf.begin() + cands[i], pk.buf.begin() + cands[i] + n); m.has_data = true; return; }
    m.err = "payload offset outside package";
  }
}

struct Plat { std::string fmt; int sx, sy, slices, first; std::vector<Mip> mips; };

// parse the platform-data block that starts at the first pixel-format FName (4 layout variants: 32/64-bit skip offset x optional per-mip size)
size_t try_layout(const Package& pk, size_t r0, bool skip64, bool sizez, std::vector<Plat>* plats) {
  Reader r = pk.reader(r0);
  while (r.pos() < r.size()) {
    std::string key = pk.fname(r);
    if (key == "None") return r.pos();
    int64_t skip = skip64 ? r.i64() : r.i32();
    int32_t sx = r.i32(), sy = r.i32(), slices = r.i32(); std::string fmt = r.fstr(); int32_t first = r.i32(), nm = r.i32();
    if (!(sx > 0 && sx < 65536 && sy > 0 && sy < 65536 && nm > 0 && nm < 32 && fmt.rfind("PF_", 0) == 0)) throw Error("implausible platform data");
    Plat p{fmt, sx, sy, slices, first, {}};
    for (int i = 0; i < nm; ++i) {
      Mip m; m.cooked = r.i32(); m.flags = r.u32(); m.count = r.i32(); m.disk = r.i32(); m.off = r.i64();
      if (m.flags & 0x20) m.where = "unused";
      else if (m.flags & 0x100) m.where = "ubulk";
      else if (m.flags & 0x800) m.where = "uptnl";
      else if (m.flags & 0x1) m.where = "end";
      else { if (m.disk < 0) throw Error("negative mip size"); const uint8_t* d = r.raw(m.disk); m.data.assign(d, d + m.disk); m.has_data = true; }
      m.w = r.i32(); m.h = r.i32(); if (sizez) r.i32();
      if (!(m.w > 0 && m.w < 65536 && m.h > 0 && m.h < 65536)) throw Error("implausible mip dims");
      p.mips.push_back(std::move(m));
    }
    plats->push_back(std::move(p));
    if (skip && skip != static_cast<int64_t>(r.pos()) && skip > 0 && static_cast<uint64_t>(skip) < pk.buf.size()) throw Error("skip offset mismatch");
  }
  throw Error("no terminator");
}

inline void bgra_to_rgba(const std::vector<uint32_t>& px, Image& im) {
  im.rgba.resize(px.size() * 4);
  for (size_t i = 0; i < px.size(); ++i) { uint32_t v = px[i]; im.rgba[4*i] = (v >> 16) & 255; im.rgba[4*i+1] = (v >> 8) & 255; im.rgba[4*i+2] = v & 255; im.rgba[4*i+3] = v >> 24; }
}

float half_to_float(uint16_t h) {
  uint32_t s = (h >> 15) & 1, e = (h >> 10) & 31, f = h & 1023; float v;
  if (e == 0) v = std::ldexp(static_cast<float>(f), -24); else if (e == 31) v = f ? NAN : INFINITY; else v = std::ldexp(static_cast<float>(f + 1024), static_cast<int>(e) - 25);
  return s ? -v : v;
}
inline uint8_t c8(float x) { if (x != x) return 0; double v = std::max(-1e6, std::min(1e6, static_cast<double>(x))); long l = static_cast<long>(v * 255 + .5); return static_cast<uint8_t>(std::max(0L, std::min(255L, l))); }

void check(int rc, const char* what) { (void)rc; (void)what; }   // decoders return 1 on success; they never read outside the padded input

}  // namespace

Texture parse_texture(const Package& pk, const Export& e) {
  size_t start, end; pk.export_range(e, &start, &end);
  Reader r = pk.reader(start);
  Texture t; t.name = e.name;
  PropResult pr = read_props(pk, r, end); t.props = std::move(pr.props); t.props_end = pr.end;
  if (r.i32()) r.raw(16);                                   // object guid
  r.u8(); r.u8(); r.u8(); r.u8();                            // strip flags
  if (!r.i32()) throw Error("texture is not cooked (editor source data)");
  size_t p0 = r.pos(); std::vector<Plat> plats; std::string errs;
  const bool variants[4][2] = {{false, false}, {true, false}, {false, true}, {true, true}}; bool ok = false;
  for (auto& v : variants) {
    plats.clear();
    try { try_layout(pk, p0, v[0], v[1], &plats); ok = true; break; } catch (const Error& ex) { if (errs.size() < 200) errs += std::string(errs.empty() ? "" : "; ") + ex.what(); }
  }
  if (!ok) throw Error("platform data layout not recognised: " + errs);
  Plat& pd = plats.at(0);
  t.fmt = pd.fmt; t.sx = pd.sx; t.sy = pd.sy; t.slices = pd.slices; t.first_mip = pd.first; t.mips = std::move(pd.mips);
  for (auto& m : t.mips) if (!m.has_data) external_bulk(pk, m);
  return t;
}

bool is_normal_map(const Texture& t) {
  std::string cs; if (t.props.contains("CompressionSettings") && t.props["CompressionSettings"].is_string()) cs = lower(t.props["CompressionSettings"].get<std::string>());
  return cs.find("normal") != std::string::npos || ends_with_any(t.name, {"_n", "_normal", "_nrm", "_nm"});
}

int best_mip(const Texture& t, int wanted) {
  if (wanted >= 0 && wanted < static_cast<int>(t.mips.size()) && t.mips[wanted].has_data) return wanted;
  for (size_t i = 0; i < t.mips.size(); ++i) if (t.mips[i].has_data) return static_cast<int>(i);
  return -1;
}

void fix_normal(Image& im) {
  for (size_t i = 0; i + 3 < im.rgba.size(); i += 4) {
    double nx = im.rgba[i] / 127.5 - 1, ny = im.rgba[i + 1] / 127.5 - 1, nz = std::sqrt(std::max(0.0, 1 - nx * nx - ny * ny));
    im.rgba[i + 2] = static_cast<uint8_t>(static_cast<int>((nz * .5 + .5) * 255 + .5)); im.rgba[i + 3] = 255;
  }
}

Image decode_mip(const std::string& fmt, const uint8_t* data, size_t n, int w, int h) {
  if (w <= 0 || h <= 0 || static_cast<int64_t>(w) * h > (1 << 26)) throw Error("bad texture size (max 64 Mpx)");
  Image im; im.w = w; im.h = h; std::vector<uint32_t> px(static_cast<size_t>(w) * h);
  std::string kind; std::vector<uint8_t> in; const uint8_t* src = data; size_t sn = n; int bw = 4, bh = 4;
  auto fit = [&](size_t need) { in.assign(data, data + std::min(n, need)); in.resize(need, 0); src = in.data(); sn = need; };   // pad / truncate to the exact block size
  static const size_t kNone = 0; (void)kNone;
  std::vector<uint8_t> raw;
  if (fmt.size() > 9 && fmt.compare(fmt.size() - 9, 9, "_crunched") == 0) {
    int cf = 0; raw = unpack_crn(data, n, &cf, nullptr, nullptr);
    kind = cf == 10 ? "etc1" : cf == 11 ? "etc2" : cf == 12 ? "etc2a8" : "";
    if (kind.empty()) throw Error("crunch format " + std::to_string(cf) + " not supported");
    size_t need = static_cast<size_t>(cdiv(w, 4) * cdiv(h, 4) * (kind == "etc2a8" ? 16 : 8)); raw.resize(need, 0); src = raw.data(); sn = need;
  } else {
    auto it = formats().find(fmt); if (it == formats().end()) throw Error("unsupported pixel format " + fmt);
    kind = it->second.kind; bw = it->second.bw; bh = it->second.bh; fit(mip_bytes(it->second, w, h));
  }
  const long W = w, H = h; uint32_t* o = px.data();
  if (kind == "bc1") decode_bc1(src, W, H, o);
  else if (kind == "bc2") {                               // DXT3: colour via BC1, explicit 4-bit alpha from the first 8 bytes
    size_t nb = static_cast<size_t>(cdiv(w, 4) * cdiv(h, 4)); std::vector<uint8_t> col(nb * 8);
    for (size_t i = 0; i < nb; ++i) std::memcpy(&col[i * 8], src + i * 16 + 8, 8);
    decode_bc1(col.data(), W, H, o); size_t bx = static_cast<size_t>(cdiv(w, 4));
    for (size_t i = 0; i < nb; ++i) { size_t bxi = i % bx, byi = i / bx; const uint8_t* a = src + i * 16;
      for (int py = 0; py < 4; ++py) for (int pxx = 0; pxx < 4; ++pxx) { size_t x = bxi * 4 + pxx, y = byi * 4 + py; if (x >= static_cast<size_t>(w) || y >= static_cast<size_t>(h)) continue;
        uint32_t nib = (a[py * 2 + pxx / 2] >> (4 * (pxx & 1))) & 15; uint32_t& v = o[y * w + x]; v = (v & 0x00FFFFFFu) | (nib * 17u << 24); } }
  }
  else if (kind == "bc3") decode_bc3(src, W, H, o);
  else if (kind == "bc4") decode_bc4(src, w, h, o);
  else if (kind == "bc5") decode_bc5(src, w, h, o);
  else if (kind == "bc6") decode_bc6(src, w, h, o);
  else if (kind == "bc7") decode_bc7(src, w, h, o);
  else if (kind == "etc1") decode_etc1(src, W, H, o);
  else if (kind == "etc2") decode_etc2(src, W, H, o);
  else if (kind == "etc2a8") decode_etc2a8(src, W, H, o);
  else if (kind == "eacr" || kind == "eacrg") {            // 1 / 2 channel EAC: R (and G) channels of the decoder output
    if (kind == "eacr") decode_eacr(src, W, H, o); else decode_eacrg(src, W, H, o);
    for (auto& v : px) { uint32_t r = (v >> 16) & 255, g = (v >> 8) & 255;
      v = kind == "eacr" ? ((255u << 24) | (r << 16) | (r << 8) | r) : ((255u << 24) | (r << 16) | (g << 8)); }
  }
  else if (kind == "astc") decode_astc(src, W, H, bw, bh, o);
  else if (kind == "pvr2") decode_pvrtc(src, W, H, o, 1);
  else if (kind == "pvr4") decode_pvrtc(src, W, H, o, 0);
  else if (kind == "atc4") decode_atc_rgb4(src, w, h, o);
  else if (kind == "atc8") decode_atc_rgba8(src, w, h, o);
  else {                                                    // uncompressed
    im.rgba.resize(static_cast<size_t>(w) * h * 4); size_t N = static_cast<size_t>(w) * h;
    for (size_t i = 0; i < N; ++i) {
      uint8_t* q = &im.rgba[i * 4];
      if (kind == "bgra") { q[0] = src[i*4+2]; q[1] = src[i*4+1]; q[2] = src[i*4]; q[3] = src[i*4+3]; }
      else if (kind == "rgba") { std::memcpy(q, src + i * 4, 4); }
      else if (kind == "argb") { q[0] = src[i*4+1]; q[1] = src[i*4+2]; q[2] = src[i*4+3]; q[3] = src[i*4]; }
      else if (kind == "g8") { q[0] = q[1] = q[2] = src[i]; q[3] = 255; }
      else if (kind == "a8") { q[0] = q[1] = q[2] = 255; q[3] = src[i]; }
      else if (kind == "g16") { uint8_t g = src[i * 2 + 1]; q[0] = q[1] = q[2] = g; q[3] = 255; }
      else if (kind == "rgba16f") { for (int c = 0; c < 4; ++c) { uint16_t hv; std::memcpy(&hv, src + (i * 4 + c) * 2, 2); q[c] = c8(half_to_float(hv)); } }
      else if (kind == "r16f") { uint16_t hv; std::memcpy(&hv, src + i * 2, 2); uint8_t g = c8(half_to_float(hv)); q[0] = q[1] = q[2] = g; q[3] = 255; }
      else throw Error("no decoder for " + kind);
    }
    (void)sn; return im;
  }
  (void)sn; check(0, "");
  bgra_to_rgba(px, im);
  return im;
}

}  // namespace ue
