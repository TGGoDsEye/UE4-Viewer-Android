#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
ue4audit.py - byte accounting over a whole unpack folder.
For every export of every readable package it reads the tagged properties (ue4props) and reports
  * property types / names seen per class                 (what information each class carries)
  * issues: tag size mismatches, unknown property types   (= structure not understood yet)
  * native payload size after the tagged properties       (mesh / texture / animation data that the class parsers must consume)
Run until `issues` is empty and no new (class, property, type) combinations show up = the structure repeats.
Usage: python ue4audit.py <folder> [--json out.json]
"""
import os, sys, json, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ue4tex as T, ue4props as P

def audit(folder):
    cls = collections.defaultdict(lambda: dict(n=0, props=collections.Counter(), native=[], issues=collections.Counter()))
    unreadable = collections.Counter()
    for r, _, fs in os.walk(folder):
        for f in sorted(fs):
            if not f.lower().endswith((".uasset", ".umap")): continue
            p = os.path.join(r, f)
            try: pk = T.Package(p)
            except Exception as e:
                b = open(p, "rb").read(4); unreadable["zstd+dict header" if b == bytes.fromhex("28b52ffd") else "encrypted/other header"] += 1; continue
            for e in pk.exports:
                try: d = P.dump_export(pk, e)
                except Exception as ex: cls[e.cls]["issues"]["EXC " + str(ex)[:60]] += 1; continue
                c = cls[e.cls]; c["n"] += 1; c["native"].append(d["native_size"])
                for k, v in d["props"].items(): c["props"][k.split("[")[0]] += 1
                for i in d["issues"]: c["issues"][i.split(" consumed")[0][:80]] += 1
    return cls, unreadable

def main():
    ap = sys.argv[1:]; folder = ap[0]; cls, un = audit(folder)
    out = {}
    for c, v in sorted(cls.items(), key=lambda kv: -kv[1]["n"]):
        nat = v["native"]; out[c] = dict(exports=v["n"], props=dict(v["props"]), native_bytes=dict(min=min(nat), max=max(nat), nonzero=sum(1 for x in nat if x > 4)), issues=dict(v["issues"]))
        print("%-34s n=%-4d props=%-3d native>4B=%-4d issues=%d" % (c, v["n"], len(v["props"]), out[c]["native_bytes"]["nonzero"], sum(v["issues"].values())))
        for i, k in list(v["issues"].items())[:4]: print("      !", i, k)
    print("unreadable headers:", dict(un))
    if "--json" in ap: json.dump(dict(classes=out, unreadable=dict(un)), open(ap[ap.index("--json") + 1], "w"), indent=1)

if __name__ == "__main__":
    main()
