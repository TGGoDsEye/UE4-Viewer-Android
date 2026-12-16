#!/usr/bin/env python3
"""M6 test: ACL decode, skeleton / animation info and animated GLBs must equal the Python reference.
  python tests/anim_compare.py <uecore_cli> <unpack folder> <golden dir> [--make-golden <ue4tools dir>]
golden/testdata holds the user's CH_Base_SK_Skeleton (used for the 'real skeleton' path); the sample has no animation for that skeleton, so animations are
paired with CH_Base meshes anyway - the point is to exercise the track->bone-name mapping and the glTF channel writer, not the pose semantics."""
import hashlib, json, os, struct, subprocess, sys, tempfile
cli, folder, gdir = sys.argv[1], sys.argv[2], sys.argv[3]
testdata = os.path.join(gdir, "testdata"); roots = folder + ";" + testdata
SKEL_FILE = os.path.join(testdata, "CH_Base_SK_Skeleton.uasset")

def canon(glb):
    n = struct.unpack_from("<I", glb, 12)[0]; js = json.loads(glb[20:20 + n]); off = 20 + n; bn = struct.unpack_from("<I", glb, off)[0]; b = glb[off + 8: off + 8 + bn]
    js.get("asset", {}).pop("generator", None); js["buffers"][0]["byteLength"] = 0
    def rnd(x):
        if isinstance(x, float): return float("%.9g" % x)
        if isinstance(x, list): return [rnd(i) for i in x]
        if isinstance(x, dict): return {k: rnd(v) for k, v in x.items()}
        return x
    return [hashlib.sha256(b).hexdigest(), hashlib.sha256(json.dumps(rnd(js), sort_keys=True, separators=(",", ":")).encode()).hexdigest()]

def cli_json(*a):
    r = subprocess.run([cli, *a], capture_output=True, text=True)
    try: return json.loads(r.stdout)
    except Exception: return {"error": r.stdout[:200] + r.stderr[:200]}

def close(a, b, tol=2e-4):
    if isinstance(a, (int, float)) and isinstance(b, (int, float)) and not isinstance(a, bool): return abs(a - b) <= tol * max(1, abs(a), abs(b))
    if isinstance(a, dict): return isinstance(b, dict) and a.keys() == b.keys() and all(close(a[k], b[k], tol) for k in a)
    if isinstance(a, list): return isinstance(b, list) and len(a) == len(b) and all(close(x, y, tol) for x, y in zip(a, b))
    return a == b

def pairs(assets_meshes_by_skel, anims):                     # deterministic selection
    out = []
    ch = sorted(assets_meshes_by_skel.get("CH_Base_SK_Skeleton", []))[:3]; other = [n for k, v in sorted(assets_meshes_by_skel.items()) if k != "CH_Base_SK_Skeleton" for n in sorted(v)][:1]
    for an in sorted(anims):
        for m in ch + other: out += [(an, m, "fallback"), (an, m, "skeleton")]
    return out

if "--make-golden" in sys.argv:
    tools = sys.argv[sys.argv.index("--make-golden") + 1]; sys.path.insert(0, tools); os.chdir(tempfile.gettempdir())
    import webviewer as W, ue4tex as T, ue4anim as AN, ue4cfg, time
    cfg = ue4cfg.load(); tool = ue4cfg.acl_tool(cfg); assert tool, "acl_dump could not be built"
    W.start_scan([os.path.abspath(folder), os.path.abspath(testdata)])
    while W.ST["scanning"]: time.sleep(.3)
    G = dict(decode={}, skel={}, anim={}, glb={}); by_skel = {}; anims = {}; meshes = {}
    for a in W.ST["assets"]:
        key = "%s|%s|%s" % (a["rel"], a["name"], a["cls"])
        if a["cls"] == "AnimSequence":
            pk = T.Package(a["path"]); e = next(x for x in pk.exports if x.cls == "AnimSequence" and x.name == a["name"]); h, blob = AN.find_acl(pk, e); nb, ns, rate, f = AN.decode(blob, tool)
            G["decode"][key] = dict(bones=nb, samples=ns, rate=rate, sha256=hashlib.sha256(struct.pack("<%df" % len(f), *f)).hexdigest(), table=AN.read_track_table(pk, e)); anims[a["name"]] = a
            G["anim"][key] = W.api_animinfo(dict(id=a["id"])); G["anim"][key]["meshes"] = sorted(m["name"] for m in G["anim"][key]["meshes"])
        elif a["cls"] == "Skeleton":
            i = W.api_skelinfo(dict(id=a["id"])); G["skel"][key] = i
        elif a["cls"] == "SkeletalMesh":
            meshes[a["name"]] = a; by_skel.setdefault(W.skel_name(a) or "?", []).append(a["name"])
    out = tempfile.mkdtemp()
    for an, m, mode in pairs(by_skel, anims):
        fp = os.path.join(out, "x.glb")
        try:
            st = AN.write_animated_glb(meshes[m]["path"], anims[an]["path"], SKEL_FILE if mode == "skeleton" else None, tool, fp, 0)
            G["glb"]["%s|%s|%s" % (an, m, mode)] = dict(canon=canon(open(fp, "rb").read()), channels=st["channels"], skipped=len(st["skipped"]), frames=st["frames"])
        except Exception as ex: G["glb"]["%s|%s|%s" % (an, m, mode)] = dict(error=str(ex))
    json.dump(G, open(os.path.join(gdir, "anim_golden.json"), "w")); print("golden: decode %d, skeleton %d, anim info %d, animated glb %d" % tuple(len(G[k]) for k in ("decode", "skel", "anim", "glb"))); sys.exit(0)

G = json.load(open(os.path.join(gdir, "anim_golden.json"))); ok = bad = 0
def check(c, what):
    global ok, bad
    if c: ok += 1
    else: bad += 1; print("FAIL", what[:300])
dec = cli_json("acldecode", roots)
for k, g in G["decode"].items():
    x = dec.get(k, {}); check(x.get("sha256") == g["sha256"] and x.get("bones") == g["bones"] and x.get("samples") == g["samples"] and abs(x.get("rate", 0) - g["rate"]) < 1e-6 and x.get("table") == g["table"], "acl decode %s %s vs %s" % (k, x, g["sha256"][:12]))
si = cli_json("skelinfoall", roots)
for k, g in G["skel"].items():
    x = si.get(k)
    if not x or "error" in x: check(False, "skeleton %s: %s" % (k, x)); continue
    check(x["bones"] == g["bones"] and x["meshes"] == g["meshes"] and x["anims"] == g["anims"] and x["issues"] == g["issues"] and close(x["points"], g["points"]) and close(x["sockets"], g["sockets"]) and x["slot_groups"] == g["slot_groups"], "skeleton info %s" % k)
ai = cli_json("animinfoall", roots)
for k, g in G["anim"].items():
    x = ai.get(k)
    if not x or "error" in x: check(False, "anim info %s: %s" % (k, x)); continue
    check(x["name"] == g["name"] and x["skeleton"] == g["skeleton"] and x["frames"] == g["frames"] and close(x["length"], g["length"]) and sorted(m["name"] for m in x["meshes"]) == g["meshes"] and x["skeleton_asset"] == g["skeleton_asset"], "anim info %s: %s vs %s" % (k, x, g))
out = tempfile.mkdtemp()
for k, g in G["glb"].items():
    an, m, mode = k.split("|"); fp = os.path.join(out, "t.glb"); args = ["animglb", roots, an, m, "--out", fp] + (["--skeleton", SKEL_FILE] if mode == "skeleton" else ["--fallback"])
    x = cli_json(*args)
    if "error" in g or "error" in x: check(("error" in g) == ("error" in x), "animated glb %s: %s vs %s" % (k, x, g)); continue
    c = canon(open(fp, "rb").read()); check(c == g["canon"] and x["channels"] == g["channels"] and len(x["skipped"]) == g["skipped"] and x["frames"] == g["frames"], "animated glb %s bin=%s json=%s ch %s/%s" % (k, c[0] == g["canon"][0], c[1] == g["canon"][1], x.get("channels"), g["channels"]))
print("decode %d, skeletons %d, anim infos %d, animated GLBs %d compared" % tuple(len(G[k]) for k in ("decode", "skel", "anim", "glb"))); print("PASSED %d  FAILED %d" % (ok, bad)); sys.exit(1 if bad else 0)
