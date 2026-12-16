#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""golden.py <unpacked folder> <out dir> - dump reference results (the oracle) that a ported engine (C++/Kotlin) must reproduce:
per asset class a few assets -> info/views/missing JSON, sha256 of decoded RGBA pixels, GLB vertex/triangle/joint counts, audio wem info."""
import os, sys, json, time, hashlib, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import webviewer as W, ue4tex as T
from PIL import Image

def glb_stats(fp):
    b = open(fp, "rb").read(); n = struct.unpack_from("<I", b, 12)[0]; j = json.loads(b[20:20 + n])
    return dict(bytes=len(b), meshes=len(j.get("meshes", [])), nodes=len(j.get("nodes", [])), skins=len(j.get("skins", [])), animations=len(j.get("animations", [])), materials=len(j.get("materials", [])), images=len(j.get("images", [])),
                prims=[dict(attr=sorted(p["attributes"]), count=j["accessors"][p["attributes"]["POSITION"]]["count"]) for m in j.get("meshes", []) for p in m["primitives"]][:8])

def main():
    folder, out = sys.argv[1], sys.argv[2]; os.makedirs(out, exist_ok=True)
    W.start_scan([os.path.abspath(folder)])
    while W.ST["scanning"]: time.sleep(.3)
    res = {}; per = {}
    for a in W.ST["assets"]: per.setdefault(a["cls"], []).append(a)
    for cls, items in sorted(per.items()):
        for a in items[:4]:
            r = dict(cls=cls, size=a["size"], views=W.api_views(dict(id=a["id"])))
            try:
                if a["cat"] == "Models": r["info"] = W.api_modelinfo(dict(id=a["id"])); r["glb"] = glb_stats(W.api_model(dict(id=a["id"]))[1])
                elif a["cls"] == "Texture2D":
                    r["info"] = W.api_texinfo(dict(id=a["id"])); im = Image.open(W.api_tex(dict(id=a["id"]))[1]).convert("RGBA"); r["rgba_sha256"] = hashlib.sha256(im.tobytes()).hexdigest(); r["decoded_size"] = im.size
                elif cls == "PaperSprite": im = Image.open(W.api_tex(dict(id=a["id"]))[1]).convert("RGBA"); r["rgba_sha256"] = hashlib.sha256(im.tobytes()).hexdigest(); r["decoded_size"] = im.size
                elif a["cat"] == "Skeletons": r["info"] = W.api_skelinfo(dict(id=a["id"]))
                elif a["cat"] == "Animations": r["info"] = W.api_animinfo(dict(id=a["id"]))
                elif a["cls"] == "bnk" or a["cls"] == "wem": r["info"] = W.api_audioinfo(dict(id=a["id"])); r["info"]["items"] = r["info"]["items"][:5]
                elif a["cat"] == "Files": r["info"] = dict(W.api_text(dict(id=a["id"])), text=W.api_text(dict(id=a["id"]))["text"][:200])
            except Exception as e: r["error"] = "%s: %s" % (type(e).__name__, e)
            res[a["name"]] = r
    json.dump(res, open(os.path.join(out, "golden.json"), "w"), indent=1, default=str)
    json.dump(W.api_clean({}) if False else dict(counts=W.api_status({})["counts"]), open(os.path.join(out, "catalog_counts.json"), "w"))
    print("golden:", len(res), "assets ->", out)

if __name__ == "__main__":
    main()
