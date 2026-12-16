#include "uecore/texture.hpp"
#include <algorithm>
#include <cstdio>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb/stb_image_write.h"

namespace ue {
Image resize_box(const Image& im, int nw, int nh) {
  if (nw <= 0 || nh <= 0 || im.w <= 0 || im.h <= 0 || static_cast<int64_t>(nw) * nh > (1 << 26)) throw Error("resize_box: bad size");
  Image o; o.w = nw; o.h = nh; o.rgba.resize(static_cast<size_t>(nw) * nh * 4);
  for (int y = 0; y < nh; ++y) {
    int y0 = static_cast<int>(static_cast<int64_t>(y) * im.h / nh), y1 = std::max(y0 + 1, static_cast<int>(static_cast<int64_t>(y + 1) * im.h / nh));
    for (int x = 0; x < nw; ++x) {
      int x0 = static_cast<int>(static_cast<int64_t>(x) * im.w / nw), x1 = std::max(x0 + 1, static_cast<int>(static_cast<int64_t>(x + 1) * im.w / nw));
      uint64_t acc[4] = {0, 0, 0, 0}; uint64_t cnt = 0;
      for (int yy = y0; yy < y1 && yy < im.h; ++yy) for (int xx = x0; xx < x1 && xx < im.w; ++xx) { const uint8_t* p = &im.rgba[(static_cast<size_t>(yy) * im.w + xx) * 4]; for (int c = 0; c < 4; ++c) acc[c] += p[c]; ++cnt; }
      for (int c = 0; c < 4; ++c) o.rgba[(static_cast<size_t>(y) * nw + x) * 4 + c] = static_cast<uint8_t>(cnt ? (acc[c] + cnt / 2) / cnt : 0);
    }
  }
  return o;
}
static void sink(void* ctx, void* data, int size) { auto* v = static_cast<std::vector<uint8_t>*>(ctx); v->insert(v->end(), static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size); }
std::vector<uint8_t> encode_png(const Image& im, int channels) {
  std::vector<uint8_t> out;
  if (im.w <= 0 || im.h <= 0 || im.rgba.size() < static_cast<size_t>(im.w) * im.h * 4 || (channels != 3 && channels != 4)) throw Error("encode_png: bad image");
  if (channels == 4) { if (!stbi_write_png_to_func(sink, &out, im.w, im.h, 4, im.rgba.data(), im.w * 4)) throw Error("png encode failed"); return out; }
  std::vector<uint8_t> rgb(static_cast<size_t>(im.w) * im.h * 3);
  for (size_t i = 0, n = static_cast<size_t>(im.w) * im.h; i < n; ++i) { rgb[3*i] = im.rgba[4*i]; rgb[3*i+1] = im.rgba[4*i+1]; rgb[3*i+2] = im.rgba[4*i+2]; }
  if (!stbi_write_png_to_func(sink, &out, im.w, im.h, 3, rgb.data(), im.w * 3)) throw Error("png encode failed");
  return out;
}
bool write_png(const std::string& path, const Image& im) {
  std::vector<uint8_t> b = encode_png(im); FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return false;
  bool ok = std::fwrite(b.data(), 1, b.size(), f) == b.size(); std::fclose(f); return ok;
}
}  // namespace ue
