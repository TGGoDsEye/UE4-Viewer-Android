# ue4tools - BGMI / UE4.18 cooked-asset toolkit  (NO command line arguments needed)

## Quick start (Termux)
    pkg install python python-pillow clang git          # once
    pip install texture2ddecoder                         # once
    cd to the folder where these scripts are, copy your unpacked folder or its .zip next to them (or into Downloads)
    python ue4auto.py                                    # that's all

First run creates settings.json. Every tool also works alone with no arguments (python ue4tex.py, ue4mesh.py, ...).
Passing a path still works (python ue4tex.py <file/folder>) for single jobs.

## What each tool is made with
| tool | purpose | made with |
|---|---|---|
| ue4cfg.py    | settings.json, auto-detect folders/zips, auto-install packages, auto-build acl_dump | Python stdlib (json, zipfile, subprocess, shutil) |
| ue4tex.py    | Texture2D -> PNG (mips, .ubulk) ; core UE package parser used by every other tool | Python struct parsing + Pillow (PNG) + texture2ddecoder (ETC1/2, ASTC, BC1-7, PVRTC, ATC) |
| ue4mesh.py   | SkeletalMesh -> GLB/OBJ (bones, skin, sections, LODs, UV, colours) | Python struct parsing, own glTF 2.0 binary writer |
| ue4static.py | StaticMesh -> GLB | Python struct parsing, own glTF writer |
| ue4mat.py    | MaterialInstance -> texture / scalar / vector parameters (materials.json) | Python tagged-property reader |
| ue4model.py  | mesh + material + textures -> textured GLB | above + Pillow (RMA channel repack, normal Z rebuild) |
| ue4anim.py   | AnimSequence -> .anim.json and animated GLB | Python + acl_dump helper |
| acl_dump.cpp | decodes the bit-packed ACL clips | official ACL v1.2.1 C++ library (MIT), compiled automatically with clang++/g++ |
| ue4sprite.py | PaperSprite -> PNG cropped from atlas | Python + Pillow |
| ue4_all.py / ue4auto.py | runs everything, writes REPORT.txt | the tools above |

## settings.json
    input_roots        []            folders with unpacked assets. Empty = auto-detect (cwd, script folder, Downloads, zips)
    output_dir         "ue4_out"     where everything is written
    lod                0             LOD used for GLB export
    mip / all_mips     0 / false     texture mip(s) to export
    image_format       "png"         png | tga | webp | bmp
    fix_normal_z       true          rebuild Z of normal maps inside GLB
    export.*           true          textures, models, animations, animated_glb, sprites, materials  (switch parts off)
    auto_extract_zip   true          unzip zips that contain .uasset files into <output>/_unzipped/<name>
    auto_install_deps  true          pip install pillow / texture2ddecoder when missing
    acl.auto_build     true          git clone ACL <acl.version> and compile acl_dump when missing
    acl.version        "v1.2.1"      ACL release (clip format version 4)
    acl.path           ""            use an already compiled acl_dump

## Output
    ue4_out/textures/<folder>/..png   ue4_out/models/*.glb (textured)   ue4_out/skeletal_meshes, static_meshes (plain GLB)
    ue4_out/anims/*.anim.json         ue4_out/animated/*.glb            ue4_out/sprites/*.png
    ue4_out/materials/materials.json  ue4_out/REPORT.txt (incl. list of still-encrypted files)

## Web viewer (webviewer.py)
    python webviewer.py            # then open http://127.0.0.1:8000 in the phone browser
    python webviewer.py --host 0.0.0.0 --port 8000   # to open from another device on the same wifi
Folder path box = your unpacked folder (empty = auto-detect like the other tools). Tabs: Models / Textures / Animations, search, grid/list.
Click a model -> 3D view (wireframe, grid, skeleton, reset), textures + materials + bones, GLB/OBJ download, play any matching animation.
Click a texture -> preview, mip select, fix normal Z, PNG download.  Click an animation -> pick a mesh, play, download anim.json.
Converted files are cached in <output_dir>/web_cache. three.js is bundled in web/vendor (works offline).

### Clean + new tabs
`python ue4clean.py [folder] --apply` (or the 🧹 button) moves everything the viewer cannot show into `_unused/` (add `--delete` to remove for good). See ASSET_NOTES.md.
Viewer tabs: Models, Textures & sprites (PaperSprite atlas crops), Animations, Audio (.bnk/.wem; Vorbis needs `pip install wem2ogg`), Files (json/txt/ini/locres/lua).

### Fixed folder + audit
`assets/` (next to webviewer.py) is always scanned and auto-refreshed (add files -> reload page). `CH_Base_SK_Skeleton` is already inside.
`python ue4audit.py <folder>` = byte-accounting audit, `python ue4props.py file.uasset` = every property of every export as JSON. See STRUCTURE_NOTES.md.

### Dates & times (uetimes.py)
Any file - .uasset .uexp .ubulk .uptnl .locres .json .txt .ini .lua ... - is searched for dates/times:
file system time (certain) | typed DateTime/Timespan properties (high) | dates written as text, ASCII or UTF-16 (high / medium for compact digits / low for time-only) | deep = aligned numeric epochs (low, noisy).
Viewer: every dialog has "🕒 Dates & times" (+ Deep scan), the header 🕒 button scans the whole folder. CLI: `python uetimes.py file [--deep]`.
Files tab: .locres is decoded to "[namespace] key = text"; .json/.txt/.ini show as text; .lua shows strings (many are encrypted).
Real hits in the sample: Item_Fixed.uexp "2027-01-13 23:59:59", pubgm_patch.lua "Mfg. Date : 2026-10-09 10:24:00".
