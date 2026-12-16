# Architecture

## 1. Layers
```
UI (Compose)          Library | Viewer+Info+Missing | Export queue | Settings (theme, background, camera)
  |
Services (Kotlin)     CatalogRepo(Room) | JobQueue(coroutines+foreground service) | ThumbCache(LRU disk) | Prefs(DataStore)
  |  JNI (JSON in / JSON or file path out)
Core engine (C++)     libuecore.so  <- ONE parser for every asset type
  io/        mmap files, PackageBuffer = .uasset + .uexp (+ .ubulk/.uptnl on demand) as one virtual buffer
  package/   header, names(+hash), imports, exports, package tag, encrypted/zstd detection
  props/     generic tagged-property reader (types: Int*, Float, Bool, Byte/Enum, Name, Str, Text, Object ref, Soft*, Struct (native+tagged), Array, Set, Map)
             - every tag is size-checked and resynced, issues are reported  (== ue4props.py)
  handlers/  registry  className -> Handler { inspect(), views(), prepare(view), export(kind) }
             Texture2D, PaperSprite, SkeletalMesh, StaticMesh, MaterialInstanceConstant, Skeleton, AnimSequence, (Sound/bnk, text) - add classes without touching UI
  resolve/   name/path -> asset index, dependency graph (mesh->material->texture, anim->skeleton->mesh), MISSING report
  codec/     textures (ETC1/2, EAC R11/RG11, BCn, ASTC, PVRTC), crunch (CRN), ACL animation, zlib, optional zstd/AES/Oodle
  gltf/      GLB writer (mesh, skin, textures, animation), OBJ writer
  audio/     .bnk (BKHD/DIDX/DATA/HIRC) + .wem -> ogg/wav
  filter/    smart filter (section 4)
Renderer              Filament engine + gltfio, own orbit camera, background, bone overlay, offscreen -> MediaCodec Surface
```
Reference implementation of each C++ module = a Python file: package/props = ue4tex.Package + ue4props, Texture2D = ue4tex, meshes = ue4mesh/ue4static, materials = ue4mat, skeleton/anim = ue4anim, sprites = ue4sprite, filter = ue4clean, resolve/views/missing = webviewer.py (api_* functions), audio = webviewer.py (bnk_wems, wem_info, wem_bytes).

## 2. Engine API (JSON over JNI; Python `webviewer.api_*` shows the exact shapes)
```
ue_open(roots[])                -> starts incremental scan (fingerprint of path,size,mtime); progress events
ue_status()                     -> {scanning, done, total, counts{cat:n}, unreadable{encrypted,zstd}, missing_uexp}
ue_list({cat,q,offset,limit,show_unused}) -> {total, items[{id,name,cls,cat,rel,size,state}]}      state: ok|missing_uexp|encrypted|zstd_dict
ue_inspect(id)                  -> {info{...per class...}, properties{...ALL tagged properties...}, issues[]}
ue_views(id)                    -> {complete, missing[], views[{id,label,available,partial,needs[]}]}      <-- drives the viewer UI
ue_prepare(id, view, opts)      -> file path: .glb (3D) | .png (image) | .ogg/.wav (audio)   cached by (id,view,opts)
ue_export(id, kind, opts, out)  -> kind: texture_png|texture_tga|model_glb|model_obj|anim_glb|anim_json|audio_ogg|audio_wav|anim_frames
ue_clean({apply,delete})        -> {keep{}, unused{}, moved}
```
### View ladder (what to show when files are incomplete)  - implemented in `api_views`
| Asset | view id | needs | if something is missing |
|---|---|---|---|
| Model | mesh, wireframe | .uasset+.uexp | always |
| | bones | mesh has bones | |
| | textured | materials + textures | `partial`: textured slots render, others flat grey; names listed in `needs` |
| | animated | Skeleton asset + AnimSequence for that skeleton + ACL helper | unavailable, `needs` says which |
| Texture | image, channels R/G/B/A, mips | pixel data | mip0 in .ubulk missing -> `partial`: best smaller mip, "mip0 (.ubulk) missing" |
| Sprite | sprite | atlas texture | |
| Skeleton | bones+sockets, on mesh | - / a SkeletalMesh using it | |
| Animation | info; skeleton only; on mesh | - / skeleton asset / + matching mesh | |
| missing .uexp | info only | .uexp | nothing else possible |
UI rule: open the BEST available view automatically; show the missing list (names) in a panel under the viewer; every disabled chip shows its `needs` on tap.

## 3. Verified file facts the engine relies on (full table: ue4tools/STRUCTURE_NOTES.md)
Packages: legacy -7, FileVersionUE4 0, hashed name table, export entry 104 B, data in .uexp, tail tag 0x9E2A83C1. 42/898 headers unreadable (AES), PhysicsAsset = zstd frame with unknown dictionary 0x305a9c36.
Mesh keeps a SUBSET of skeleton bones in other order -> animation REQUIRES the Skeleton asset (never guess the order).
Textures: ETC2 RGB/RGBA/R11 and *_crunched (CRN, header 75 B = 74 + 1 extra byte after height -> strip it, pad 1 byte after header). Animation: ACL v4. Audio: bnk with RIFF wem (Wwise Vorbis) or custom "ADM2".

## 4. Smart filter
Show only: Models, Textures(+sprites), Animations, Skeletons, Audio, Text/locres. Materials are hidden (shown inside the model).
Hide into "Unused" (never delete automatically): Blueprint/AnimBP/Widget classes, data tables, curves, particles/niagara, montages, maps, orphan .uexp/.ubulk, .bin.
"Needs attention" tab: encrypted headers, zstd headers (dictionary needed), missing .uexp/.ubulk, missing skeleton/material/texture. Keep/unused rules = ue4clean.py. Clean = move to `_unused/<group>/` (reversible).

## 5. Viewer screen
- Resizable 3D pane (drag handle; presets S/M/L/full), info panel directly under it, missing-files panel under that, view chips on top of the pane.
- Info panel per type: Model: class, LOD verts/tris, bones, sockets, material slots, bounds | Texture: WxH, format, mips (which exist), sRGB, LOD group, size on disk | Animation: frames, fps, length, tracks, skeleton | Skeleton: bones, sockets, slot groups | Audio: codec, rate, channels, duration.
- Camera: orbit/pan/zoom; settings: rotate sensitivity, pan sensitivity, zoom speed (pinch + buttons +/-), invert axes, auto-rotate, reset, fit-to-view.
- Background: solid colour, vertical gradient, checkerboard, light/dark studio, custom colour picker. Theme: dark / light / system (separate from background). Toggles: grid, wireframe overlay, bones overlay, axes, stats.
- Animation: play/pause/loop, speed 0.25-2x, scrub bar, frame counter.

## 6. Export
| Kind | Options | Notes |
|---|---|---|
| Texture | PNG (default) / TGA; mip = Best (mip0) or pick; channel RGBA/R/G/B/A; flip Y; fix normal Z; trim sprite | "HD" = mip0 full size (needs .ubulk) |
| Model | GLB (textured, skinned) / OBJ+MTL+PNGs; LOD; scale; Y-up/Z-up; include skeleton | PSK/PSA later |
| Animation | MP4 H.264/H.265: 720p/1080p/1440p/2160p/custom, 24/30/60 fps, bitrate, loops, camera (current / turntable / front), background, grid/bones overlay; also GLB with animation, anim.json, PNG frames | render loop steps time deterministically (not realtime): t = frame/fps -> animator.applyAnimation(t) -> draw -> encoder input Surface -> muxer |
| Audio | OGG or WAV; for a .bnk: one / all (folder) | |
| Batch | multi-select + queue, progress notification, cancel, skip existing | foreground service |
Save locations via Storage Access Framework (user picks folder) or MediaStore (Pictures/Movies/Music/UEViewer).

## 7. Performance rules ("smooth")
mmap + lazy parsing (never parse a mesh to list it); catalog in SQLite; thumbnails generated on demand off the main thread, 128 px disk-cached; decode lowest sufficient mip for thumbnails; one decode worker pool (cores-1); cancel stale requests when the user scrolls/switches; models cached as GLB keyed by (id, LOD, fingerprint).
