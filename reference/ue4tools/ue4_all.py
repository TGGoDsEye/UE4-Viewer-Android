#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
ue4_all.py / ue4auto.py - ONE command, NO arguments:   python ue4auto.py

1. reads settings.json (created on first run next to the scripts)   2. finds your unpacked folders / zips automatically
3. installs missing python packages and builds the animation helper (acl_dump) if needed
4. exports everything that settings.json -> "export" enables:

out/textures/<folder>/...   every Texture2D -> PNG          out/models/            every Static/SkeletalMesh -> textured GLB
out/anims/*.anim.json       every AnimSequence                out/animated/          mesh + skeleton + animation -> animated GLB
out/sprites/                PaperSprites cropped from atlas   out/materials/materials.json   texture/scalar/vector parameters
out/REPORT.txt              what worked, what failed, which files are still encrypted
(optional) python ue4_all.py <folder> ...  = use that folder instead of auto-detect
"""
import os, sys, io, json, argparse, collections, contextlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ue4cfg

def main():
    ap = argparse.ArgumentParser(description="Everything in one go. No arguments needed.")
    ap.add_argument("roots", nargs="*", help="optional: folders to use instead of auto-detect")
    a = ap.parse_args()
    cfg = ue4cfg.load()
    if not ue4cfg.ensure_deps(cfg): return 1
    import ue4tex as T, ue4model as MD, ue4sprite as SP, ue4mat as MT, ue4anim as AN
    out = ue4cfg.out_dir(cfg); os.makedirs(out, exist_ok=True)
    roots = [os.path.abspath(r) for r in a.roots] or ue4cfg.input_roots(cfg, out)
    R = []
    def log(s): print(s); R.append(s)
    if not roots:
        log("no folder with .uasset files found.\nPut the unpacked folder (or its .zip) in the folder you run this from, or in Downloads, or set input_roots in settings.json")
        return 1
    log("input folders:\n  " + "\n  ".join(roots)); log("output: %s" % out)
    ex = cfg["export"]
    # ---- census + encrypted files
    classes = collections.Counter(); enc = set(); total = 0
    for rt in roots:
        for r, _, fs in os.walk(rt):
            for f in fs:
                if not f.endswith((".uasset", ".umap")): continue
                total += 1
                try: pk = T.Package(os.path.join(r, f))
                except Exception as e:
                    if "bad magic" in str(e): enc.add(f)
                    continue
                for e in pk.exports:
                    if e.outer_idx == 0 and not e.name.startswith("Default__"): classes[e.cls] += 1
    log("packages: %d | by class: %s" % (total, dict(classes.most_common(10))))
    # ---- textures
    if ex["textures"]:
        ok = fail = 0
        for rt in roots:
            ns = argparse.Namespace(path=rt, out=os.path.join(ue4cfg.out_dir(cfg, "textures"), os.path.basename(rt.rstrip("/\\"))), mip=cfg["mip"], all_mips=cfg["all_mips"],
                                    info=False, scan=False, normal_z=False, flat=False, fmt=cfg["image_format"])
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf): T.run(ns)
            for line in buf.getvalue().splitlines():
                if line.startswith("[FAIL]") and "bad magic" not in line: log("  " + line)
                if line.startswith("done in"):
                    import re; m = re.search(r"ok=(\d+) fail=(\d+)", line)
                    if m: ok += int(m.group(1)); fail += int(m.group(2)) - 0
        log("textures: exported %d (failures other than encrypted files are listed above)" % ok)
    # ---- models
    if ex["models"]:
        idx = MD.build_index(roots); md = ue4cfg.out_dir(cfg, "models"); ok = fail = 0; textured = 0
        for p, cls, name in MD.find_meshes(roots):
            try:
                o, info = MD.convert(p, roots, idx, md, cfg["lod"], True, cfg["fix_normal_z"], lambda s: None)
                ok += 1; textured += bool(info["textured"])
                log("  [model] %-32s %-12s textured slots: %s" % (name, cls, ", ".join(info["textured"]) or "-"))
            except Exception as e: fail += 1; log("  [model FAIL] %s: %s" % (name, e))
        log("models: ok=%d fail=%d (with textures: %d) -> %s" % (ok, fail, textured, md))
    # ---- sprites
    if ex["sprites"]:
        ok, fail = SP.extract(roots, ue4cfg.out_dir(cfg, "sprites"), lambda s: None)
        if ok or fail: log("sprites: ok=%d fail=%d" % (ok, fail))
    # ---- materials json
    if ex["materials"]:
        allm = []
        for rt in roots:
            for r, _, fs in os.walk(rt):
                for f in sorted(fs):
                    if not f.endswith(".uasset"): continue
                    try:
                        pk = T.Package(os.path.join(r, f))
                        for e in pk.exports:
                            if e.cls == "MaterialInstanceConstant": m = MT.parse_material(pk, e); m["file"] = os.path.join(r, f); allm.append(m)
                    except Exception: pass
        if allm:
            d = ue4cfg.out_dir(cfg, "materials"); os.makedirs(d, exist_ok=True)
            json.dump(allm, open(os.path.join(d, "materials.json"), "w"), indent=1, default=str); log("materials: %d -> %s" % (len(allm), os.path.join(d, "materials.json")))
    # ---- animations
    if ex["animations"] and classes.get("AnimSequence"):
        tool = ue4cfg.acl_tool(cfg)
        if not tool: log("animations skipped: helper acl_dump unavailable (needs git + clang++/g++; Termux: pkg install clang git)")
        else:
            with contextlib.redirect_stdout(io.StringIO()):
                st = AN.export_all(roots, tool, out, cfg["lod"], ex["animated_glb"], True, lambda s: R.append(s))
            log("animations: %d found, json ok=%d, animated GLB ok=%d" % (st["anims"], st["json_ok"], st["glb_ok"]))
            for x in st["glb_skipped"]: log("  animated GLB skipped: " + x)
    if enc: log("ENCRYPTED, not decrypted by the unpacker (%d): %s" % (len(enc), ", ".join(sorted(enc)[:15]) + (" ..." if len(enc) > 15 else "")))
    open(os.path.join(out, "REPORT.txt"), "w").write("\n".join(R)); log("report: %s" % os.path.join(out, "REPORT.txt"))
    return 0

if __name__ == "__main__":
    sys.exit(main())
