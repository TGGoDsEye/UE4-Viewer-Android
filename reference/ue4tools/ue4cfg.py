#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
ue4cfg.py - shared settings + auto-detection for all ue4 tools (no command line arguments needed)

settings.json (created next to the scripts on first run) - every key is optional:
{
  "input_roots": [],            # folders with unpacked .uasset/.uexp files. EMPTY = auto-detect (see below)
  "output_dir": "ue4_out",      # relative paths are created inside the folder you run the tool from
  "lod": 0,                     # LOD used for GLB export
  "mip": 0,                     # texture mip to export (0 = biggest)
  "all_mips": false,            # export every mip as name_mipN.png
  "image_format": "png",        # png | tga | webp | bmp
  "fix_normal_z": true,         # rebuild Z of normal maps when embedding into GLB
  "export": { "textures": true, "models": true, "animations": true, "animated_glb": true, "sprites": true, "materials": true },
  "auto_extract_zip": true,     # zips that contain .uasset files are unpacked automatically
  "auto_install_deps": true,    # pip install pillow / texture2ddecoder if missing
  "acl": { "auto_build": true, "version": "v1.2.1", "path": "" }   # animation helper (built from official ACL source)
}
AUTO-DETECT of input folders (when input_roots is empty), in this order:
  current folder, folder of the scripts, ~/storage/downloads, ~/storage/shared/Download, /sdcard/Download,
  /storage/emulated/0/Download, ~/Download(s)  ->  every sub folder (or zip) that contains .uasset/.umap files
"""
import os, sys, json, shutil, subprocess, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
SETTINGS_FILE = os.path.join(HERE, "settings.json")
DEFAULTS = {
    "input_roots": [], "output_dir": "ue4_out", "lod": 0, "mip": 0, "all_mips": False, "image_format": "png", "fix_normal_z": True,
    "export": {"textures": True, "models": True, "animations": True, "animated_glb": True, "sprites": True, "materials": True},
    "auto_extract_zip": True, "auto_install_deps": True, "acl": {"auto_build": True, "version": "v1.2.1", "path": ""},
}
SKIP_DIRS = {"android", "dcim", "pictures", "music", "movies", "alarms", "notifications", "ringtones", "podcasts", "__pycache__", "_acl"}

def _merge(base, over):
    out = dict(base)
    for k, v in over.items():
        out[k] = _merge(base[k], v) if isinstance(v, dict) and isinstance(base.get(k), dict) else v
    return out

def load():
    cfg = DEFAULTS
    if os.path.exists(SETTINGS_FILE):
        try: cfg = _merge(DEFAULTS, json.load(open(SETTINGS_FILE)))
        except Exception as e: print("[settings] settings.json unreadable (%s) - using defaults" % e)
    else:
        try: json.dump(DEFAULTS, open(SETTINGS_FILE, "w"), indent=2); print("[settings] created", SETTINGS_FILE)
        except Exception: pass
    return cfg

def ensure_deps(cfg):
    need = []
    for mod, pkg in (("PIL", "pillow"), ("texture2ddecoder", "texture2ddecoder")):
        try: __import__(mod)
        except ImportError: need.append(pkg)
    if not need: return True
    if not cfg.get("auto_install_deps", True):
        print("missing python packages: %s  ->  pip install %s" % (need, " ".join(need))); return False
    print("[deps] installing:", " ".join(need))
    r = subprocess.run([sys.executable, "-m", "pip", "install", "-q"] + need, capture_output=True, text=True)
    if r.returncode:
        r = subprocess.run([sys.executable, "-m", "pip", "install", "-q", "--break-system-packages"] + need, capture_output=True, text=True)
    if r.returncode:
        print("[deps] pip failed. Termux: pkg install python-pillow  then  pip install texture2ddecoder\n", r.stderr[-300:]); return False
    return True

def _candidates():
    home = os.path.expanduser("~")
    c = [os.getcwd(), HERE, os.path.join(home, "storage", "downloads"), os.path.join(home, "storage", "shared", "Download"),
         "/sdcard/Download", "/storage/emulated/0/Download", os.path.join(home, "Download"), os.path.join(home, "Downloads")]
    seen, out = set(), []
    for p in c:
        rp = os.path.realpath(p)
        if os.path.isdir(rp) and rp not in seen: seen.add(rp); out.append(rp)
    return out

def _has_assets(path, limit=200000):
    n = 0
    for r, ds, fs in os.walk(path):
        ds[:] = [d for d in ds if d.lower() not in SKIP_DIRS and not d.startswith(".")]
        for f in fs:
            if f.lower().endswith((".uasset", ".umap")): return True
        n += len(fs)
        if n > limit: return False
    return False

def extract_zips(cfg, out_dir):
    """unzip every zip (in the candidate folders) that contains .uasset files -> <out>/_unzipped/<zipname>"""
    done = []
    for cand in _candidates():
        try: names = os.listdir(cand)
        except Exception: continue
        for n in names:
            if not n.lower().endswith(".zip"): continue
            zp = os.path.join(cand, n)
            try:
                with zipfile.ZipFile(zp) as z:
                    if not any(x.lower().endswith((".uasset", ".umap")) for x in z.namelist()): continue
                    dst = os.path.join(out_dir, "_unzipped", os.path.splitext(n)[0])
                    if not os.path.isdir(dst):
                        print("[zip] extracting", zp, "->", dst); z.extractall(dst)
                    done.append(dst)
            except Exception as e: print("[zip] skipped %s: %s" % (zp, e))
    return done

def input_roots(cfg, out_dir):
    if cfg.get("input_roots"):
        return [os.path.abspath(os.path.expanduser(p)) for p in cfg["input_roots"] if os.path.isdir(os.path.expanduser(p))]
    roots = []
    if cfg.get("auto_extract_zip", True): roots += extract_zips(cfg, out_dir)
    outabs = os.path.abspath(out_dir)
    for cand in _candidates():
        try: names = sorted(os.listdir(cand))
        except Exception: continue
        direct = any(n.lower().endswith((".uasset", ".umap")) for n in names)
        if direct: roots.append(cand); continue
        for n in names:
            p = os.path.join(cand, n)
            if n.lower() in SKIP_DIRS or n.startswith(".") or not os.path.isdir(p) or os.path.abspath(p) == outabs or n == "_unzipped": continue
            if _has_assets(p): roots.append(p)
    out, seen = [], set(); unz = os.path.join(outabs, "_unzipped") + os.sep
    for r in roots:
        rp = os.path.realpath(r)
        if rp in seen: continue
        if (rp + os.sep).startswith(outabs + os.sep) and not (rp + os.sep).startswith(unz): continue   # skip our own output
        seen.add(rp); out.append(rp)
    return out

def acl_tool(cfg):
    """path of the compiled acl_dump helper; builds it from the official ACL source when missing"""
    for c in (cfg["acl"].get("path"), os.environ.get("ACL_DUMP"), os.path.join(HERE, "acl_dump"), shutil.which("acl_dump")):
        if c and os.path.isfile(c): return c
    if not cfg["acl"].get("auto_build", True): return None
    cxx = shutil.which("clang++") or shutil.which("g++") or shutil.which("c++")
    git = shutil.which("git"); src = os.path.join(HERE, "acl_dump.cpp")
    if not (cxx and git and os.path.exists(src)):
        print("[acl] cannot auto-build (need git + clang++/g++). Termux: pkg install clang git"); return None
    acl = os.path.join(HERE, "_acl")
    try:
        if not os.path.isdir(os.path.join(acl, "includes")):
            print("[acl] downloading ACL %s ..." % cfg["acl"]["version"])
            r = subprocess.run([git, "clone", "--depth", "1", "--branch", cfg["acl"]["version"], "https://github.com/nfrechette/acl.git", acl], capture_output=True, text=True)
            if r.returncode: print("[acl] git clone failed:", r.stderr[-200:]); return None
        exe = os.path.join(HERE, "acl_dump")
        print("[acl] compiling helper ...")
        r = subprocess.run([cxx, "-std=c++11", "-O2", "-I", os.path.join(acl, "includes"), src, "-o", exe], capture_output=True, text=True)
        if r.returncode: print("[acl] compile failed:", r.stderr[-400:]); return None
        return exe
    except Exception as e:
        print("[acl] auto-build error:", e); return None

def out_dir(cfg, sub=None):
    d = os.path.abspath(os.path.expanduser(cfg["output_dir"]))
    return os.path.join(d, sub) if sub else d
