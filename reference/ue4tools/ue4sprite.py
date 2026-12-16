#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
ue4sprite.py - PaperSprite (UI icon) extractor: crops each sprite out of its atlas texture   (needs ue4tex.py, ue4mat.py)

PaperSprite export = tagged props: SourceUV (Vector2D, pixels, top-left origin), SourceDimension (Vector2D, pixels),
                     SourceTexture (object ref -> atlas Texture2D), DefaultMaterial, BodySetup, BakedRenderData ...
Sprite PNG = atlas[SourceUV.x : +SourceDimension.x, SourceUV.y : +SourceDimension.y]
Usage: python ue4sprite.py <folder with sprites + atlas> -o out
"""
import os, sys, struct, argparse
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ue4tex as T, ue4mat as MT

def sprite_info(pk, e):
    r = T.R(pk.buf, e.offset); end = e.offset + e.size; out = {}
    while r.o < end:
        n = pk.fname(r)
        if n == "None": break
        t = pk.fname(r); size = r.i32(); r.i32()
        if t == "StructProperty": pk.fname(r); r.raw(16)
        elif t in ("ArrayProperty", "SetProperty"): pk.fname(r)
        elif t == "BoolProperty": r.u8()
        elif t in ("ByteProperty", "EnumProperty"): pk.fname(r)
        if r.u8(): r.raw(16)
        st = r.o
        if n in ("SourceUV", "SourceDimension"): out[n] = struct.unpack_from("<2f", pk.buf, st)
        elif n == "SourceTexture": out[n] = MT.ref_name(pk, struct.unpack_from("<i", pk.buf, st)[0])
        r.o = st + size
    return out

def extract(roots, out, log=print):
    files, idx = [], {}
    for rt in roots:
        for r, _, fs in os.walk(rt):
            for f in fs:
                if f.endswith(".uasset"): files.append(os.path.join(r, f)); idx[f[:-7].lower()] = os.path.join(r, f)
    atlas = {}; ok = fail = 0; os.makedirs(out, exist_ok=True)
    for f in sorted(files):
        try: pk = T.Package(f)
        except Exception: continue
        for e in pk.exports:
            if e.cls != "PaperSprite": continue
            try:
                i = sprite_info(pk, e); tex = i["SourceTexture"]["name"]
                if tex not in atlas:
                    p = idx.get(tex.lower())
                    if not p: raise ValueError("atlas %s not found" % tex)
                    tp = T.Package(p); te = next(x for x in tp.exports if x.cls == "Texture2D"); t = T.parse_texture(tp, te)
                    atlas[tex] = T.decode_mip(t.fmt, t.mips[0].data, t.mips[0].w, t.mips[0].h)
                x, y = i["SourceUV"]; w, h = i["SourceDimension"]
                atlas[tex].crop((int(round(x)), int(round(y)), int(round(x + w)), int(round(y + h)))).save(os.path.join(out, e.name + ".png")); ok += 1
            except Exception as ex:
                fail += 1; log("[FAIL] %s %s" % (e.name, ex))
    return ok, fail

def main():
    ap = argparse.ArgumentParser(description="PaperSprite -> PNG. No arguments = AUTO mode (settings.json)")
    ap.add_argument("path", nargs="?", help="folder with sprites + atlas. Omit it for AUTO mode"); ap.add_argument("-o", "--out", default=None)
    a = ap.parse_args()
    import ue4cfg
    cfg = ue4cfg.load(); ue4cfg.ensure_deps(cfg)
    roots = [a.path] if a.path else ue4cfg.input_roots(cfg, ue4cfg.out_dir(cfg))
    if not roots: print("no folder with .uasset files found (see settings.json -> input_roots)"); return 1
    out = a.out or ue4cfg.out_dir(cfg, "sprites"); ok, fail = extract(roots, out)
    print("sprites ok=%d fail=%d -> %s" % (ok, fail, os.path.abspath(out))); return 0

if __name__ == "__main__":
    sys.exit(main())
