#!/usr/bin/env python3
"""M5 test: textured GLBs, model info (materials / missing lists) and the views contract must equal the Python reference.
  python tests/model_compare.py <uecore_cli> <unpack folder> <golden dir> [--make-golden <ue4tools dir>]
Textured GLB canonical form: non-image buffer bytes (sha256) + JSON (floats to 9 significant digits, image buffer-view offsets/lengths removed)
+ decoded pixels of every embedded PNG (PNG byte streams themselves differ between encoders, pixels must not)."""
import hashlib, io, json, os, struct, subprocess, sys, tempfile
cli, folder, gdir = sys.argv[1], sys.argv[2], sys.argv[3]
from PIL import Image

def canon_tex(glb):
    n = struct.unpack_from("<I", glb, 12)[0]; js = json.loads(glb[20:20 + n]); off = 20 + n; bn = struct.unpack_from("<I", glb, off)[0]; b = glb[off + 8: off + 8 + bn]
    js.get("asset", {}).pop("generator", None)
    img_views = [im["bufferView"] for im in js.get("images", [])]; keep = hashlib.sha256()
    for i, v in enumerate(js["bufferViews"]):
        if i in img_views: continue
        keep.update(b[v["byteOffset"]: v["byteOffset"] + v["byteLength"]])
    pix = []
    for i in img_views:
        v = js["bufferViews"][i]; im = Image.open(io.BytesIO(b[v["byteOffset"]: v["byteOffset"] + v["byteLength"]])); pix.append(hashlib.sha256((im.mode + str(im.size)).encode() + im.tobytes()).hexdigest())
        v["byteOffset"] = 0; v["byteLength"] = 0
    js["buffers"][0]["byteLength"] = 0
    def rnd(x):
        if isinstance(x, float): return float("%.9g" % x)
        if isinstance(x, list): return [rnd(i) for i in x]
        if isinstance(x, dict): return {k: rnd(v) for k, v in x.items()}
        return x
    return dict(bin=keep.hexdigest(), json=hashlib.sha256(json.dumps(rnd(js), sort_keys=True, separators=(",", ":")).encode()).hexdigest(), images=pix)

def cli_json(*a):
    r = subprocess.run([cli, *a], capture_output=True, text=True); return json.loads(r.stdout)

def info_canon(i):                       # comparable subset of model info (ids are implementation specific)
    return dict(kind=i["kind"], skeleton=i["skeleton"], bones=[list(b) for b in i["bones"]], lods=i["lods"], missing=i["missing"], anims=sorted(a["name"] for a in i["anims"]),
                materials=[dict(slot=m["slot"], material=m["material"], textures=[[t["param"], t["name"], t["id"] is not None] for t in m["textures"]], scalars=m["scalars"], vectors=m["vectors"]) for m in i["materials"]])

def close(a, b):
    if isinstance(a, float) or isinstance(b, float):
        return isinstance(a, (int, float)) and isinstance(b, (int, float)) and abs(a - b) <= 1e-6 * max(1, abs(a), abs(b))
    if isinstance(a, dict): return isinstance(b, dict) and a.keys() == b.keys() and all(close(a[k], b[k]) for k in a)
    if isinstance(a, list): return isinstance(b, list) and len(a) == len(b) and all(close(x, y) for x, y in zip(a, b))
    return a == b

if "--make-golden" in sys.argv:
    tools = sys.argv[sys.argv.index("--make-golden") + 1]; sys.path.insert(0, tools); os.chdir(tempfile.gettempdir())
    import webviewer as W, ue4model as MD, time
    W.start_scan([os.path.abspath(folder)])
    while W.ST["scanning"]: time.sleep(.3)
    roots = [os.path.abspath(folder)]; idx = MD.build_index(roots); gt, gi, gv = {}, {}, {}; out = tempfile.mkdtemp()
    for a in W.ST["assets"]:
        key = "%s|%s|%s" % (a["rel"], a["name"], a["cls"])
        try: gv[key] = W.api_views(dict(id=a["id"]))
        except Exception as e: gv[key] = dict(error=str(e))
        if a["cat"] != "Models" or not a.get("x", 1): continue
        try:
            fp, info = MD.convert(a["path"], roots, idx, out, 0, True, True, lambda s: None); gt[key] = canon_tex(open(fp, "rb").read()); gt[key]["textured"] = info["textured"]; gt[key]["slots"] = info["slots"]
            gi[key] = info_canon(W.api_modelinfo(dict(id=a["id"])))
        except Exception as e: gt[key] = dict(error=str(e))
    for k in gv:
        for v in gv[k].get("views", []): pass
    json.dump(gt, open(os.path.join(gdir, "glb_textured_golden.json"), "w")); json.dump(gi, open(os.path.join(gdir, "modelinfo_golden.json"), "w")); json.dump(gv, open(os.path.join(gdir, "views_golden.json"), "w"))
    print("golden: textured GLB %d, model info %d, views %d" % (len(gt), len(gi), len(gv))); sys.exit(0)

gt = json.load(open(os.path.join(gdir, "glb_textured_golden.json"))); gi = json.load(open(os.path.join(gdir, "modelinfo_golden.json"))); gv = json.load(open(os.path.join(gdir, "views_golden.json")))
ok = bad = 0
def check(c, what):
    global ok, bad
    if c: ok += 1
    else: bad += 1; print("FAIL", what[:300])
out = tempfile.mkdtemp(); got = cli_json("glbtexall", folder, out)
for key, g in gt.items():
    x = got.get(key)
    if x is None or "error" in x or "error" in g: check(("error" in g) == (x is None or "error" in x), "textured GLB %s: %s vs %s" % (key, x, g)); continue
    c = canon_tex(open(x["file"], "rb").read())
    check(c["bin"] == g["bin"] and c["json"] == g["json"] and c["images"] == g["images"] and x["textured"] == g["textured"] and x["slots"] == g["slots"], "textured GLB %s bin=%s json=%s images=%s/%s" % (key, c["bin"] == g["bin"], c["json"] == g["json"], len(c["images"]), len(g["images"])))
mi = cli_json("modelinfoall", folder)
for key, g in gi.items():
    x = mi.get(key); check(x is not None and "error" not in x and close(info_canon(x), g), "modelinfo %s" % key)
vw = cli_json("viewsall", folder)
for key, g in gv.items():
    x = vw.get(key)
    if "error" in g: check(x is None or "error" in x, "views error parity %s" % key); continue
    check(x is not None and "error" not in x and close(x, g), "views %s: %s vs %s" % (key, json.dumps(x)[:150], json.dumps(g)[:150]))
print("textured GLB %d, model info %d, views %d compared" % (len(gt), len(gi), len(gv)))
print("PASSED %d  FAILED %d" % (ok, bad)); sys.exit(1 if bad else 0)
