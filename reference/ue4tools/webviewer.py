#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""webviewer.py - web UI (UE Asset Viewer style) on top of ue4tools.   Termux:  python webviewer.py   ->  http://127.0.0.1:8000
Uses your own parsers (ue4tex/ue4mesh/ue4static/ue4mat/ue4model/ue4anim). Converted results are cached in <output_dir>/web_cache."""
import os, sys, json, hashlib, threading, argparse, traceback, mimetypes, struct, re
from urllib.parse import urlparse, parse_qs
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import ue4cfg
cfg = ue4cfg.load(); ue4cfg.ensure_deps(cfg)
import uetimes as UT
import ue4tex as T, ue4mesh as M, ue4static as S_, ue4mat as MT, ue4model as MD, ue4anim as AN, ue4sprite as SP, ue4clean as CL, ue4props as PR
OUT = ue4cfg.out_dir(cfg); CACHE = os.path.join(OUT, "web_cache"); WEB = os.path.join(HERE, "web")
CAT = {"SkeletalMesh": "Models", "StaticMesh": "Models", "Texture2D": "Textures", "AnimSequence": "Animations", "Skeleton": "Skeletons", "PaperSprite": "Textures"}
SHOWN = ("Models", "Textures", "Animations", "Skeletons", "Audio", "Files")
FIXED = os.path.join(HERE, "assets"); os.makedirs(FIXED, exist_ok=True)        # fixed drop folder: put unpacked files here, they are always scanned
ST = dict(roots=[], assets=[], by_id={}, by_path={}, skels={}, idx={}, skel_of={}, tex_by_name={}, fp="", tool=None, scanning=False, done=0, total=0)
LOCK = threading.Lock()

def index_assets(assets):
    ST["assets"] = assets; ST["by_id"] = {a["id"]: a for a in assets}
    ST["by_path"] = {a["path"]: a["id"] for a in assets if a["cls"] == "Texture2D"}
    ST["skels"] = {a["name"].lower(): a["path"] for a in assets if a["cls"] == "Skeleton"}
    ST["tex_by_name"] = {a["name"].lower(): a for a in assets if a["cls"] == "Texture2D"}
    ST["idx"] = MD.build_index(ST["roots"])

def scan(roots):
    ST.update(scanning=True, done=0, total=0, roots=roots); files = []; out = []; fp = fingerprint(roots)
    for rt in roots:
        for r, ds, fs in os.walk(rt):
            ds[:] = [d for d in ds if d != "_unused"]
            for f in fs:
                e = os.path.splitext(f)[1].lower(); p = os.path.join(r, f)
                if e in (".uasset", ".umap"): files.append((rt, p))
                elif e in CL.AUDIO + CL.TEXT:
                    out.append(dict(id=hashlib.md5(p.encode()).hexdigest()[:10], name=f, cls=e[1:], cat="Audio" if e in CL.AUDIO else "Files",
                                    rel=os.path.relpath(p, rt), path=p, size=os.path.getsize(p), x=1))
    ST["total"] = len(files)
    for rt, p in files:
        ST["done"] += 1
        try: pk = T.Package(p)
        except Exception: continue
        for e in pk.exports:
            if e.outer_idx == 0 and e.cls in CAT:
                out.append(dict(id=hashlib.md5((p + "|" + e.name).encode()).hexdigest()[:10], name=e.name, cls=e.cls, cat=CAT[e.cls],
                                rel=os.path.relpath(p, rt), path=p, size=e.size, x=int(pk.has_uexp)))
    out.sort(key=lambda a: a["name"].lower()); index_assets(out)
    os.makedirs(CACHE, exist_ok=True); ST["fp"] = fp; json.dump(dict(roots=roots, fp=fp, assets=out), open(os.path.join(CACHE, "catalog.json"), "w"))
    ST["scanning"] = False

def find_roots():
    """auto-detect unpacked folders (more thorough than ue4cfg: also /sdcard, shared storage, home)"""
    h = os.path.expanduser("~"); outabs = os.path.abspath(OUT); roots = []
    try:
        if cfg.get("auto_extract_zip", True): roots += ue4cfg.extract_zips(cfg, OUT)
    except Exception: pass
    bases = [os.getcwd(), HERE, h + "/storage/downloads", h + "/storage/shared/Download", h + "/storage/shared", "/sdcard/Download",
             "/storage/emulated/0/Download", "/sdcard", "/storage/emulated/0", h]
    for b in bases:
        b = os.path.realpath(b)
        if not os.path.isdir(b): continue
        try: names = sorted(os.listdir(b))
        except Exception: continue
        if any(n.lower().endswith((".uasset", ".umap")) for n in names): roots.append(b); continue
        for n in names:
            p = os.path.join(b, n)
            if n.lower() in ue4cfg.SKIP_DIRS or n.startswith(".") or n in ("storage", "_unzipped", "_unused") or not os.path.isdir(p) or os.path.abspath(p).startswith(outabs): continue
            try:
                if ue4cfg._has_assets(p): roots.append(p)
            except Exception: pass
    roots = list(dict.fromkeys(os.path.realpath(r) for r in roots + [FIXED]))
    return [FIXED] + [r for r in roots if r != FIXED and not any(o != r and o.startswith(r + os.sep) for o in roots)]    # keep the most specific folders

def start_scan(roots):
    ST.update(scanning=True, done=0, total=0, roots=roots)
    def run():
        try: scan(roots)
        except Exception as e: print("[scan] error:", e)
        finally: ST["scanning"] = False
    threading.Thread(target=run, daemon=True).start()

def A(q):
    a = ST["by_id"].get(q.get("id"))
    if not a: raise KeyError("asset not found")
    if not a.get("x", 1): raise ValueError("%s ka .uexp file folder me nahi hai (sirf .uasset mila) - pura unpack karo" % a["name"])
    return a

def skel_name(a):
    if a["id"] in ST["skel_of"]: return ST["skel_of"][a["id"]]
    n = None
    try:
        pk = T.Package(a["path"]); e = next(x for x in pk.exports if x.name == a["name"] and x.cls in ("SkeletalMesh", "AnimSequence"))
        v = T.read_props(pk, T.R(pk.buf, e.offset), e.offset + e.size).get("Skeleton")
        if isinstance(v, int) and v < 0: n = pk.imports[-v - 1][3]
    except Exception: pass
    ST["skel_of"][a["id"]] = n; return n

def get_tool():
    ST["tool"] = ST["tool"] or ue4cfg.acl_tool(cfg)
    if not ST["tool"]: raise ValueError("acl_dump helper nahi bana (Termux: pkg install clang git)")
    return ST["tool"]

# ------------------------------------------------------------------ API
def api_status(q):
    if not ST["scanning"] and ST["roots"] and ST["fp"] != fingerprint(ST["roots"]): start_scan(ST["roots"])       # files added/removed -> rescan automatically
    c = {}
    for a in ST["assets"]: c[a["cat"]] = c.get(a["cat"], 0) + 1
    return dict(scanning=ST["scanning"], done=ST["done"], total=ST["total"], roots=ST["roots"], counts=c,
                missing=sum(1 for a in ST["assets"] if not a.get("x", 1)), acl=bool(ST["tool"]) or os.path.isfile(os.path.join(HERE, "acl_dump")))

def api_scan(q):
    p = (q.get("path") or "").strip()
    if ST["scanning"]: raise ValueError("scan pehle se chal raha hai")
    if q.get("rescan") and ST["roots"]: roots = ST["roots"]
    elif p:
        p = os.path.abspath(os.path.expanduser(p))
        if not os.path.isdir(p): raise ValueError("folder nahi mila: %s  (Termux: pehle termux-setup-storage chalao, ya 📁 se folder chuno)" % p)
        if not ue4cfg._has_assets(p): raise ValueError("is folder me .uasset/.umap nahi mile: %s" % p)
        roots = [FIXED, p] if p != FIXED else [FIXED]
    else:
        roots = find_roots()
        if not roots: raise ValueError("auto-detect me koi unpacked folder nahi mila - 📁 se folder chuno")
    start_scan(roots); return dict(ok=True, roots=roots)

def api_ls(q):
    p = (q.get("path") or "").strip()
    if not p: p = next((b for b in (os.path.expanduser("~/storage/shared"), "/sdcard", "/storage/emulated/0", os.path.expanduser("~")) if os.path.isdir(b)), "/")
    p = os.path.realpath(os.path.expanduser(p))
    if not os.path.isdir(p): raise ValueError("folder nahi mila: %s" % p)
    try: names = sorted(os.listdir(p), key=str.lower)
    except PermissionError: raise ValueError("permission nahi mili (Termux: termux-setup-storage chalao)")
    dirs = [dict(name=n, path=os.path.join(p, n)) for n in names if not n.startswith(".") and os.path.isdir(os.path.join(p, n))]
    par = os.path.dirname(p)
    return dict(path=p, parent=par if par != p else None, dirs=dirs, has=any(n.lower().endswith((".uasset", ".umap")) for n in names))

def api_assets(q):
    cat, s = q.get("cat") or "", (q.get("q") or "").lower(); off, lim = int(q.get("off", 0)), int(q.get("limit", 120))
    it = [a for a in ST["assets"] if a["cat"] in SHOWN and (not cat or a["cat"] == cat) and (not s or s in a["name"].lower() or s in a["rel"].lower())]
    return dict(total=len(it), items=[{k: a[k] for k in ("id", "name", "cls", "cat", "rel", "size")} for a in it[off:off + lim]])

def tex_obj(a):
    pk = T.Package(a["path"]); e = next(x for x in pk.exports if x.name == a["name"] and x.cls == "Texture2D")
    return T.parse_texture(pk, e)

def is_normal(t, name):
    return "normal" in str(t.props.get("CompressionSettings", "")).lower() or name.lower().endswith(("_n", "_normal", "_nrm", "_nm"))

def api_tex(q):
    a = A(q); mip, th, nzq = int(q.get("mip", 0)), int(q.get("thumb", 0)), q.get("nz", "a")    # nz: a = auto (normal maps detected), 1 / 0 = forced
    fp = os.path.join(CACHE, "tex", "%s_%d_%d_%s.png" % (a["id"], mip, th, nzq))
    if not os.path.exists(fp) and a["cls"] == "PaperSprite":
        im = sprite_image(a)
        if th: im.thumbnail((th, th))
        os.makedirs(os.path.dirname(fp), exist_ok=True); im.save(fp)
    if not os.path.exists(fp):
        t = tex_obj(a); nz = is_normal(t, a["name"]) if nzq == "a" else nzq == "1"; ok = [i for i, m in enumerate(t.mips) if m.data is not None]
        if not ok: raise ValueError("no pixel data (bulk file missing?)")
        i = max([j for j in ok if t.mips[j].w >= th] or [ok[-1]]) if th else (mip if mip in ok else ok[0])
        m = t.mips[i]; im = T.decode_mip(t.fmt, m.data, m.w, m.h)
        if nz: im = T.fix_normal(im.convert("RGBA"))
        if th: im.thumbnail((th, th))
        os.makedirs(os.path.dirname(fp), exist_ok=True); im.save(fp)
    return ("file", fp, "image/png")

def api_texinfo(q):
    a = A(q)
    if a["cls"] == "PaperSprite":
        im = sprite_image(a); return dict(name=a["name"], format="PaperSprite (atlas crop)", w=im.width, h=im.height, auto_nz=False, mips=[[im.width, im.height, True]], props={})
    t = tex_obj(a)
    return dict(name=a["name"], format=t.fmt, w=t.sx, h=t.sy, auto_nz=is_normal(t, a["name"]), mips=[[m.w, m.h, m.data is not None] for m in t.mips],
                props={k: v for k, v in t.props.items() if not isinstance(v, (list, dict))})

def mesh_slots(pk):
    sk = next((e for e in pk.exports if e.cls == "SkeletalMesh"), None); st = next((e for e in pk.exports if e.cls == "StaticMesh"), None)
    if sk:
        m = M.parse_skeletal_mesh(pk, sk); return "SkeletalMesh", m, MD.skeletal_slots(pk, m)
    if st:
        m = S_.parse_static_mesh(pk, st)
        def outer(im): return pk.imports[-im[2] - 1][3] if im[2] < 0 and -im[2] - 1 < len(pk.imports) else None
        return "StaticMesh", m, [(im[3], im[3], outer(im)) for im in pk.imports if im[1] in ("MaterialInstanceConstant", "Material")]
    raise ValueError("no mesh export")

def api_modelinfo(q):
    a = A(q); pk = T.Package(a["path"]); kind, m, slots = mesh_slots(pk); roots, idx = ST["roots"], ST["idx"]
    mats = []; missing = []
    for slot, mname, mpkg in slots:
        d = dict(slot=slot, material=mname, textures=[], scalars={}, vectors={})
        mp = MD.locate(mpkg, mname, roots, idx) if mname else None
        if mname and not mp: missing.append("material " + mname)
        if mp:
            try:
                mpk = T.Package(mp); me = next((e for e in mpk.exports if e.cls == "MaterialInstanceConstant"), None)
                if me:
                    mt = MT.parse_material(mpk, me); d["scalars"], d["vectors"] = mt["scalars"], mt["vectors"]
                    for param, ref in mt["textures"].items():
                        if ref:
                            tid = ST["by_path"].get(MD.locate(ref.get("package"), ref["name"], roots, idx)); d["textures"].append(dict(param=param, name=ref["name"], id=tid))
                            if not tid: missing.append("texture " + ref["name"])
            except Exception as ex: d["error"] = str(ex)
        mats.append(d)
    sk = skel_name(a) if kind == "SkeletalMesh" else None
    anims = [dict(id=x["id"], name=x["name"]) for x in ST["assets"] if sk and x["cls"] == "AnimSequence" and skel_name(x) == sk]
    return dict(name=a["name"], kind=kind, skeleton=sk, bones=getattr(m, "bones", []), anims=anims, materials=mats, missing=sorted(set(missing)),
                lods=[dict(verts=getattr(l, "num_verts", None), tris=len(l.indices) // 3) for l in m.lods])

def api_model(q):
    a = A(q); lod = int(q.get("lod", cfg["lod"])); d = os.path.join(CACHE, "models"); fp = os.path.join(d, "%s_L%d.glb" % (a["id"], lod))
    if not os.path.exists(fp):
        with LOCK:
            try:
                out, info = MD.convert(a["path"], ST["roots"], ST["idx"], d, lod, True, cfg["fix_normal_z"], lambda s: None)
                if not out: raise ValueError(info)
            except Exception as ex:                      # best available: plain mesh (no textures) instead of failing
                print("[model] %s: textured export failed (%s) -> plain mesh" % (a["name"], ex))
                kind, m, slots = mesh_slots(T.Package(a["path"])); l = min(lod, len(m.lods) - 1); os.makedirs(d, exist_ok=True); out = os.path.join(d, "plain_%s.glb" % a["id"])
                M.write_glb(m, l, out, True) if kind == "SkeletalMesh" else S_.write_glb(m, l, out, [s[1] for s in slots])
            os.replace(out, fp)
    return ("file", fp, "model/gltf-binary")

def api_animinfo(q):
    a = A(q); pk = T.Package(a["path"]); e = next(x for x in pk.exports if x.name == a["name"] and x.cls == "AnimSequence")
    p = T.read_props(pk, T.R(pk.buf, e.offset), e.offset + e.size); sk = skel_name(a)
    meshes = [dict(id=x["id"], name=x["name"]) for x in ST["assets"] if x["cls"] == "SkeletalMesh" and sk and skel_name(x) == sk]
    return dict(name=a["name"], skeleton=sk, frames=p.get("NumFrames"), length=p.get("SequenceLength"), meshes=meshes, skeleton_asset=sk and sk.lower() in ST["skels"])

def api_animglb(q):
    a, m = A(q), ST["by_id"][q["mesh"]]; d = os.path.join(CACHE, "animated_v2"); fp = os.path.join(d, "%s__%s.glb" % (m["id"], a["id"]))
    if not os.path.exists(fp):
        sp = ST["skels"].get((skel_name(a) or "").lower())
        if not sp: raise ValueError("Skeleton asset %s.uasset + .uexp folder me nahi hai - usse %s folder me daalo (bina uske bones galat map hote hain)" % (skel_name(a), FIXED))
        tool = get_tool(); os.makedirs(d, exist_ok=True)
        with LOCK:
            st = AN.write_animated_glb(m["path"], a["path"], sp, tool, fp, cfg["lod"]); st["skeleton"] = skel_name(a)
            json.dump(st, open(fp + ".json", "w"), default=str)
            mpk = T.Package(m["path"]); me = next(e for e in mpk.exports if e.cls == "SkeletalMesh")
            MD.inject_materials(fp, MD.material_defs(mpk, MD.skeletal_slots(mpk, M.parse_skeletal_mesh(mpk, me)), ST["roots"], ST["idx"], lambda s: None))
    return ("file", fp, "model/gltf-binary")

def api_animstat(q):
    a, m = A(q), ST["by_id"][q["mesh"]]; fp = os.path.join(CACHE, "animated_v2", "%s__%s.glb.json" % (m["id"], a["id"]))
    return json.load(open(fp)) if os.path.exists(fp) else {}

def api_animjson(q):
    a = A(q); d = os.path.join(CACHE, "animjson"); fp = os.path.join(d, a["name"] + ".anim.json")
    if not os.path.exists(fp):
        with LOCK: AN.process(a["path"], get_tool(), d, False)
    return ("file", fp, "application/json")

# ---- sprites / audio / text / clean
ATLAS = {}
def sprite_image(a):
    pk = T.Package(a["path"]); e = next(x for x in pk.exports if x.name == a["name"] and x.cls == "PaperSprite"); i = SP.sprite_info(pk, e)
    tn = i["SourceTexture"]["name"]; ta = ST["tex_by_name"].get(tn.lower())
    if not ta: raise ValueError("atlas texture %s folder me nahi hai" % tn)
    if tn not in ATLAS:
        t = tex_obj(ta); m = t.mips[0]
        if m.data is None: raise ValueError("atlas pixel data missing")
        ATLAS[tn] = T.decode_mip(t.fmt, m.data, m.w, m.h)
        if len(ATLAS) > 4: ATLAS.pop(next(iter(ATLAS)))
    x, y = i["SourceUV"]; w, h = i["SourceDimension"]
    return ATLAS[tn].crop((int(round(x)), int(round(y)), int(round(x + w)), int(round(y + h))))

def wem_info(b):
    if b[:4] != b"RIFF": raise ValueError("audio format %r supported nahi (wem/RIFF nahi hai)" % bytes(b[:4]))
    i, fmt, dl = 12, None, 0
    while i + 8 <= len(b):
        tag, n = b[i:i + 4], struct.unpack_from("<I", b, i + 4)[0]
        if tag == b"fmt ": fmt = struct.unpack_from("<HHII", b, i + 8)
        if tag == b"data": dl = n; break
        i += 8 + n + (n & 1)
    if not fmt: raise ValueError("fmt chunk nahi mila")
    return dict(codec=hex(fmt[0]), ch=fmt[1], rate=fmt[2], dur=round(dl / fmt[3], 2) if fmt[3] else None, pcm=fmt[0] == 1)

def bnk_wems(b):
    i, didx, data = 0, [], None
    while i + 8 <= len(b):
        tag, n = b[i:i + 4], struct.unpack_from("<I", b, i + 4)[0]; body = i + 8
        if tag == b"DIDX": didx = [struct.unpack_from("<III", b, body + k * 12) for k in range(n // 12)]
        elif tag == b"DATA": data = body
        i = body + n
    return [(w, data + o, s) for w, o, s in didx] if data is not None else []

def wem_bytes(a, n=None):
    b = open(a["path"], "rb").read()
    if a["cls"] == "bnk":
        w = next((x for x in bnk_wems(b) if str(x[0]) == str(n)), None)
        if not w: raise KeyError("wem id nahi mila")
        b = b[w[1]:w[1] + w[2]]
    return b

def api_audioinfo(q):
    a = A(q); b = open(a["path"], "rb").read(); items = []
    if a["cls"] == "bnk":
        for w, o, s in bnk_wems(b):
            try: items.append(dict(n=w, size=s, **wem_info(b[o:o + s])))
            except Exception: items.append(dict(n=w, size=s, codec=b[o:o + 4].decode("latin1")))
    else: items.append(dict(n="", size=len(b), **wem_info(b)))
    try: import wem2ogg; dec = True
    except Exception: dec = False
    return dict(kind=a["cls"], items=items, decoder=dec)

def api_audio(q):
    a = A(q); n = q.get("n", ""); d = os.path.join(CACHE, "audio"); os.makedirs(d, exist_ok=True)
    b = wem_bytes(a, n)
    if wem_info(b)["pcm"]: fp = os.path.join(d, "%s_%s.wav" % (a["id"], n)); ct = "audio/wav"; data = b
    else:
        try: import wem2ogg
        except Exception: raise ValueError("audio decode ke liye:  pkg install rust binutils  &&  pip install wem2ogg   (ya .wem download karke vgmstream use karo)")
        fp = os.path.join(d, "%s_%s.ogg" % (a["id"], n)); ct = "audio/ogg"; data = bytes(wem2ogg.wem_to_ogg(b))
    if not os.path.exists(fp): open(fp, "wb").write(data)
    return ("file", fp, ct)

def locres(b):
    if b[:16] != bytes.fromhex("0e147475674a03fc4a15909dc3377f1b"): raise ValueError("locres magic nahi")
    ver, p, off = b[16], 17, None
    if ver >= 1: off = struct.unpack_from("<q", b, p)[0]; p += 8
    if ver >= 3: p += 4
    def fs(p):
        n = struct.unpack_from("<i", b, p)[0]; p += 4
        if n == 0: return "", p
        if n < 0: return b[p:p - n * 2 - 2].decode("utf-16le", "replace"), p - n * 2
        return b[p:p + n - 1].decode("utf-8", "replace"), p + n
    strs = []
    if off:
        q_ = off; c = struct.unpack_from("<i", b, q_)[0]; q_ += 4
        for _ in range(c):
            s, q_ = fs(q_); strs.append(s)
            if ver >= 2: q_ += 4
    lines = []; ns = struct.unpack_from("<I", b, p)[0]; p += 4
    for _ in range(ns):
        nsn, p = fs(p); kc = struct.unpack_from("<I", b, p)[0]; p += 4
        for _ in range(kc):
            k, p = fs(p); p += 4
            if ver >= 1: i = struct.unpack_from("<i", b, p)[0]; p += 4; t = strs[i] if 0 <= i < len(strs) else ""
            else: t, p = fs(p)
            lines.append("[%s] %s = %s" % (nsn, k, t))
            if len(lines) >= 5000: return "\n".join(lines)
    return "\n".join(lines)

def api_text(q):
    a = A(q); b = open(a["path"], "rb").read()[:2000000]; e = a["cls"]
    if e == "locres":
        try: return dict(kind="locres", text=locres(b))
        except Exception as ex: return dict(kind="binary", text="locres parse fail: %s" % ex)
    if b[:4] == b"\x1bLua":
        s = re.findall(rb"[A-Za-z0-9_./:%{}\- ]{6,}", b)
        if len(s) < 5: return dict(kind="lua bytecode (encrypted/obfuscated)", text="Readable strings nahi mile - ye lua file encrypted ya custom-packed hai.")
        return dict(kind="lua bytecode - sirf strings", text="\n".join(x.decode() for x in s)[:200000])
    try:
        t = b.decode("utf-8-sig")
        if "\x00" in t or sum(c < " " and c not in "\r\n\t" for c in t[:4000]) > 40: raise ValueError
        return dict(kind="text", text=t[:200000])
    except Exception:
        return dict(kind="binary/encrypted - hex", text="\n".join(" ".join("%02x" % c for c in b[i:i + 16]) for i in range(0, min(len(b), 1024), 16)))

def api_clean(q):
    if not ST["roots"]: raise ValueError("pehle folder open karo")
    items = CL.classify(ST["roots"]); s = CL.summary(items)
    if q.get("apply"):
        if ST["scanning"]: raise ValueError("scan chal raha hai")
        s["moved"] = CL.apply(items, ST["roots"], delete=q.get("delete") == "1"); start_scan(ST["roots"])
    return s

def qmul(a, b):
    x1, y1, z1, w1 = a; x2, y2, z2, w2 = b
    return (w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2, w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2, w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2, w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2)

def qrot(q, v):
    x, y, z, w = q; t = (2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0]))
    return (v[0] + w * t[0] + (y * t[2] - z * t[1]), v[1] + w * t[1] + (z * t[0] - x * t[2]), v[2] + w * t[2] + (x * t[1] - y * t[0]))

def api_skelinfo(q):
    a = A(q); pk = T.Package(a["path"]); sk = next(e for e in pk.exports if e.cls == "Skeleton" and e.name == a["name"])
    d = PR.dump_export(pk, sk); bones, pose = AN.parse_skeleton(pk, sk)
    modes = [str(b.get("TranslationRetargetingMode", "")).split("::")[-1] for b in d["props"].get("BoneTree", [])]
    W = []
    for i, (nm, par) in enumerate(bones):
        qq, t, _ = pose[i]
        if 0 <= par < i: pp, pq = W[par]; W.append((tuple(x + y for x, y in zip(pp, qrot(pq, t))), qmul(pq, qq)))
        else: W.append((tuple(t), tuple(qq)))
    socks = []
    for e in pk.exports:
        if e.cls == "SkeletalMeshSocket":
            s = PR.dump_export(pk, e)["props"]; socks.append(dict(name=s.get("SocketName"), bone=s.get("BoneName"), loc=s.get("RelativeLocation"), rot=s.get("RelativeRotation"), scale=s.get("RelativeScale")))
    return dict(name=a["name"], bones=[[n, p, modes[i] if i < len(modes) else ""] for i, (n, p) in enumerate(bones)],
                points=[[round(c, 4) for c in M.to_gl(w[0])] for w in W], sockets=socks, slot_groups=d["props"].get("SlotGroups", []),
                meshes=sum(1 for x in ST["assets"] if x["cls"] == "SkeletalMesh" and skel_name(x) == a["name"]),
                anims=sum(1 for x in ST["assets"] if x["cls"] == "AnimSequence" and skel_name(x) == a["name"]), issues=d["issues"])

def api_props(q):
    a = A(q)
    if a["cat"] in ("Audio", "Files"): raise ValueError("properties sirf UE assets ke liye hain")
    pk = T.Package(a["path"]); e = next(x for x in pk.exports if x.name == a["name"] and x.cls == a["cls"]); d = PR.dump_export(pk, e)
    return dict(name=a["name"], cls=a["cls"], file=os.path.relpath(a["path"], os.path.dirname(a["path"])), package_header=dict(legacy=pk.legacy, ue4ver=pk.ue4ver, flags=hex(pk.pkg_flags), names=len(pk.names), imports=len(pk.imports), exports=len(pk.exports)),
                properties=d["props"], native_bytes_after_properties=d["native_size"], issues=d["issues"])

def fingerprint(roots):
    h = hashlib.md5()
    for rt in roots:
        for r, ds, fs in os.walk(rt):
            ds[:] = sorted(x for x in ds if x != "_unused")
            for f in sorted(fs):
                if f.lower().endswith((".uasset", ".umap", ".uexp", ".ubulk", ".uptnl") + CL.AUDIO + CL.TEXT):
                    try: st = os.stat(os.path.join(r, f)); h.update(("%s|%d|%d;" % (os.path.join(r, f), st.st_size, int(st.st_mtime))).encode())
                    except OSError: pass
    return h.hexdigest()

def api_diag(q):
    """step-by-step health check for one asset name / id (why does an animation not show or play?)"""
    import shutil, tempfile
    steps = []
    def add(ok, title, detail=""): steps.append(dict(ok=ok, title=title, detail=str(detail)))
    name = (q.get("name") or "").strip()
    add(True, "Scan folders", "%s\nfixed folder: %s (%d entries)\nassets in catalog: %d%s" % ("\n".join(ST["roots"]), FIXED, len(os.listdir(FIXED)), len(ST["assets"]), "  (scan abhi chal raha hai)" if ST["scanning"] else ""))
    a = ST["by_id"].get(q.get("id")) if q.get("id") else None
    if not a:
        low = name.lower(); hits = [x for x in ST["assets"] if low and low in x["name"].lower()]
        anims = [x for x in hits if x["cls"] == "AnimSequence"]
        if not hits:
            found = []
            for rt in ST["roots"]:
                for r, ds, fs in os.walk(rt):
                    ds[:] = [d for d in ds if d != "_unused"]
                    found += [os.path.join(r, f) for f in fs if low in f.lower()]
            if found:
                add(False, "'%s' catalog me nahi, par disk pe file hai" % name, "\n".join(found[:8]) + "\n-> ya to class AnimSequence nahi (montage?), ya header encrypted/zstd, ya .uexp missing")
                for f in found[:3]:
                    if f.lower().endswith(".uasset"):
                        try: pk = T.Package(f); add(None, "parse " + os.path.basename(f), ", ".join("%s:%s" % (e.cls, e.name) for e in pk.exports[:6]))
                        except Exception as e: add(False, "parse " + os.path.basename(f), "%s (first bytes %s)" % (e, open(f, "rb").read(4).hex()))
            else: add(False, "'%s' kisi scanned folder me nahi mila" % name, "File fixed folder (%s) me daalo, phir page reload karo" % FIXED)
            return dict(steps=steps)
        a = (anims or hits)[0]
        if len(hits) > 1: add(None, "%d matches" % len(hits), ", ".join("%s(%s)" % (x["name"], x["cls"]) for x in hits[:8]))
    add(True, "Asset", "%s  [%s]\n%s" % (a["name"], a["cls"], a["path"]))
    base = os.path.splitext(a["path"])[0]
    add(os.path.exists(base + ".uexp"), "files", ", ".join("%s %s" % (e, "%d B" % os.path.getsize(base + e) if os.path.exists(base + e) else "-") for e in (".uasset", ".uexp", ".ubulk")))
    if a["cls"] != "AnimSequence": return dict(steps=steps)
    try:
        pk = T.Package(a["path"]); e = next(x for x in pk.exports if x.name == a["name"] and x.cls == "AnimSequence"); d = PR.dump_export(pk, e)
        p = d["props"]; add(not d["issues"], "AnimSequence", "frames %s, length %s s, tracks %s, skeleton %s%s" % (p.get("NumFrames"), p.get("SequenceLength"), len(p.get("TrackToSkeletonMapTable", [])), p.get("Skeleton"), "\n" + "; ".join(d["issues"]) if d["issues"] else ""))
    except Exception as ex: add(False, "AnimSequence parse", ex); return dict(steps=steps)
    sk = skel_name(a); sp = ST["skels"].get((sk or "").lower())
    add(bool(sp), "Skeleton asset: %s" % sk, sp or "folder me nahi hai -> %s.uasset + %s.uexp ko %s me daalo.\nMilne wale skeletons: %s" % (sk, sk, FIXED, ", ".join(sorted(ST["skels"]))[:300]))
    blob = None
    try: h, blob = AN.find_acl(pk, e); add(True, "ACL clip", "v%s, %d tracks, %d samples @ %s fps, %d B" % (h["version"], h["num_bones"], h["num_samples"], h["sample_rate"], h["size"]))
    except Exception as ex: add(False, "ACL clip", "%s  (is animation ka compression ACL nahi lagta)" % ex)
    tool = ST["tool"] or next((c for c in (cfg["acl"].get("path"), os.environ.get("ACL_DUMP"), os.path.join(HERE, "acl_dump"), shutil.which("acl_dump")) if c and os.path.isfile(c)), None)
    if not tool:
        cxx = shutil.which("clang++") or shutil.which("g++") or shutil.which("c++")
        add(None, "acl_dump helper abhi bana nahi", "compiler: %s | git: %s\n(Termux: pkg install clang git ; internet chahiye)\nbanane ki koshish kar raha hu..." % (cxx or "NAHI MILA", shutil.which("git") or "NAHI MILA"))
        try: tool = get_tool(); add(True, "acl_dump build", tool)
        except Exception as ex: add(False, "acl_dump build fail", ex)
    else: add(True, "acl_dump helper", tool)
    if tool and blob is not None:
        try: nb, ns, rate, _ = AN.decode(blob, tool); add(True, "ACL decode", "%d bones x %d samples @ %s fps" % (nb, ns, rate))
        except Exception as ex: add(False, "ACL decode", ex)
    meshes = [x for x in ST["assets"] if x["cls"] == "SkeletalMesh" and sk and skel_name(x) == sk]
    add(bool(meshes), "Matching meshes (%s)" % sk, ", ".join(m["name"] for m in meshes[:6]) + (" ..." if len(meshes) > 6 else "") if meshes else "is skeleton ka koi SkeletalMesh folder me nahi hai")
    if sp and tool and meshes:
        try:
            tmp = os.path.join(tempfile.mkdtemp(), "t.glb")
            with LOCK: st = AN.write_animated_glb(meshes[0]["path"], a["path"], sp, tool, tmp, cfg["lod"])
            add(True, "Build test (%s)" % meshes[0]["name"], "channels %d, skipped bones %d, mesh bones %d / skeleton bones %d" % (st["channels"], len(st["skipped"]), st["mesh_bones"], st["skeleton_bones"]))
        except Exception as ex: add(False, "Build test", "%s: %s" % (type(ex).__name__, ex))
    return dict(steps=steps)

def api_views(q):
    """ENGINE CONTRACT: which views can be shown for this asset RIGHT NOW, what is missing, and whether it is complete.
    view = dict(id, label, available, partial, needs[]) - `partial` = shown with gaps (flat colour / low-res), `needs` = names of missing files/assets."""
    a = ST["by_id"].get(q.get("id"))
    if not a: raise KeyError("asset not found")
    V = lambda i, l, ok=True, partial=False, needs=(): dict(id=i, label=l, available=ok, partial=partial, needs=list(needs))
    base = os.path.splitext(a["path"])[0]; cat = a["cat"]; views = []; missing = []
    if cat in ("Audio", "Files"): return dict(name=a["name"], cat=cat, complete=True, views=[V("play" if cat == "Audio" else "text", "Play" if cat == "Audio" else "Text")], missing=[])
    if not a.get("x", 1):
        return dict(name=a["name"], cat=cat, complete=False, missing=[os.path.basename(base) + ".uexp"], views=[V("info", "Info only", True, True, [os.path.basename(base) + ".uexp"])])
    if cat == "Models":
        i = api_modelinfo(q); missing = i["missing"]; bones = len(i["bones"]); sk = i["skeleton"]
        views += [V("mesh", "Mesh"), V("wireframe", "Wireframe")]
        if bones: views.append(V("bones", "Bones (%d)" % bones))
        views.append(V("textured", "Textured", True, bool(missing), missing))
        if i["kind"] == "SkeletalMesh":
            sp = ST["skels"].get((sk or "").lower()); need = ([] if sp else ["skeleton asset " + str(sk)]) + ([] if i["anims"] else ["AnimSequence for " + str(sk)])
            views.append(V("animated", "Animated (%d anims)" % len(i["anims"]), not need, False, need))
    elif cat == "Textures":
        if a["cls"] == "PaperSprite":
            i = SP.sprite_info(*(lambda pk: (pk, next(x for x in pk.exports if x.name == a["name"])))(T.Package(a["path"]))); tn = i["SourceTexture"]["name"]
            ok = tn.lower() in ST["tex_by_name"]; missing = [] if ok else ["atlas texture " + tn]; views += [V("sprite", "Sprite", ok, False, missing)]
        else:
            t = tex_obj(a); have = [m for m in t.mips if m.data is not None]; ok = bool(have); top = t.mips[0]
            low = ok and t.mips[0].data is None
            missing = ([] if not low else [os.path.basename(base) + ".ubulk (mip0 %dx%d)" % (top.w, top.h)]) if ok else ["pixel data (%s.ubulk)" % os.path.basename(base)]
            views += [V("image", "Image", ok, low, missing), V("channels", "Channels R/G/B/A", ok, low, missing), V("mips", "Mip chain (%d)" % len(t.mips), ok)]
            if "crunched" in t.fmt: views[0]["note"] = "crunch format (needs crn decoder)"
    elif cat == "Skeletons":
        views += [V("bones", "Bones + sockets"), V("with_mesh", "On mesh", any(x["cls"] == "SkeletalMesh" and skel_name(x) == a["name"] for x in ST["assets"]), False, ["SkeletalMesh using " + a["name"]])]
    elif cat == "Animations":
        sk = skel_name(a); sp = ST["skels"].get((sk or "").lower()); meshes = [x for x in ST["assets"] if x["cls"] == "SkeletalMesh" and sk and skel_name(x) == sk]
        views += [V("info", "Info (frames, length, tracks)"), V("skeleton_anim", "Skeleton only", bool(sp), False, [] if sp else ["skeleton asset " + str(sk)]),
                  V("mesh_anim", "On mesh (%d)" % len(meshes), bool(sp and meshes), False, ([] if sp else ["skeleton asset " + str(sk)]) + ([] if meshes else ["SkeletalMesh using " + str(sk)]))]
        missing = [n for v in views for n in v["needs"]]
    return dict(name=a["name"], cat=cat, complete=not missing, views=views, missing=sorted(set(missing)))

def asset_files(a):
    if a["cat"] in ("Audio", "Files"): return [a["path"]]
    base = os.path.splitext(a["path"])[0]
    return [p for p in (base + e for e in (".uasset", ".umap", ".uexp", ".ubulk", ".uptnl")) if os.path.isfile(p)]

def api_times(q):
    """dates / times found in every file of one asset (text strings, typed DateTime properties, file system times); deep=1 adds low-confidence numeric epochs"""
    a = ST["by_id"].get(q.get("id"))
    if not a: raise KeyError("asset not found")
    pk = None
    if a["cat"] not in ("Audio", "Files"):
        try: pk = T.Package(a["path"])
        except Exception: pk = None
    r = UT.find_times(asset_files(a), deep=q.get("deep") == "1", package=pk); r["name"] = a["name"]; return r

TIMES = dict(running=False, done=0, total=0, results=[])
def _times_all():
    files = []
    for rt in ST["roots"]:
        for r, ds, fs in os.walk(rt):
            ds[:] = [d for d in ds if d != "_unused"]
            files += [os.path.join(r, f) for f in fs if f.lower().endswith((".uasset", ".umap", ".uexp", ".ubulk", ".uptnl", ".locres", ".json", ".txt", ".ini", ".lua", ".bnk", ".wem"))]
    TIMES.update(running=True, done=0, total=len(files), results=[])
    for p in files:
        TIMES["done"] += 1
        try:
            h, _ = UT.scan_bytes(open(p, "rb").read(), False)
            h = [x for x in h if x["confidence"] in ("high", "medium")]
            if h: TIMES["results"].append(dict(file=os.path.basename(p), path=p, hits=h[:20], count=len(h)))
        except Exception: pass
    TIMES["running"] = False

def api_timesall(q):
    if q.get("start") and not TIMES["running"] and ST["roots"]: threading.Thread(target=_times_all, daemon=True).start(); TIMES["running"] = True
    return dict(running=TIMES["running"], done=TIMES["done"], total=TIMES["total"], results=TIMES["results"])

API = {k[4:]: v for k, v in list(globals().items()) if k.startswith("api_")}

class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def out(self, code, body, ct, extra=None):
        self.send_response(code); self.send_header("Content-Type", ct); self.send_header("Content-Length", str(len(body))); self.send_header("Cache-Control", "no-cache")
        for k, v in (extra or {}).items(): self.send_header(k, v)
        self.end_headers(); self.wfile.write(body)
    def do_GET(self):
        u = urlparse(self.path); q = {k: v[0] for k, v in parse_qs(u.query).items()}
        try:
            if u.path.startswith("/api/"):
                r = API[u.path[5:]](q)
                if isinstance(r, tuple):
                    h = {"Content-Disposition": 'attachment; filename="%s"' % (q.get("name") or os.path.basename(r[1]))} if q.get("dl") else None
                    return self.out(200, open(r[1], "rb").read(), r[2], h)
                return self.out(200, json.dumps(r, default=str).encode(), "application/json")
            rel = "index.html" if u.path == "/" else u.path.lstrip("/"); fp = os.path.realpath(os.path.join(WEB, rel))
            if not fp.startswith(os.path.realpath(WEB)) or not os.path.isfile(fp): return self.out(404, b"not found", "text/plain")
            self.out(200, open(fp, "rb").read(), "text/javascript" if fp.endswith(".js") else (mimetypes.guess_type(fp)[0] or "application/octet-stream"))
        except Exception as e:
            msg = "file adhoori/truncated hai (read past end) - .uexp missing ho sakta hai" if isinstance(e, EOFError) else str(e)
            print("[%s] %s: %s" % (u.path, type(e).__name__, msg)); open(os.path.join(HERE, "viewer.log"), "a", encoding="utf-8").write("%s %s %s\n" % (u.path + "?" + (u.query or ""), type(e).__name__, msg)); self.out(500, json.dumps(dict(error=msg)).encode(), "application/json")

def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--port", type=int, default=8000); ap.add_argument("--host", default="127.0.0.1"); a = ap.parse_args()
    cat = os.path.join(CACHE, "catalog.json"); c = None
    try: c = json.load(open(cat))
    except Exception: pass
    roots = [r for r in (c or {}).get("roots", []) if os.path.isdir(r)] or find_roots()
    if FIXED not in roots: roots.insert(0, FIXED)
    if c and c.get("roots") == roots and c.get("fp") == fingerprint(roots): ST["roots"] = roots; ST["fp"] = c["fp"]; index_assets(c["assets"]); print("catalog cache: %d assets" % len(c["assets"]))
    else: print("scanning:", roots); start_scan(roots)
    print("Fixed folder (yahan files daalo):", FIXED); print("Open: http://%s:%d" % (a.host, a.port)); ThreadingHTTPServer((a.host, a.port), H).serve_forever()

if __name__ == "__main__":
    main()
