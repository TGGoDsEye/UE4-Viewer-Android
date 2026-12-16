#!/usr/bin/env python3
"""Date/time finder + text view must equal the Python reference (ue4tools/uetimes.py, webviewer.api_text).
  python tests/times_compare.py <uecore_cli> <unpack folder> <golden dir> [--make-golden <ue4tools dir>]
Parts: (1) 2000+ generated strings through the text scanner (differential test), (2) tick conversion, (3) every file of the folder (strings -> dates),
(4) deep numeric scan on a fixed subset of files, (5) text view / locres decode of every text-like file."""
import hashlib, json, os, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from times_data import patterns, TICKS
cli, folder, gdir = sys.argv[1], sys.argv[2], sys.argv[3]

def cli_json(*a):
    r = subprocess.run([cli, *a], capture_output=True, text=True)
    try: return json.loads(r.stdout)
    except Exception: return {"error": r.stdout[:200] + r.stderr[:200]}

def norm(h): return [h["raw"], h["iso"], h["confidence"], h["kind"], h["note"], h["start"]]
def hnorm(h): return [h["kind"], h["confidence"], h["offset"], h["raw"], h["iso"], h["note"], h["context"]]
def deep_files(): return sorted(os.listdir(folder))[::97][:20]

if "--make-golden" in sys.argv:
    tools = sys.argv[sys.argv.index("--make-golden") + 1]; sys.path.insert(0, tools); os.chdir(tempfile.gettempdir())
    import uetimes as U, webviewer as W, time
    G = dict(patterns=[[norm(h) for h in U.scan_text(s)] for s in patterns()], ticks=[[U.ticks_to_iso(t), U.span_to_text(t)] for t in TICKS], files={}, deep={}, text={})
    for f in sorted(os.listdir(folder)):
        hits, tr = U.scan_bytes(open(os.path.join(folder, f), "rb").read(), False)
        if hits: G["files"][f] = dict(hits=[hnorm(h) for h in hits], truncated=tr)
    for f in deep_files():
        hits, tr = U.scan_bytes(open(os.path.join(folder, f), "rb").read(), True); G["deep"][f] = dict(hits=[hnorm(h) for h in hits], truncated=tr)
    W.start_scan([os.path.abspath(folder)])
    while W.ST["scanning"]: time.sleep(.3)
    for a in W.ST["assets"]:
        if a["cat"] == "Files":
            t = W.api_text(dict(id=a["id"])); G["text"][a["name"]] = dict(kind=t["kind"], sha256=hashlib.sha256(t["text"].encode("utf-8", "surrogatepass")).hexdigest(), bytes=len(t["text"].encode("utf-8", "surrogatepass")))
    json.dump(G, open(os.path.join(gdir, "times_golden.json"), "w"))
    print("golden: %d patterns, %d files with dates, %d deep files, %d text files" % (len(G["patterns"]), len(G["files"]), len(G["deep"]), len(G["text"]))); sys.exit(0)

G = json.load(open(os.path.join(gdir, "times_golden.json"))); ok = bad = 0
def check(c, what):
    global ok, bad
    if c: ok += 1
    else: bad += 1; print("FAIL", what[:300])
pf = tempfile.mktemp(); open(pf, "w").write("\n".join(patterns()) + "\n")
got = cli_json("scantext", pf)
check(len(got) == len(G["patterns"]), "pattern count %d vs %d" % (len(got), len(G["patterns"])))
for s, g, x in zip(patterns(), G["patterns"], got):
    check([[h["raw"], h["iso"], h["confidence"], h["kind"], h["note"], h["start"]] for h in x] == g, "pattern %r: %s vs %s" % (s, x, g))
for t, g in zip(TICKS, G["ticks"]):
    x = cli_json("ticks", str(t)); check([x["iso"] or None, x["span"]] == [g[0] or None, g[1]], "ticks %d: %s vs %s" % (t, x, g))
files = cli_json("timesall", folder)
check(set(files) == set(G["files"]), "files with dates differ: %s vs %s" % (sorted(files), sorted(G["files"])))
for f, g in G["files"].items():
    x = files.get(f); check(x is not None and [hnorm(h) for h in x["hits"]] == g["hits"] and x["truncated"] == g["truncated"], "file hits %s" % f)
dfs = list(G["deep"]); deep = cli_json("timesall", folder, "--deep", ",".join(dfs))
for f, g in G["deep"].items():
    x = deep.get(f); check(x is not None and [hnorm(h) for h in x["hits"]] == g["hits"] and x["truncated"] == g["truncated"], "deep hits %s (%d vs %d)" % (f, len((x or {"hits": []})["hits"]), len(g["hits"])))
tx = cli_json("textall", folder)
for f, g in G["text"].items():
    x = tx.get(f); check(x is not None and x.get("kind") == g["kind"] and x.get("sha256") == g["sha256"] and x.get("bytes") == g["bytes"], "text view %s: %s vs %s" % (f, x, g))
print("%d patterns, %d tick values, %d dated files, %d deep files, %d text views compared" % (len(G["patterns"]), len(TICKS), len(G["files"]), len(G["deep"]), len(G["text"]))); print("PASSED %d  FAILED %d" % (ok, bad)); sys.exit(1 if bad else 0)
