# Asset notes (from the sample unpack.zip, 1942 files)
| Group | What | Viewer | Kept |
|---|---|---|---|
| Texture2D (38) | ETC2 RGB/RGBA/R11 decode OK; *_crunched (3) not yet; 1 missing .uexp | Textures tab, mips, normal-fix, PNG | yes |
| PaperSprite (256) | UI icons cropped from atlas textures | Textures tab | yes |
| SkeletalMesh (84) / StaticMesh (13) | meshes, bones, LODs | 3D viewer, GLB/OBJ | yes |
| MaterialInstanceConstant (67) | links mesh -> textures | model detail | yes |
| Skeleton (8), AnimSequence (5) | bones / animation (needs matching skeleton + mesh + acl_dump) | 3D viewer | yes |
| Audio: .bnk (21), .wem (2) | Wwise; .bnk wems extracted; "ADM2" entries unsupported | Audio tab (needs wem2ogg for Vorbis) | yes |
| Text: .json .txt .ini .lua .locres (85) | locres parsed, json/txt shown, lua = strings only (many encrypted) | Files tab | yes |
| BlueprintGeneratedClass 353, AnimBP 9, Widget 3, DataTable 2, Curve 12, Niagara 4, Particle 1, Montage 1 | logic/UI/effects, nothing to draw | - | moved to _unused |
| 42 packages with bad magic | encrypted headers | - | moved to _unused/encrypted |
| ODPaks .bin | download manifest | - | moved to _unused/other |
Tool: `python ue4clean.py [folder]` (report) / `--apply` (move to _unused/) / `--apply --delete`. Viewer: 🧹 button.
