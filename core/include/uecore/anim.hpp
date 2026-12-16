// anim.hpp - Skeleton assets, AnimSequence (ACL-compressed, verified ACL v1.2.1 "uniformly sampled") and animated GLB export.
#pragma once
#include "uecore/mesh.hpp"

namespace ue {

struct SkeletonAsset { std::vector<Bone> bones; std::vector<BoneTransform> pose; };
SkeletonAsset parse_skeleton(const Package& pk, const Export& e);          // reference skeleton: names, parents, local bind pose (UE space)

struct AclHeader {
  size_t offset = 0; uint32_t size = 0; uint16_t version = 0; uint8_t algo = 0; uint16_t num_bones = 0, num_segments = 0;
  uint8_t rot_fmt = 0, trans_fmt = 0, scale_fmt = 0; uint32_t num_samples = 0; float sample_rate = 0;
};
struct AnimClip {
  std::string name; Json props; std::vector<int32_t> track_table;           // track -> skeleton bone index (BoneTreeIndex)
  AclHeader hdr; std::vector<uint8_t> blob;                                  // the compressed ACL clip
};
AnimClip parse_anim(const Package& pk, const Export& e);                   // throws ue::Error when there is no ACL clip

struct DecodedClip { uint16_t num_bones = 0; uint32_t num_samples = 0; float rate = 0; std::vector<float> data; };   // per sample, per bone: quat xyzw, pos xyz, scale xyz (UE space, cm)
DecodedClip acl_decode(const uint8_t* blob, size_t n);                     // official ACL decoder, hash-validated; throws ue::Error

// Skinned mesh + glTF animation. Tracks are matched to mesh bones through the SKELETON bone names (track -> BoneTreeIndex -> name).
// skeleton_bones == nullptr = fallback (skeleton order assumed == mesh order; only for tests / diagnostics - wrong for most real meshes).
std::vector<uint8_t> animated_to_glb(const SkeletalMesh& m, int lod, const std::vector<Bone>* skeleton_bones, const AnimClip& clip, Json* stats = nullptr);

}  // namespace ue
