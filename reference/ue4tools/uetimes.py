#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
uetimes.py - find dates / times inside ANY file (.uasset .uexp .ubulk .uptnl .locres .json .txt .ini .lua ...).
Sources (confidence):
  filesystem   modified / created time of the files                              certain
  property     DateTime / Timespan struct properties of a package (typed)         high
  string       dates written as text in the data (ASCII or UTF-16 strings):
               2024-03-17 12:30:45 | 2024/03/17 | 17.03.2024 | 20240317_123045 | 17 Mar 2024 | March 17, 2024 | 2024.03.17-12.30.45
               separated forms = high, compact digits = medium, time-only (12:30:45) = low
  numeric      (only with deep=True) aligned 32-bit unix seconds / 64-bit unix ms / .NET ticks in 2005..2035  low (random data matches ~2% of words)
Hand written scanner (no regex) so the C++ port (uecore/datetime.cpp) behaves identically.
"""
import os, sys, struct, datetime, threading
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

MONTHS = ["jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"]
FULL = ["january", "february", "march", "april", "may", "june", "july", "august", "september", "october", "november", "december"]
MIN_YEAR, MAX_YEAR = 1990, 2099
MAX_HITS_PER_SOURCE = 500
TICKS_UNIX = 621355968000000000

def dim(y, m): return [31, 29 if (y % 4 == 0 and (y % 100 != 0 or y % 400 == 0)) else 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31][m - 1]
def valid_date(y, m, d): return MIN_YEAR <= y <= MAX_YEAR and 1 <= m <= 12 and 1 <= d <= dim(y, m)
def isd(s, i): return 0 <= i < len(s) and "0" <= s[i] <= "9"
def isa(s, i): return 0 <= i < len(s) and s[i].isascii() and s[i].isalpha()
def num(s, i, n):
    """n digits at i -> int or None"""
    if i < 0 or i + n > len(s) or not all(isd(s, i + k) for k in range(n)): return None
    return int(s[i:i + n])

def parse_time(s, i):
    """HH:MM[:SS[.fff]] or HH.MM.SS at i (separator ':' or '.'; '.' only if a seconds field follows). -> (end, (h,m,sec,frac), tz_text) or None"""
    h = num(s, i, 2)
    if h is None or h > 23 or i + 5 > len(s): return None
    sep = s[i + 2]
    if sep not in ":.": return None
    m = num(s, i + 3, 2)
    if m is None or m > 59: return None
    j = i + 5; sec = None; frac = ""
    if j < len(s) and s[j] == sep:
        sv = num(s, j + 1, 2)
        if sv is not None and sv <= 59:
            sec = sv; j += 3
            if j < len(s) and s[j] in ".,":
                k = j + 1
                while isd(s, k): k += 1
                if k > j + 1: frac = s[j + 1:k]; j = k
    if sep == "." and sec is None: return None          # 12.30 alone is not a time
    tz = ""
    if j < len(s) and s[j] == "Z" and not isa(s, j + 1): tz = "Z"; j += 1
    else:
        k = j
        while k < len(s) and s[k] == " ": k += 1
        if s[k:k + 3] in ("UTC", "GMT") and not isa(s, k + 3): tz = "Z"; j = k + 3
        elif k < len(s) and s[k] in "+-" and num(s, k + 1, 2) is not None and num(s, k + 1, 2) <= 14:
            if k + 3 < len(s) and s[k + 3] == ":" and num(s, k + 4, 2) is not None: tz = s[k:k + 6]; j = k + 6
            elif num(s, k + 3, 2) is not None and not isd(s, k + 5): tz = s[k:k + 5]; j = k + 5
    return j, (h, m, sec if sec is not None else 0, frac, sec is not None), tz

def iso(y, mo, d, t=None, tz=""):
    out = "%04d-%02d-%02d" % (y, mo, d)
    if t:
        out += "T%02d:%02d:%02d" % (t[0], t[1], t[2]) + ("." + t[3] if t[3] else "") + (tz if tz else "")
    return out

def time_after(s, j):
    """optional time directly after a date: separators ' ', 'T', '_', '-' (one) then a time. -> (end, time, tz) or (j, None, '')"""
    for k in (j, j + 1):
        if k > j and not (j < len(s) and s[j] in " T_-t"): break
        if k == j and j < len(s) and s[j] in " T_-t": continue
        r = parse_time(s, k)
        if r: return r
    return j, None, ""

def compact_time(s, j):
    """HHMMSS or HHMM after a compact date (optionally separated by _ - T or space)"""
    k = j + 1 if j < len(s) and s[j] in "_-T " else j
    h, m = num(s, k, 2), num(s, k + 2, 2)
    if h is None or m is None or h > 23 or m > 59: return j, None
    sec = num(s, k + 4, 2)
    if sec is not None and sec <= 59 and not isd(s, k + 6): return k + 6, (h, m, sec, "", True)
    if not isd(s, k + 4): return k + 4, (h, m, 0, "", False)
    return j, None

def scan_text(s):
    """-> list of dict(kind, confidence, start, raw, iso, note)"""
    hits = []; n = len(s); i = 0
    def add(kind, conf, a, b, iso_, note=""):
        hits.append(dict(kind=kind, confidence=conf, start=a, raw=s[a:b], iso=iso_, note=note))
    while i < n:
        c = s[i]
        if not isd(s, i):
            if isa(s, i) and (i == 0 or not isa(s, i - 1)):            # month names
                low = s[i:i + 9].lower(); mi = -1; ml = 0
                for k in range(12):
                    if low.startswith(FULL[k]) and not isa(s, i + len(FULL[k])): mi, ml = k, len(FULL[k]); break
                if mi < 0:
                    for k in range(12):
                        if low.startswith(MONTHS[k]) and not isa(s, i + 3): mi, ml = k, 3; break
                if mi >= 0:
                    j = i + ml
                    if j < n and s[j] == ".": j += 1
                    while j < n and s[j] == " ": j += 1
                    d = num(s, j, 2) if num(s, j, 2) is not None else num(s, j, 1)       # "Mar 17, 2024"
                    dl = 2 if num(s, j, 2) is not None else 1
                    if d is not None and not isd(s, j + dl):
                        k = j + dl
                        if s[k:k + 2] in ("st", "nd", "rd", "th"): k += 2
                        if k < n and s[k] == ",": k += 1
                        while k < n and s[k] == " ": k += 1
                        y = num(s, k, 4)
                        if y is not None and not isd(s, k + 4) and valid_date(y, mi + 1, d):
                            e, t, tz = time_after(s, k + 4); add("date", "high", i, e, iso(y, mi + 1, d, t, tz), "month name"); i = e; continue
            i += 1; continue
        if i > 0 and (isd(s, i - 1)): i += 1; continue                   # digits inside a longer number
        # ---- YYYY sep MM sep DD
        y = num(s, i, 4)
        if y is not None and i + 4 < n and s[i + 4] in "-/.":
            sep = s[i + 4]; mo = num(s, i + 5, 2); d = num(s, i + 8, 2) if (i + 7 < n and s[i + 7] == sep) else None
            if mo is not None and d is not None and not isd(s, i + 10) and valid_date(y, mo, d):
                e, t, tz = time_after(s, i + 10); add("date", "high", i, e, iso(y, mo, d, t, tz)); i = e; continue
        # ---- DD sep MM sep YYYY
        a = num(s, i, 2)
        if a is not None and i + 2 < n and s[i + 2] in "-/.":
            sep = s[i + 2]; b = num(s, i + 3, 2); y2 = num(s, i + 6, 4) if (i + 5 < n and s[i + 5] == sep) else None
            if b is not None and y2 is not None and not isd(s, i + 10) and MIN_YEAR <= y2 <= MAX_YEAR:
                if a > 12 and b <= 12 and valid_date(y2, b, a): iso_, note = iso(y2, b, a), "day first"
                elif b > 12 and a <= 12 and valid_date(y2, a, b): iso_, note = iso(y2, a, b), "month first"
                elif a <= 12 and b <= 12 and valid_date(y2, b, a) and valid_date(y2, a, b): iso_, note = None, "ambiguous: DD/MM or MM/DD"
                else: iso_, note = None, ""
                if iso_ is not None or note.startswith("ambiguous"):
                    e, t, tz = time_after(s, i + 10)
                    if t and iso_: iso_ = iso_ + "T%02d:%02d:%02d" % (t[0], t[1], t[2]) + ("." + t[3] if t[3] else "") + tz
                    add("date", "high", i, e, iso_, note); i = e; continue
        # ---- 17 Mar 2024
        d1 = num(s, i, 2) if num(s, i, 2) is not None else num(s, i, 1)
        if d1 is not None:
            dl = 2 if num(s, i, 2) is not None else 1; j = i + dl
            if s[j:j + 2] in ("st", "nd", "rd", "th"): j += 2
            while j < n and s[j] in " -": j += 1
            low = s[j:j + 9].lower(); mi = -1; ml = 0
            for k in range(12):
                if low.startswith(FULL[k]) and not isa(s, j + len(FULL[k])): mi, ml = k, len(FULL[k]); break
            if mi < 0:
                for k in range(12):
                    if low.startswith(MONTHS[k]) and not isa(s, j + 3): mi, ml = k, 3; break
            if mi >= 0:
                k = j + ml
                if k < n and s[k] == ".": k += 1
                while k < n and s[k] in " ,-": k += 1
                y = num(s, k, 4)
                if y is not None and not isd(s, k + 4) and valid_date(y, mi + 1, d1):
                    e, t, tz = time_after(s, k + 4); add("date", "high", i, e, iso(y, mi + 1, d1, t, tz), "month name"); i = e; continue
        # ---- compact YYYYMMDD[_HHMM[SS]]
        y = num(s, i, 4)
        if y is not None and 2000 <= y <= MAX_YEAR:
            mo, d = num(s, i + 4, 2), num(s, i + 6, 2)
            if mo is not None and d is not None and not isd(s, i + 8) and valid_date(y, mo, d):
                e, t = compact_time(s, i + 8); add("date", "medium", i, e, iso(y, mo, d, t, ""), "compact digits"); i = e; continue
            if mo is not None and d is not None and isd(s, i + 8):                      # 14 digits YYYYMMDDHHMMSS
                hh, mm, ss = num(s, i + 8, 2), num(s, i + 10, 2), num(s, i + 12, 2)
                if None not in (hh, mm, ss) and not isd(s, i + 14) and valid_date(y, mo, d) and hh < 24 and mm < 60 and ss < 60:
                    add("date", "medium", i, i + 14, iso(y, mo, d, (hh, mm, ss, "", True)), "compact digits"); i += 14; continue
        # ---- time only HH:MM:SS (colon, needs seconds)
        r = parse_time(s, i)
        if r and s[i + 2] == ":" and r[1][4] and (i == 0 or not isd(s, i - 1) and s[i - 1] != ":"):
            e, t, tz = r; add("time", "low", i, e, "T%02d:%02d:%02d" % (t[0], t[1], t[2]) + ("." + t[3] if t[3] else "") + tz, "time only"); i = e; continue
        i += 1
    return hits

def extract_strings(b, minlen=6):
    """printable ASCII runs and UTF-16LE runs -> [(offset, 'ascii'|'utf16', text)]"""
    out = []; i = 0; n = len(b)
    while i < n:
        j = i
        while j < n and 32 <= b[j] < 127: j += 1
        if j - i >= minlen: out.append((i, "ascii", b[i:j].decode("ascii")))
        i = j + 1 if j == i else j
    i = 0
    while i + 1 < n:
        j = i
        while j + 1 < n and 32 <= b[j] < 127 and b[j + 1] == 0: j += 2
        if (j - i) // 2 >= minlen: out.append((i, "utf16", b[i:j].decode("utf-16le")))
        i = j + 2 if j == i else j
    out.sort(key=lambda x: x[0]); return out

def ticks_to_iso(t):
    if t < 0: return None
    unix = (t - TICKS_UNIX) // 10000000; frac = (t - TICKS_UNIX) % 10000000
    try: d = datetime.datetime(1970, 1, 1) + datetime.timedelta(seconds=unix)
    except (OverflowError, ValueError): return None
    base = "%04d-%02d-%02dT%02d:%02d:%02d" % (d.year, d.month, d.day, d.hour, d.minute, d.second)      # (strftime('%Y') does not zero-pad years < 1000 on glibc)
    return base + ((".%07d" % frac).rstrip("0") if frac else "") + "Z"

def span_to_text(t):
    neg = t < 0; t = abs(t); days, r = divmod(t, 864000000000); h, r = divmod(r, 36000000000); m, r = divmod(r, 600000000); s, f = divmod(r, 10000000)
    return ("-" if neg else "") + ("%d." % days if days else "") + "%02d:%02d:%02d" % (h, m, s) + (".%07d" % f if f else "")

LO32, HI32 = 1104537600, 2145916800           # 2005-01-01 .. 2038-01-01
def scan_numeric(b):
    hits = []; n = len(b)
    for i in range(0, n - 3, 4):
        v = struct.unpack_from("<I", b, i)[0]
        if LO32 <= v < HI32: hits.append(dict(kind="epoch32", confidence="low", context="", offset=i, raw=str(v), iso=datetime.datetime.utcfromtimestamp(v).strftime("%Y-%m-%dT%H:%M:%SZ"), note="unix seconds (aligned u32)"))
    for i in range(0, n - 7, 8):
        v = struct.unpack_from("<Q", b, i)[0]
        if LO32 * 1000 <= v < HI32 * 1000: hits.append(dict(kind="epoch_ms", confidence="low", context="", offset=i, raw=str(v), iso=datetime.datetime.utcfromtimestamp(v // 1000).strftime("%Y-%m-%dT%H:%M:%S") + ".%03dZ" % (v % 1000), note="unix milliseconds (aligned u64)"))
        elif TICKS_UNIX + LO32 * 10000000 <= v < TICKS_UNIX + HI32 * 10000000: hits.append(dict(kind="ticks", confidence="low", context="", offset=i, raw=str(v), iso=ticks_to_iso(v), note=".NET / FDateTime ticks (aligned u64)"))
    return hits

_local = threading.local()
def typed_sink(): return getattr(_local, "sink", None)
def set_typed_sink(lst): _local.sink = lst

def scan_bytes(b, deep=False):
    hits = []
    for off, enc, text in extract_strings(b):
        for h in scan_text(text):
            ctx = text if len(text) <= 120 else text[max(0, h["start"] - 40):h["start"] + 80]
            hits.append(dict(kind=h["kind"], confidence=h["confidence"], offset=off + (h["start"] * (2 if enc == "utf16" else 1)), raw=h["raw"], iso=h["iso"], note=(h["note"] + " | " if h["note"] else "") + enc, context=ctx))
            if len(hits) >= MAX_HITS_PER_SOURCE: return hits, True
    if deep:
        for h in scan_numeric(b):
            hits.append(h)
            if len(hits) >= MAX_HITS_PER_SOURCE: return hits, True
    return hits, False

def fs_times(path):
    st = os.stat(path); f = lambda t: datetime.datetime.utcfromtimestamp(t).strftime("%Y-%m-%dT%H:%M:%SZ")
    return dict(modified=f(st.st_mtime), changed=f(st.st_ctime), size=st.st_size)

def find_times(paths, deep=False, package=None):
    """paths: files of one asset (.uasset/.uexp/.ubulk/...) or a single text file. package: optional ue4tex.Package for typed DateTime properties."""
    res = dict(files=[], typed=[], total=0)
    for p in paths:
        if not os.path.isfile(p): continue
        b = open(p, "rb").read(); hits, trunc = scan_bytes(b, deep)
        res["files"].append(dict(file=os.path.basename(p), size=len(b), filesystem=fs_times(p), hits=hits, truncated=trunc)); res["total"] += len(hits)
    if package is not None:
        import ue4props as P
        for e in package.exports:
            sink = []; set_typed_sink(sink)
            try: P.dump_export(package, e)
            except Exception: pass
            set_typed_sink(None)
            for name, kind, v in sink:
                res["typed"].append(dict(export=e.name, cls=e.cls, property=name, kind=kind, ticks=v, iso=ticks_to_iso(v) if kind == "DateTime" else None, duration=span_to_text(v) if kind == "Timespan" else None, confidence="high")); res["total"] += 1
    return res

if __name__ == "__main__":
    import json
    r = find_times(sys.argv[1:], deep="--deep" in sys.argv); print(json.dumps(r, indent=1, default=str)[:6000])
