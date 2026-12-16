// Unity-fork crunch decompressor (zlib license) wrapped for Unreal's "*_crunched" mips.
// UE stores one CRN blob per mip with a 75-byte header (standard CRN = 74): ONE extra byte after the height field.
// Fix = drop byte 16 and pad one zero byte after the header so every absolute offset inside the blob stays valid.
#include <cstdint>
#include <cstring>
#include "crn_decomp.h"
#include "uecore/texture.hpp"

namespace ue {

std::vector<uint8_t> unpack_crn(const uint8_t* data, size_t n, int* crn_format, int* w, int* h) {
  if (n < 80 || data[0] != 'H' || data[1] != 'x') throw Error("crunch header (Hx) not found");
  std::vector<uint8_t> d(data, data + n);
  uint16_t hsize = static_cast<uint16_t>((d[2] << 8) | d[3]);
  if (hsize == 75) { d.erase(d.begin() + 16); d.insert(d.begin() + 74, 0); }
  crnd::crn_texture_info ti; std::memset(&ti, 0, sizeof ti); ti.m_struct_size = sizeof ti;
  if (!crnd::crnd_get_texture_info(d.data(), static_cast<crn_uint32>(d.size()), &ti)) throw Error("crunch: bad header");
  if (ti.m_levels < 1) throw Error("crunch: no levels");
  crn_uint32 bpb = crnd::crnd_get_bytes_per_dxt_block(ti.m_format);
  crnd::crnd_unpack_context ctx = crnd::crnd_unpack_begin(d.data(), static_cast<crn_uint32>(d.size()));
  if (!ctx) throw Error("crunch: unpack_begin failed");
  crn_uint32 bw = (ti.m_width + 3) / 4, bh = (ti.m_height + 3) / 4, pitch = bw * bpb, sz = pitch * bh;
  std::vector<uint8_t> out(sz); void* dst[1] = {out.data()};
  bool ok = crnd::crnd_unpack_level(ctx, dst, sz, pitch, 0);
  crnd::crnd_unpack_end(ctx);
  if (!ok) throw Error("crunch: unpack_level failed");
  if (crn_format) *crn_format = static_cast<int>(ti.m_format);
  if (w) *w = static_cast<int>(ti.m_width);
  if (h) *h = static_cast<int>(ti.m_height);
  return out;
}

}  // namespace ue
