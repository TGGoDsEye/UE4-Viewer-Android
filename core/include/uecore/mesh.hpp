// mesh.hpp - SkeletalMesh / StaticMesh parsing (UE4.2x cooked layout, verified on 97 meshes) and GLB / OBJ export.
// Coordinates: UE (X fwd, Y right, Z up, cm, left-handed) -> glTF (X right, Y up, Z toward viewer, m): (x,z,y)*0.01.
#pragma once
#include <array>
#include <string>
#include <vector>
#include "uecore/props.hpp"

namespace ue {

struct MatSlot { std::string ref, slot; };
struct Bone { std::string name; int32_t parent = -1; };
struct BoneTransform { float q[4], t[3], s[3]; };            // local pose: quat xyzw, translation, scale

struct SkSection {
  uint16_t material = 0; uint32_t base_index = 0, num_tris = 0; std::vector<uint16_t> bonemap; int32_t num_verts = 0, max_infl = 0, cloth_lod = 0;
};
struct SkLod {
  std::vector<SkSection> sections; std::vector<uint32_t> indices;
  std::vector<uint16_t> active_bones, required_bones; std::vector<int32_t> import_map;
  uint32_t size = 0, num_verts = 0; int32_t max_import = 0, num_uv = 0;
  float ext[3] = {0, 0, 0}, origin[3] = {0, 0, 0};
  bool full_uv = false; int n_uv = 0; int vstride = 0; std::vector<uint8_t> vdata;      // per vertex: tangentX(4) tangentZ(4) pos(3f) uv(half|float x2) * n_uv
  int skin_stride = 0; std::vector<uint8_t> skin;                                        // per vertex: bone[4|8] weight[4|8]  (bone = index into the SECTION's bonemap)
  bool has_colors = false; std::vector<uint8_t> colors;                                  // RGBA8
};
struct SkeletalMesh {
  std::string name; Json props; float bounds[7] = {0};
  std::vector<MatSlot> materials; std::vector<Bone> bones; std::vector<BoneTransform> pose; std::vector<SkLod> lods;
  size_t end = 0, export_end = 0;                                                        // parse end vs export end (== exact accounting)
};

struct StSection { int32_t material = 0, first_index = 0, num_tris = 0, min_v = 0, max_v = 0, collision = 0, shadow = 0; };
struct StLod {
  std::vector<StSection> sections; uint32_t num_verts = 0; std::vector<uint8_t> pos;     // 3f per vertex
  int n_uv = 0; bool full_uv = false, high_tan = false; int vstride = 0; std::vector<uint8_t> vdata;
  bool has_colors = false; std::vector<uint8_t> colors; std::vector<uint32_t> indices;
};
struct StaticMesh { std::string name; Json props; std::vector<StLod> lods; size_t end = 0, export_end = 0; };

// UE -> glTF conversion used by every exporter (position: (x,z,y)*0.01 ; rotation: quaternion conjugated by the Y/Z swap)
std::array<double, 3> ue_to_gl(double x, double y, double z);
std::array<double, 4> ue_to_gl_quat(const double q[4]);

SkeletalMesh parse_skeletal_mesh(const Package& pk, const Export& e);          // throws ue::Error
StaticMesh parse_static_mesh(const Package& pk, const Export& e);

// GLB (binary glTF 2.0). lod is clamped by the caller. Skeletal: with_skin adds joints/weights/inverse-bind matrices (needs the full bone list).
std::vector<uint8_t> skeletal_to_glb(const SkeletalMesh& m, int lod, bool with_skin);
std::vector<uint8_t> static_to_glb(const StaticMesh& m, int lod, const std::vector<std::string>& material_names);
std::string skeletal_to_obj(const SkeletalMesh& m, int lod);
std::vector<std::string> material_names(const Package& pk);                    // imported MaterialInstanceConstant / Material names in import order

}  // namespace ue
