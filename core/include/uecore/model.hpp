// model.hpp - materials, asset resolution, textured GLB, and the "what can be shown / what is missing" logic (the viewer contract).
#pragma once
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "uecore/anim.hpp"
#include "uecore/catalog.hpp"
#include "uecore/mesh.hpp"
#include "uecore/texture.hpp"

namespace ue {

struct ObjRef { std::string name, cls, package; };
struct Material {                                         // MaterialInstanceConstant parameters (port of ue4mat.parse_material)
  std::string name; std::optional<ObjRef> parent;
  std::vector<std::pair<std::string, std::optional<ObjRef>>> textures;   // param name -> Texture2D (insertion order, later duplicates replace)
  std::vector<std::pair<std::string, double>> scalars; std::vector<std::pair<std::string, std::array<double, 4>>> vectors;
};
Material parse_material(const Package& pk, const Export& e);

// Maps /Game/... package paths and bare names to files on disk (deterministic: first path in sorted order wins for duplicate names).
class AssetIndex {
 public:
  explicit AssetIndex(const std::vector<std::string>& roots);
  std::string locate(const std::string& package_path, const std::string& name) const;   // "" if not found
  const std::vector<std::string>& roots() const { return roots_; }
 private:
  std::vector<std::string> roots_; std::map<std::string, std::string> by_name_;
};

struct MatSlotRef { std::string slot, material, package; };               // package = "" if unknown
std::vector<MatSlotRef> skeletal_slots(const Package& pk, const SkeletalMesh& m);
std::vector<MatSlotRef> static_slots(const Package& pk);

struct MaterialSpec { std::string name; Json info = Json::object(); std::map<std::string, Image> images; };   // images: base | normal | rma
std::vector<MaterialSpec> material_defs(const std::vector<MatSlotRef>& slots, const AssetIndex& idx, std::vector<std::string>* log = nullptr);
void inject_materials(std::vector<uint8_t>& glb, const std::vector<MaterialSpec>& defs, bool fix_normal_z = true);

struct ModelResult { std::vector<uint8_t> glb; Json info; };
// mesh package -> textured GLB (port of ue4model.convert). Throws ue::Error.
ModelResult convert_model(const Package& mesh_pk, const AssetIndex& idx, int lod, bool skin, bool fix_normal_z = true);

// ---- Library: scan + indexes + the per-asset contract used by the UI ----
class Library {
 public:
  explicit Library(std::vector<std::string> roots);
  const ScanResult& scan() const { return scan_; }
  const AssetIndex& index() const { return idx_; }
  const Asset* find(const std::string& name, const std::string& cls = "") const;
  const Asset* by_id(const std::string& id) const;
  // What the viewer shows for a Texture2D / PaperSprite: best available mip (mip0 unless its data is missing) + automatic normal-map Z rebuild (nz: "a" auto, "1", "0").
  Image texture_image(const Asset& a, int mip = 0, const std::string& nz = "a", Json* meta = nullptr) const;
  std::vector<uint8_t> thumbnail_png(const Asset& a, int max_dim) const;   // PNG, longest side <= max_dim
  std::string skeleton_name(const Asset& a) const;                         // Skeleton referenced by a mesh / animation ("" if none)
  Json model_info(const Asset& a) const;                                   // materials, missing list, bones, LODs, compatible animations
  Json skeleton_info(const Asset& a) const;                                // bones (+retarget mode), bind-pose points (glTF space), sockets, slot groups, users
  Json anim_info(const Asset& a) const;                                    // frames, length, tracks, ACL header, skeleton, compatible meshes
  // Animated GLB (textured if asked). Needs the Skeleton asset in the folders (allow_fallback = tests only).
  std::vector<uint8_t> animated_glb(const Asset& anim, const Asset& mesh, int lod, bool textured, bool allow_fallback, Json* stats = nullptr) const;
  Json views(const Asset& a) const;                                        // {name, cat, complete, views[{id,label,available,partial,needs[]}], missing[]}
 private:
  std::vector<std::string> roots_; ScanResult scan_; AssetIndex idx_;
  std::map<std::string, const Asset*> tex_by_name_, tex_by_path_, skel_by_name_, by_id_;
  mutable std::map<std::string, std::string> skel_cache_;
};

}  // namespace ue
