#!/usr/bin/env python3
"""Data-free smoke test for CI (needs only the repo): date/time scanner vs golden, tick conversion, and the small test data in golden/testdata
(the real CH_Base skeleton + the NJ_Run animation): scan, ACL decode (bit-exact), skeleton / animation info.
usage: ci_smoke.py <uecore_cli> <golden dir>      (ACL decode is compared bit-exactly only for the default SSE build, set UECORE_SCALAR=1 to skip it)"""
import json, os, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from times_data import patterns, TICKS
cli, gold = sys.argv[1], sys.argv[2]; ok = bad = 0
def check(c, what):
    global ok, bad
    if c: ok += 1
    else: bad += 1; print("FAIL", what[:300])
def run(*a):
    r = subprocess.run([cli, *a], capture_output=True, text=True)
    try: return json.loads(r.stdout)
    except Exception: return {"error": r.stdout[:200] + r.stderr[:200]}
T = json.load(open(os.path.join(gold, "times_golden.json"))); A = json.load(open(os.path.join(gold, "anim_golden.json")))
pf = tempfile.mktemp(); open(pf, "w").write("\n".join(patterns()) + "\n"); got = run("scantext", pf)
check(len(got) == len(T["patterns"]), "pattern count")
for s, g, x in zip(patterns(), T["patterns"], got): check([[h["raw"], h["iso"], h["confidence"], h["kind"], h["note"], h["start"]] for h in x] == g, "pattern %r" % s)
for t, g in zip(TICKS, T["ticks"]): x = run("ticks", str(t)); check([x["iso"] or None, x["span"]] == [g[0] or None, g[1]], "ticks %d" % t)
td = os.path.join(gold, "testdata")
check(run("scan", td)["counts"] == {"Animations": 1, "Skeletons": 1}, "testdata scan counts")
if os.environ.get("UECORE_SCALAR") != "1":
    d = run("acldecode", td)
    for k, v in d.items():
        g = A["decode"].get(k); check(g is not None and v.get("sha256") == g["sha256"] and v.get("bones") == g["bones"] and v.get("samples") == g["samples"] and v.get("table") == g["table"], "acl decode %s" % k)
s = run("skelinfoall", td); key = [k for k in A["skel"] if k.startswith("CH_Base_SK_Skeleton")][0]
check(s[key]["bones"] == A["skel"][key]["bones"] and len(s[key]["bones"]) == 98 and len(s[key]["sockets"]) == 53, "skeleton info")
a = run("animinfoall", td); k2 = [k for k in a if "NJ_Run" in k][0]
check(a[k2]["frames"] == 17 and a[k2]["tracks"] == 61 and a[k2]["skeleton"] == "CH_Base_SK_Skeleton", "NJ_Run info")
print("smoke: passed %d failed %d" % (ok, bad)); sys.exit(1 if bad else 0)
