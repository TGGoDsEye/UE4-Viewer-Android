# uecore - the ONE parser (C++17) behind the app
Verified against the Python reference (`ue4tools/`) on the real sample (898 packages): `tests/run_golden.py` = 800+ checks, all bit-exact.

| Module | Files | Status |
|---|---|---|
| Reader (bounds-checked, never UB) | reader.hpp/.cpp | done |
| Package: .uasset+.uexp as one buffer, names/imports/exports, range-validated | package.hpp/.cpp | done |
| Generic tagged-property reader with byte accounting (all UE4 property types) | props.hpp/.cpp | done - same classes/props/issue counts/native sizes as ue4audit.py |
| Catalog: scan, smart filter (classify/clean), fingerprint | catalog.hpp/.cpp | done - counts identical |
| Texture2D: 4 platform-data layouts, .ubulk/.uptnl, ETC1/2, EAC R11/RG11, BC1-7, ASTC, PVRTC, ATC, raw, half-float, crunch (CRN) | texture.hpp/.cpp, crn.cpp | done - all 294 textures + sprites bit-identical |
| PNG writer | png.cpp | done |
| SkeletalMesh + StaticMesh parsing (LODs, sections, bones, pose, UV, colours, skin weights) | mesh.hpp/.cpp | done - 97/97 meshes parse, byte accounting identical (4 B / 114 B constant tails) |
| GLB writer (skin, inverse-bind, normals, UV, colours, materials) + OBJ | glb.cpp | done - 97/97 GLB files identical to the Python reference (BIN chunk bit-exact, JSON canonical) |
| Materials (MaterialInstanceConstant params), /Game path + name resolver, textured GLB (base / normal / RMA repack, embedded PNG), model info + MISSING lists, the `views` contract | model.hpp/.cpp (class Library) | done - 97/97 textured GLBs, 97 model infos and views of all 512 assets identical to the reference |
| Skeleton asset (bones, retarget modes, sockets, slot groups, bind-pose points), AnimSequence (track table, ACL clip), ACL v1.2.1 decoder (official lib, hash-validated), animated GLB (track -> bone-name mapping through the Skeleton asset) | anim.hpp, anim.cpp, acl_decode.cpp, Library::skeleton_info/anim_info/animated_glb | done - ACL decode bit-exact (5/5), 9 skeleton infos, 5 anim infos, 40 animated GLBs identical |
| Dates & times finder (text dates ASCII/UTF-16, typed DateTime/Timespan properties, file times, deep numeric epochs) | datetime.hpp/.cpp (+ typed hook in props) | done - 2053 patterns (2000 random differential strings), 13 tick values, every file of the folder, deep scan on 20 files identical to uetimes.py |
| Text view: .txt/.json/.ini, .lua strings, .locres decode, hex fallback | text.hpp/.cpp | done - 85/85 text views identical |
| Audio (bnk/wem) | skipped on request | - |
| JNI + Kotlin app + Filament viewer + video export | next | - |
| JNI bridge + Kotlin/Compose app + Filament | next | after the core is complete |

## Build + test (desktop / CI)
    pip install cmake ninja      # or any cmake >= 3.18
    cmake -S . -B build -G Ninja && ninja -C build
    python tests/run_golden.py build/uecore_cli <unpack folder> <app_blueprint/golden>
    python tests/glb_compare.py build/uecore_cli <unpack folder> <app_blueprint/golden>     # meshes -> GLB bit-exact (needs golden/glb_golden.json)
    python tests/model_compare.py build/uecore_cli <unpack folder> <app_blueprint/golden>   # textured GLB + material/missing info + views contract
    python tests/anim_compare.py build/uecore_cli <unpack folder> <app_blueprint/golden>   # ACL decode, skeleton/anim info, animated GLB
    python tests/times_compare.py build/uecore_cli <unpack folder> <app_blueprint/golden>  # dates/times finder + text view
    tests/run_all.sh build/uecore_cli <unpack folder> <app_blueprint/golden>               # all five
    # memory-safety run (what found 3 real bugs already):
    CXXFLAGS="-fsanitize=address,undefined -g -O1" cmake -S . -B build_asan -G Ninja && ninja -C build_asan
CLI: `uecore_cli scan|classify|audit|props|texinfo|tex|texall|meshinfo|glball|glb <folder|file> [name] [--png out] [--mip n] [--nz a|0|1] [--out f.glb] [--lod n] [--no-skin] [--obj]`
Android: the same CMakeLists is used from `app/build.gradle` (externalNativeBuild) - no code change needed, only std::filesystem (API 26+ ok).

## Bugs found by the tooling (all fixed)
1. Third-party crunch decoder wrote up to 3 bytes past its buffer (ETC2 alpha selectors) - patched, see third_party/crn/README.txt
2. FName number INT_MIN overflow; export offset+size signed overflow; huge table counts -> out-of-memory; negative property size -> endless loop. All now throw ue::Error instead.
3. Fuzz test (`tests/fuzz.py`): truncated / byte-flipped / poisoned copies of the whole sample, 4 rounds x (audit, texall, scan, classify) under ASan+UBSan: 0 findings.

4. Numerical note: the GLB inverse-bind matrices use CPython 3.12's compensated float sum (struct PySum in glb.cpp) so the output equals the reference bit for bit; plain summation differs only in the last float32 bit of ~1e-16 noise values.
5. Robustness rule (found while porting M5): an unreadable material/texture (encrypted, zstd, missing .ubulk) never fails the model - that slot is simply left untextured and listed in `missing`. The Python reference had the opposite behaviour for unreadable material packages and was fixed to match (ue4model.py).
6. nlohmann ordered_json invalidates references on insert - never keep a `Json&` across an insertion into the same object (caused a crash in inject_materials, fixed).
7. Animation never guesses: `Library::animated_glb` refuses to run without the Skeleton asset (measured: a mesh keeps 67 of 98 skeleton bones in another order, 29/32 meshes differ). The fallback mode exists only for tests (`allow_fallback`).
8. ACL: the wrapper checks the size field and the clip hash before decoding and caps bones x samples; ACL itself trusts a hash-valid clip, so only feed it files you accept as input.
9. `unix` is a predefined macro in gnu++ mode - never use it as an identifier (broke ticks_to_iso). The differential test (2000 random strings) also found a real bug in the Python reference scanner (unbound `note`) and a glibc quirk (strftime does not zero-pad years < 1000); both fixed in uetimes.py.
