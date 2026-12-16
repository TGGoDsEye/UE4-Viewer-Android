#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
ue4clean.py - keep only what the viewer can show, move everything else to <folder>/_unused/<group>/   (dry-run unless --apply)
KEEP : Texture2D, PaperSprite, SkeletalMesh, StaticMesh, MaterialInstanceConstant/Material, Skeleton, AnimSequence   (+ their .uexp/.ubulk)
       audio (.wem .bnk)   text (.json .txt .ini .lua .locres)
MOVE : Blueprint classes, AnimBP, widgets, data tables, curves, particles, niagara, montages, maps, encrypted packages, orphan .uexp/.ubulk, .bin ...
Usage: python ue4clean.py [folder]            # report only
       python ue4clean.py [folder] --apply    # move unused files to _unused/ (reversible)
       python ue4clean.py [folder] --apply --delete   # delete them for good
"""
import os, sys, shutil, argparse, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ue4tex as T
KEEP = {"Texture2D": "textures", "PaperSprite": "sprites", "SkeletalMesh": "models", "StaticMesh": "models",
        "MaterialInstanceConstant": "materials", "Material": "materials", "Skeleton": "skeletons", "AnimSequence": "animations"}
PKG = (".uasset", ".uexp", ".ubulk", ".uptnl", ".umap")
AUDIO = (".wem", ".bnk"); TEXT = (".json", ".txt", ".ini", ".lua", ".locres")

def classify(roots):
    """-> list of (path, root, group, keep)"""
    out = []
    for rt in roots:
        for r, ds, fs in os.walk(rt):
            ds[:] = [d for d in ds if d != "_unused" and not d.startswith(".")]; stems = {}
            for f in fs:
                b, e = os.path.splitext(f); p = os.path.join(r, f); e = e.lower()
                if e in PKG: stems.setdefault(b, []).append(p)
                elif e in AUDIO: out.append((p, rt, "audio", True))
                elif e in TEXT: out.append((p, rt, "text", True))
                else: out.append((p, rt, "other", False))
            for b, ps in stems.items():
                ua = next((p for p in ps if p.lower().endswith(".uasset") or p.lower().endswith(".umap")), None)
                if not ua:
                    out += [(p, rt, "orphan_uexp_ubulk", False) for p in ps]; continue
                if ua.lower().endswith(".umap"): g, k = "maps", False
                else:
                    try:
                        pk = T.Package(ua); cl = [e.cls for e in pk.exports if e.outer_idx == 0 and not e.name.startswith("Default__")] or [e.cls for e in pk.exports]
                        hit = next((c for c in cl if c in KEEP), None)
                        g, k = (KEEP[hit], True) if hit else (cl[0] if cl else "empty", False)
                    except Exception:
                        try: g = "zstd_dict_header" if open(ua, "rb").read(4) == bytes.fromhex("28b52ffd") else "encrypted"
                        except OSError: g = "encrypted"
                        k = False
                out += [(p, rt, g, k) for p in ps]
    return out

def summary(items):
    keep, unused, size = collections.Counter(), collections.Counter(), 0
    for p, rt, g, k in items:
        if p.lower().endswith((".uexp", ".ubulk", ".uptnl")): continue            # count assets, not companion files
        (keep if k else unused)[g] += 1
        if not k:
            try: size += os.path.getsize(p)
            except OSError: pass
    return dict(keep=dict(keep), unused=dict(unused), unused_mb=round(size / 1e6, 1))

def apply(items, roots=None, delete=False):
    n = 0
    for p, rt, g, k in items:
        if k or not os.path.exists(p): continue
        if delete: os.remove(p)
        else:
            dst = os.path.join(rt, "_unused", g, os.path.relpath(p, rt)); os.makedirs(os.path.dirname(dst), exist_ok=True); shutil.move(p, dst)
        n += 1
    return n

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("path", nargs="?"); ap.add_argument("--apply", action="store_true"); ap.add_argument("--delete", action="store_true"); a = ap.parse_args()
    import ue4cfg
    cfg = ue4cfg.load(); roots = [a.path] if a.path else ue4cfg.input_roots(cfg, ue4cfg.out_dir(cfg))
    if not roots: print("folder nahi mila"); return 1
    items = classify(roots); s = summary(items)
    print("KEEP  :", ", ".join("%s=%d" % kv for kv in sorted(s["keep"].items())) or "-")
    print("UNUSED:", ", ".join("%s=%d" % kv for kv in sorted(s["unused"].items(), key=lambda x: -x[1])) or "-", " (%.1f MB)" % s["unused_mb"])
    if a.apply: print("%s %d files" % ("deleted" if a.delete else "moved to _unused/", apply(items, roots, a.delete)))
    else: print("(dry-run: --apply se unused files _unused/ me move hongi)")
    return 0

if __name__ == "__main__":
    sys.exit(main())
