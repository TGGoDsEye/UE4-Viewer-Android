#!/usr/bin/env python3
"""Golden tests: the C++ core must reproduce the Python reference (ue4tools) on the real sample.
usage: python tests/run_golden.py <build/uecore_cli> <unpack folder> <golden dir> [--png]"""
import json, subprocess, sys, os, hashlib
cli, folder, gdir = sys.argv[1], sys.argv[2], sys.argv[3]
def run(*a):
    r = subprocess.run([cli, *a], capture_output=True, text=True)
    try: return json.loads(r.stdout)
    except Exception: return {"error": "bad output: " + r.stdout[:200] + r.stderr[:200]}
fails = []; passed = 0
def check(ok, what):
    global passed
    if ok: passed += 1
    else: fails.append(what); print("FAIL", what[:300])

# 1. catalog counts
g = json.load(open(os.path.join(gdir, "catalog_counts.json")))["counts"]; s = run("scan", folder)
check(s["counts"] == g, "scan counts %s != %s" % (s["counts"], g))
check(s["unreadable"]["zstd"] + s["unreadable"]["other"] == 42, "unreadable headers %s" % s["unreadable"])

# 2. smart filter (ue4clean.summary)
for _p in (("..", "..", "pkg", "ue4tools"), ("..", "..", "reference", "ue4tools")): sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), *_p))
try:
    import ue4clean as CL
    py = CL.summary(CL.classify([folder])); c = run("classify", folder)
    check(py == c, "classify %s != %s" % (c, py))
except ImportError: print("(python reference not importable, skip classify)")

# 3. audit: same classes, export counts, property sets, issues, native payload stats
a = json.load(open(os.path.join(gdir, "audit.json"))); c = run("audit", folder)
check(set(a["classes"]) == set(c["classes"]), "audit class set differs: only py %s / only cpp %s" % (set(a["classes"]) - set(c["classes"]), set(c["classes"]) - set(a["classes"])))
KEPT = {"Texture2D", "PaperSprite", "SkeletalMesh", "StaticMesh", "MaterialInstanceConstant", "Material", "Skeleton", "SkeletalMeshSocket", "AnimSequence", "BodySetup"}
for cls, v in a["classes"].items():
    w = c["classes"].get(cls)
    if not w: continue
    check(v["exports"] == w["exports"], "audit %s exports %s != %s" % (cls, w["exports"], v["exports"]))
    if cls not in KEPT: continue            # unused classes (widgets, blueprints...) hold structures the reader does not model: garbage-in, garbage-out
    check(set(v["props"]) == set(w["props"]), "audit %s props differ %s" % (cls, set(v["props"]) ^ set(w["props"])))
    check(v["native_bytes"] == w["native_bytes"], "audit %s native %s != %s" % (cls, w["native_bytes"], v["native_bytes"]))
    check(sum(v["issues"].values()) == sum(w["issues"].values()), "audit %s issue count %s != %s" % (cls, w["issues"], v["issues"]))   # message text may differ, the count may not
check(sum(a["unreadable"].values()) == sum(c["unreadable"].values()), "audit unreadable %s != %s" % (c["unreadable"], a["unreadable"]))

# 4. textures + sprites: decoded RGBA must be bit-identical (sha256 of RGBA bytes) incl. normal-map Z fix
gold = json.load(open(os.path.join(gdir, "golden.json"))); n_tex = 0
for name, r in gold.items():
    if "rgba_sha256" not in r: continue
    t = run("tex", folder, name); n_tex += 1
    check("error" not in t and t["sha256"] == r["rgba_sha256"] and [t["w"], t["h"]] == r["decoded_size"], "tex %s: %s vs %s %s" % (name, t.get("sha256", t.get("error"))[:16], r["rgba_sha256"][:16], r["decoded_size"]))
    if r.get("cls") == "Texture2D":
        i = run("texinfo", folder, name); gi = r["info"]
        check(i.get("format") == gi["format"] and [i.get("w"), i.get("h")] == [gi["w"], gi["h"]] and i.get("mips") == gi["mips"] and i.get("auto_nz") == gi["auto_nz"], "texinfo %s" % name)
        pg = {k: v for k, v in gi["props"].items() if not (isinstance(v, str) and v.startswith("<"))}
        check(all(i["props"].get(k) == v for k, v in pg.items()), "texinfo props %s: %s vs %s" % (name, i.get("props"), pg))
# 4b. ALL textures + sprites of the folder, bit-exact against the Python reference
ref = json.load(open(os.path.join(gdir, "tex_hashes.json"))); got = {(x["rel"], x["name"], x["cls"]): x for x in run("texall", folder)}
bad = [k for k, v in ref.items() if False]
nref = 0
for key, v in ref.items():
    rel, name, cls = key.split("|"); x = got.get((rel, name, cls)); nref += 1
    check(x is not None and ((("error" in v) == ("error" in x)) and (("error" in v) or x["sha256"] == v["sha256"])), "texall %s %s: %s vs %s" % (cls, name, (x or {}).get("sha256", (x or {}).get("error")), v.get("sha256", v.get("error"))))
print("all textures + sprites compared bit-exact:", nref)
# extra: every texture in the folder decodes (no crash) incl. crunched / R11
allfail = [x["name"] for x in s["assets"] if x["cls"] == "Texture2D" and x["x"] and "error" in run("tex", folder, x["name"])]
check(allfail == [], "textures that failed to decode: %s" % allfail)
print("textures/sprites compared with golden:", n_tex)
print("PASSED %d  FAILED %d" % (passed, len(fails))); sys.exit(1 if fails else 0)
