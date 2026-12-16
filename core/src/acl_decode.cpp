// Wraps the official ACL v1.2.1 decoder (MIT). Compiled with warnings off (third-party headers).
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <cstring>
#include <memory>
#include "acl/algorithm/uniformly_sampled/decoder.h"
#include "acl/core/compressed_clip.h"
#include "uecore/anim.hpp"

namespace ue {
namespace {
using namespace acl;
using namespace acl::uniformly_sampled;
struct Writer : OutputWriter {
  float* out = nullptr;
  void write_bone_rotation(uint16_t b, const Quat_32& q) { float* p = out + static_cast<size_t>(b) * 10; p[0] = quat_get_x(q); p[1] = quat_get_y(q); p[2] = quat_get_z(q); p[3] = quat_get_w(q); }
  void write_bone_translation(uint16_t b, const Vector4_32& t) { float* p = out + static_cast<size_t>(b) * 10 + 4; p[0] = vector_get_x(t); p[1] = vector_get_y(t); p[2] = vector_get_z(t); }
  void write_bone_scale(uint16_t b, const Vector4_32& s) { float* p = out + static_cast<size_t>(b) * 10 + 7; p[0] = vector_get_x(s); p[1] = vector_get_y(s); p[2] = vector_get_z(s); }
};
struct FreeDel { void operator()(void* p) const { std::free(p); } };
}  // namespace

DecodedClip acl_decode(const uint8_t* blob, size_t n) {
  if (n < 64) throw Error("ACL clip too small");
  uint32_t hdr_size; std::memcpy(&hdr_size, blob, 4);
  if (hdr_size != n) throw Error("ACL size field " + std::to_string(hdr_size) + " != blob size " + std::to_string(n));
  void* mem = nullptr; if (posix_memalign(&mem, 16, (n + 15) & ~static_cast<size_t>(15)) != 0) throw Error("out of memory");
  std::unique_ptr<void, FreeDel> buf(mem); std::memcpy(mem, blob, n);
  const CompressedClip* clip = static_cast<const CompressedClip*>(mem);
  ErrorResult r = clip->is_valid(true);                                    // checks tag, version, size and the data hash
  if (r.any()) throw Error(std::string("invalid ACL clip: ") + r.c_str());
  const ClipHeader& H = get_clip_header(*clip);
  DecodedClip out; out.num_bones = H.num_bones; out.num_samples = H.num_samples; out.rate = H.sample_rate;
  if (out.num_bones == 0 || out.num_samples == 0 || out.num_samples > 200000 || static_cast<uint64_t>(out.num_bones) * out.num_samples * 10 > 80000000ull) throw Error("ACL clip dimensions out of range");
  DecompressionContext<DefaultDecompressionSettings> ctx; ctx.initialize(*clip);
  out.data.resize(static_cast<size_t>(out.num_bones) * out.num_samples * 10);
  std::vector<float> pose(static_cast<size_t>(out.num_bones) * 10); Writer w; w.out = pose.data();
  for (uint32_t i = 0; i < out.num_samples; ++i) {
    ctx.seek(out.num_samples > 1 ? static_cast<float>(i) / out.rate : 0.f, SampleRoundingPolicy::None); ctx.decompress_pose(w);
    std::memcpy(&out.data[static_cast<size_t>(i) * pose.size()], pose.data(), pose.size() * sizeof(float));
  }
  return out;
}

}  // namespace ue
