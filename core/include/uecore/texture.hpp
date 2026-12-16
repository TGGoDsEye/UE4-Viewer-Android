// texture.hpp - Texture2D parsing (4 verified platform-data layouts), external bulk (.ubulk/.uptnl), decoders, crunch, PNG.
#pragma once
#include <string>
#include <vector>
#include "uecore/props.hpp"

namespace ue {

struct Image { int w = 0, h = 0; std::vector<uint8_t> rgba; };           // 8-bit RGBA, row-major, top-left origin

struct Mip {
  int32_t cooked = 0; uint32_t flags = 0; int32_t count = 0, disk = 0; int64_t off = 0; int32_t w = 0, h = 0;
  std::string where = "inline";                 // inline | ubulk | uptnl | end | unused
  std::vector<uint8_t> data; bool has_data = false; std::string err;
};

struct Texture {
  std::string name, fmt; Json props; size_t props_end = 0;
  int sx = 0, sy = 0, slices = 0, first_mip = 0; std::vector<Mip> mips;
};

Texture parse_texture(const Package& pk, const Export& e);               // throws ue::Error
bool is_normal_map(const Texture& t);                                    // CompressionSettings contains "normal" or *_N/_Normal/_Nrm/_Nm name
Image decode_mip(const std::string& fmt, const uint8_t* data, size_t n, int w, int h);   // throws on unsupported format
void fix_normal(Image& im);                                              // rebuild Z into B for XY-only normal maps (alpha = 255)
int best_mip(const Texture& t, int wanted);                              // wanted if it has data else first mip with data, -1 if none
std::vector<uint8_t> unpack_crn(const uint8_t* data, size_t n, int* crn_format, int* w, int* h);   // UE crunch blob -> ETC blocks (level 0)

Image resize_box(const Image& im, int new_w, int new_h);                  // area-average downscale (thumbnails); upscaling = nearest
std::vector<uint8_t> encode_png(const Image& im, int channels = 4);   // channels 3 = drop alpha (RGB PNG), 4 = RGBA
bool write_png(const std::string& path, const Image& im);

}  // namespace ue
