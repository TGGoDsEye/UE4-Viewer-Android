#!/usr/bin/env python3
"""GLB bit-exactness test for meshes.
  python tests/glb_compare.py <uecore_cli> <unpack folder> <golden dir> [--make-golden <ue4tools dir>]
Compares, for every mesh (LOD0, skinned for skeletal), the BIN chunk (sha256) and the canonical JSON chunk (floats rounded to 9 significant digits, generator removed)
against the Python reference (ue4mesh.py / ue4static.py)."""
import hashlib, json, os, struct, subprocess, sys, tempfile
cli, folder, gdir = sys.argv[1], sys.argv[2], sys.argv[3]

def canon(glb):
    n = struct.unpack_from("<I", glb, 12)[0]; js = json.loads(glb[20:20 + n]); off = 20 + n; bn = struct.unpack_from("<I", glb, off)[0]; binc = glb[off + 8: off + 8 + bn]
    js.get("asset", {}).pop("generator", None)
    def rnd(x):
        if isinstance(x, float): return float("%.9g" % x)
        if isinstance(x, list): return [rnd(i) for i in x]
        if isinstance(x, dict): return {k: rnd(v) for k, v in x.items()}
        return x
    return hashlib.sha256(binc).hexdigest(), hashlib.sha256(json.dumps(rnd(js), sort_keys=True, separators=(",", ":")).encode()).hexdigest(), len(binc)

def run_cli(out):
    r = subprocess.run([cli, "glball", folder, out], capture_output=True, text=True); return json.loads(r.stdout)

if "--make-golden" in sys.argv:
    tools = sys.argv[sys.argv.index("--make-golden") + 1]; sys.path.insert(0, tools)
    import ue4tex as T, ue4mesh as M, ue4static as S
    gold = {}
    for x in run_cli(tempfile.mkdtemp()):
        if "error" in x: continue
        pk = T.Package(os.path.join(folder, x["rel"])); e = next(e for e in pk.exports if e.name == x["name"] and e.cls == x["cls"]); fp = tempfile.mktemp(suffix=".glb")
        if x["cls"] == "SkeletalMesh": M.write_glb(M.parse_skeletal_mesh(pk, e), 0, fp, True)
        else: S.write_glb(S.parse_static_mesh(pk, e), 0, fp, S.material_names(pk))
        b, j, n = canon(open(fp, "rb").read()); os.remove(fp); gold["%s|%s|%s" % (x["rel"], x["name"], x["cls"])] = dict(bin_sha256=b, json_sha256=j, bin_bytes=n, lod0=x["lod0"])
    json.dump(gold, open(os.path.join(gdir, "glb_golden.json"), "w")); print("golden GLB hashes:", len(gold)); sys.exit(0)

gold = json.load(open(os.path.join(gdir, "glb_golden.json"))); out = tempfile.mkdtemp(); got = run_cli(out); ok = bad = 0
for x in got:
    key = "%s|%s|%s" % (x["rel"], x["name"], x["cls"]); g = gold.get(key)
    if g is None: print("not in golden:", key); bad += 1; continue
    if "error" in x: print("ERROR", key, x["error"]); bad += 1; continue
    b, j, n = canon(open(x["file"], "rb").read())
    if b == g["bin_sha256"] and j == g["json_sha256"]: ok += 1
    else: bad += 1; print("DIFF", key, "bin" if b != g["bin_sha256"] else "", "json" if j != g["json_sha256"] else "", n, g["bin_bytes"])
print("meshes GLB-identical to the Python reference: %d  different: %d  (golden %d)" % (ok, bad, len(gold))); sys.exit(1 if bad or ok != len(gold) else 0)
