#include "uecore/datetime.hpp"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <tuple>
#include <sys/stat.h>

namespace ue {
namespace {

const char* MONTHS[12] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
const char* FULL[12] = {"january", "february", "march", "april", "may", "june", "july", "august", "september", "october", "november", "december"};
constexpr int MIN_YEAR = 1990, MAX_YEAR = 2099;
constexpr size_t MAX_HITS = 500;
constexpr int64_t TICKS_UNIX = 621355968000000000LL;
constexpr int64_t LO32 = 1104537600LL, HI32 = 2145916800LL;                       // 2005-01-01 .. 2038-01-01

int dim(int y, int m) { static const int d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}; return m == 2 ? (((y % 4 == 0) && (y % 100 != 0 || y % 400 == 0)) ? 29 : 28) : d[m - 1]; }
bool valid_date(int y, int m, int d) { return y >= MIN_YEAR && y <= MAX_YEAR && m >= 1 && m <= 12 && d >= 1 && d <= dim(y, m); }
bool isd(const std::string& s, long i) { return i >= 0 && i < static_cast<long>(s.size()) && s[i] >= '0' && s[i] <= '9'; }
bool isa(const std::string& s, long i) { return i >= 0 && i < static_cast<long>(s.size()) && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z')); }
int num(const std::string& s, long i, int n) {                                      // n digits at i -> value, -1 if not all digits
  if (i < 0 || i + n > static_cast<long>(s.size())) return -1;
  int v = 0; for (int k = 0; k < n; ++k) { if (!isd(s, i + k)) return -1; v = v * 10 + (s[i + k] - '0'); }
  return v;
}
std::string sub(const std::string& s, long a, long n) { if (a >= static_cast<long>(s.size())) return ""; return s.substr(static_cast<size_t>(a), static_cast<size_t>(n)); }
std::string lowerstr(std::string x) { for (auto& c : x) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32); return x; }
bool starts(const std::string& low, const char* p) { size_t n = std::strlen(p); return low.compare(0, n, p) == 0; }
std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char* f, ...) { char b[96]; va_list a; va_start(a, f); std::vsnprintf(b, sizeof b, f, a); va_end(a); return b; }

struct Tm { int h, m, s; std::string frac; bool has_sec; };
struct TimeRes { bool ok = false; long end = 0; Tm t{0, 0, 0, "", false}; std::string tz; };

TimeRes parse_time(const std::string& s, long i) {
  TimeRes r; int h = num(s, i, 2);
  if (h < 0 || h > 23 || i + 5 > static_cast<long>(s.size())) return r;
  char sep = s[i + 2]; if (sep != ':' && sep != '.') return r;
  int m = num(s, i + 3, 2); if (m < 0 || m > 59) return r;
  long j = i + 5; int sec = -1; std::string frac;
  if (j < static_cast<long>(s.size()) && s[j] == sep) {
    int sv = num(s, j + 1, 2);
    if (sv >= 0 && sv <= 59) {
      sec = sv; j += 3;
      if (j < static_cast<long>(s.size()) && (s[j] == '.' || s[j] == ',')) { long k = j + 1; while (isd(s, k)) ++k; if (k > j + 1) { frac = s.substr(j + 1, k - j - 1); j = k; } }
    }
  }
  if (sep == '.' && sec < 0) return r;
  std::string tz;
  if (j < static_cast<long>(s.size()) && s[j] == 'Z' && !isa(s, j + 1)) { tz = "Z"; ++j; }
  else {
    long k = j; while (k < static_cast<long>(s.size()) && s[k] == ' ') ++k;
    std::string w = sub(s, k, 3);
    if ((w == "UTC" || w == "GMT") && !isa(s, k + 3)) { tz = "Z"; j = k + 3; }
    else if (k < static_cast<long>(s.size()) && (s[k] == '+' || s[k] == '-') && num(s, k + 1, 2) >= 0 && num(s, k + 1, 2) <= 14) {
      if (k + 3 < static_cast<long>(s.size()) && s[k + 3] == ':' && num(s, k + 4, 2) >= 0) { tz = s.substr(k, 6); j = k + 6; }
      else if (num(s, k + 3, 2) >= 0 && !isd(s, k + 5)) { tz = s.substr(k, 5); j = k + 5; }
    }
  }
  r.ok = true; r.end = j; r.t = {h, m, sec >= 0 ? sec : 0, frac, sec >= 0}; r.tz = tz; return r;
}

std::string iso_date(int y, int mo, int d) { return fmt("%04d-%02d-%02d", y, mo, d); }
std::string time_part(const Tm& t, const std::string& tz) { return fmt("T%02d:%02d:%02d", t.h, t.m, t.s) + (t.frac.empty() ? "" : "." + t.frac) + tz; }

TimeRes time_after(const std::string& s, long j) {                                // optional time right after a date (one separator ' ', 'T', '_', '-', 't')
  const std::string seps = " T_-t"; bool at_sep = j < static_cast<long>(s.size()) && seps.find(s[j]) != std::string::npos;
  if (!at_sep) { TimeRes r = parse_time(s, j); if (r.ok) return r; }
  else { TimeRes r = parse_time(s, j + 1); if (r.ok) return r; }
  TimeRes none; none.end = j; return none;
}

struct CT { long end; bool ok; Tm t; };
CT compact_time(const std::string& s, long j) {
  long k = (j < static_cast<long>(s.size()) && (s[j] == '_' || s[j] == '-' || s[j] == 'T' || s[j] == ' ')) ? j + 1 : j;
  int h = num(s, k, 2), m = num(s, k + 2, 2);
  if (h < 0 || m < 0 || h > 23 || m > 59) return {j, false, {0, 0, 0, "", false}};
  int sec = num(s, k + 4, 2);
  if (sec >= 0 && sec <= 59 && !isd(s, k + 6)) return {k + 6, true, {h, m, sec, "", true}};
  if (!isd(s, k + 4)) return {k + 4, true, {h, m, 0, "", false}};
  return {j, false, {0, 0, 0, "", false}};
}

int month_at(const std::string& s, long j, int* len) {                           // month name (full or 3 letters) at j, word-bounded; -1 if none
  std::string low = lowerstr(sub(s, j, 9));
  for (int k = 0; k < 12; ++k) { size_t L = std::strlen(FULL[k]); if (starts(low, FULL[k]) && !isa(s, j + static_cast<long>(L))) { *len = static_cast<int>(L); return k; } }
  for (int k = 0; k < 12; ++k) if (starts(low, MONTHS[k]) && !isa(s, j + 3)) { *len = 3; return k; }
  return -1;
}

std::string iso_dt(int y, int mo, int d, const TimeRes& r) { return iso_date(y, mo, d) + (r.ok ? time_part(r.t, r.tz) : ""); }

}  // namespace

std::vector<TextHit> scan_text(const std::string& s) {
  std::vector<TextHit> hits; const long n = static_cast<long>(s.size()); long i = 0;
  auto add = [&](const char* kind, const char* conf, long a, long b, bool has, const std::string& iso, const std::string& note) {
    TextHit h; h.kind = kind; h.confidence = conf; h.start = static_cast<size_t>(a); h.raw = s.substr(static_cast<size_t>(a), static_cast<size_t>(b - a)); h.has_iso = has; h.iso = iso; h.note = note; hits.push_back(std::move(h));
  };
  while (i < n) {
    if (!isd(s, i)) {
      if (isa(s, i) && (i == 0 || !isa(s, i - 1))) {                                // "March 17, 2024"
        int ml = 0, mi = month_at(s, i, &ml);
        if (mi >= 0) {
          long j = i + ml; if (j < n && s[j] == '.') ++j;
          while (j < n && s[j] == ' ') ++j;
          int d = num(s, j, 2), dl = 2; if (d < 0) { d = num(s, j, 1); dl = 1; }
          if (d >= 0 && !isd(s, j + dl)) {
            long k = j + dl; std::string sf = sub(s, k, 2); if (sf == "st" || sf == "nd" || sf == "rd" || sf == "th") k += 2;
            if (k < n && s[k] == ',') ++k;
            while (k < n && s[k] == ' ') ++k;
            int y = num(s, k, 4);
            if (y >= 0 && !isd(s, k + 4) && valid_date(y, mi + 1, d)) { TimeRes t = time_after(s, k + 4); long e = t.ok ? t.end : k + 4; add("date", "high", i, e, true, iso_dt(y, mi + 1, d, t), "month name"); i = e; continue; }
          }
        }
      }
      ++i; continue;
    }
    if (i > 0 && isd(s, i - 1)) { ++i; continue; }
    int y = num(s, i, 4);
    if (y >= 0 && i + 4 < n && (s[i + 4] == '-' || s[i + 4] == '/' || s[i + 4] == '.')) {      // YYYY-MM-DD
      char sep = s[i + 4]; int mo = num(s, i + 5, 2), d = (i + 7 < n && s[i + 7] == sep) ? num(s, i + 8, 2) : -1;
      if (mo >= 0 && d >= 0 && !isd(s, i + 10) && valid_date(y, mo, d)) { TimeRes t = time_after(s, i + 10); long e = t.ok ? t.end : i + 10; add("date", "high", i, e, true, iso_dt(y, mo, d, t), ""); i = e; continue; }
    }
    int a = num(s, i, 2);
    if (a >= 0 && i + 2 < n && (s[i + 2] == '-' || s[i + 2] == '/' || s[i + 2] == '.')) {      // DD/MM/YYYY or MM/DD/YYYY
      char sep = s[i + 2]; int b = num(s, i + 3, 2), y2 = (i + 5 < n && s[i + 5] == sep) ? num(s, i + 6, 4) : -1;
      if (b >= 0 && y2 >= 0 && !isd(s, i + 10) && y2 >= MIN_YEAR && y2 <= MAX_YEAR) {
        bool has = false; std::string iso, note;
        if (a > 12 && b <= 12 && valid_date(y2, b, a)) { iso = iso_date(y2, b, a); has = true; note = "day first"; }
        else if (b > 12 && a <= 12 && valid_date(y2, a, b)) { iso = iso_date(y2, a, b); has = true; note = "month first"; }
        else if (a <= 12 && b <= 12 && valid_date(y2, b, a) && valid_date(y2, a, b)) note = "ambiguous: DD/MM or MM/DD";
        if (has || note.rfind("ambiguous", 0) == 0) {
          TimeRes t = time_after(s, i + 10); long e = t.ok ? t.end : i + 10;
          if (t.ok && has) iso += time_part(t.t, t.tz);
          add("date", "high", i, e, has, iso, note); i = e; continue;
        }
      }
    }
    int d1 = num(s, i, 2), dl = 2; if (d1 < 0) { d1 = num(s, i, 1); dl = 1; }                 // "17 March 2024"
    if (d1 >= 0) {
      long j = i + dl; std::string sf = sub(s, j, 2); if (sf == "st" || sf == "nd" || sf == "rd" || sf == "th") j += 2;
      while (j < n && (s[j] == ' ' || s[j] == '-')) ++j;
      int ml = 0, mi = month_at(s, j, &ml);
      if (mi >= 0) {
        long k = j + ml; if (k < n && s[k] == '.') ++k;
        while (k < n && (s[k] == ' ' || s[k] == ',' || s[k] == '-')) ++k;
        int yy = num(s, k, 4);
        if (yy >= 0 && !isd(s, k + 4) && valid_date(yy, mi + 1, d1)) { TimeRes t = time_after(s, k + 4); long e = t.ok ? t.end : k + 4; add("date", "high", i, e, true, iso_dt(yy, mi + 1, d1, t), "month name"); i = e; continue; }
      }
    }
    if (y >= 2000 && y <= MAX_YEAR) {                                                        // compact YYYYMMDD[_HHMM[SS]]
      int mo = num(s, i + 4, 2), d = num(s, i + 6, 2);
      if (mo >= 0 && d >= 0 && !isd(s, i + 8) && valid_date(y, mo, d)) {
        CT ct = compact_time(s, i + 8); std::string iso = iso_date(y, mo, d); if (ct.ok) iso += time_part(ct.t, "");
        add("date", "medium", i, ct.end, true, iso, "compact digits"); i = ct.end; continue;
      }
      if (mo >= 0 && d >= 0 && isd(s, i + 8)) {                                              // 14 digits
        int hh = num(s, i + 8, 2), mm = num(s, i + 10, 2), ss = num(s, i + 12, 2);
        if (hh >= 0 && mm >= 0 && ss >= 0 && !isd(s, i + 14) && valid_date(y, mo, d) && hh < 24 && mm < 60 && ss < 60) {
          add("date", "medium", i, i + 14, true, iso_date(y, mo, d) + time_part({hh, mm, ss, "", true}, ""), "compact digits"); i += 14; continue;
        }
      }
    }
    TimeRes r = parse_time(s, i);                                                            // time only HH:MM:SS
    if (r.ok && s[i + 2] == ':' && r.t.has_sec && (i == 0 || (!isd(s, i - 1) && s[i - 1] != ':'))) { add("time", "low", i, r.end, true, time_part(r.t, r.tz), "time only"); i = r.end; continue; }
    ++i;
  }
  return hits;
}

namespace {
struct Str { size_t off; bool utf16; std::string text; };
std::vector<Str> extract_strings(const uint8_t* b, size_t n, size_t minlen = 6) {
  std::vector<Str> out; size_t i = 0;
  while (i < n) { size_t j = i; while (j < n && b[j] >= 32 && b[j] < 127) ++j; if (j - i >= minlen) out.push_back({i, false, std::string(reinterpret_cast<const char*>(b + i), j - i)}); i = (j == i) ? j + 1 : j; }
  i = 0;
  while (i + 1 < n) {
    size_t j = i; while (j + 1 < n && b[j] >= 32 && b[j] < 127 && b[j + 1] == 0) j += 2;
    if ((j - i) / 2 >= minlen) { std::string t; for (size_t k = i; k < j; k += 2) t += static_cast<char>(b[k]); out.push_back({i, true, t}); }
    i = (j == i) ? j + 2 : j;
  }
  std::stable_sort(out.begin(), out.end(), [](const Str& a, const Str& c) { return a.off < c.off; });
  return out;
}
void civil(int64_t z, int* y, int* m, int* d) {                                    // days since 1970-01-01 -> y/m/d (proleptic Gregorian)
  z += 719468; int64_t era = (z >= 0 ? z : z - 146096) / 146097; int64_t doe = z - era * 146097; int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int64_t yy = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153; *d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1); *m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9); *y = static_cast<int>(yy + (*m <= 2));
}
std::string unix_iso(int64_t t) { int64_t days = t >= 0 ? t / 86400 : -((-t + 86399) / 86400); int64_t rem = t - days * 86400; int y, m, d; civil(days, &y, &m, &d); return fmt("%04d-%02d-%02dT%02d:%02d:%02d", y, m, d, static_cast<int>(rem / 3600), static_cast<int>(rem % 3600 / 60), static_cast<int>(rem % 60)); }
}  // namespace

std::string ticks_to_iso(int64_t t) {
  if (t < 0) return "";
  int64_t diff = t - TICKS_UNIX, secs = diff >= 0 ? diff / 10000000 : -((-diff + 9999999) / 10000000), frac = diff - secs * 10000000;   // (note: `unix` is a predefined macro in gnu++ mode)
  if (secs < -62135596800LL || secs > 253402300799LL) return "";
  std::string base = unix_iso(secs);
  if (!frac) return base + "Z";
  std::string f = fmt("%07lld", static_cast<long long>(frac)); while (!f.empty() && f.back() == '0') f.pop_back();
  return base + "." + f + "Z";
}

std::string span_to_text(int64_t t) {
  bool neg = t < 0; uint64_t u = neg ? static_cast<uint64_t>(-(t + 1)) + 1 : static_cast<uint64_t>(t);
  uint64_t days = u / 864000000000ULL, r = u % 864000000000ULL, h = r / 36000000000ULL; r %= 36000000000ULL; uint64_t m = r / 600000000ULL; r %= 600000000ULL; uint64_t s = r / 10000000ULL, f = r % 10000000ULL;
  return std::string(neg ? "-" : "") + (days ? std::to_string(days) + "." : "") + fmt("%02d:%02d:%02d", static_cast<int>(h), static_cast<int>(m), static_cast<int>(s)) + (f ? fmt(".%07d", static_cast<int>(f)) : "");
}

std::vector<TimeHit> scan_bytes(const uint8_t* b, size_t n, bool deep, bool* truncated) {
  std::vector<TimeHit> hits; if (truncated) *truncated = false;
  for (const Str& st : extract_strings(b, n)) {
    for (const TextHit& h : scan_text(st.text)) {
      TimeHit t; t.kind = h.kind; t.confidence = h.confidence; t.offset = static_cast<int64_t>(st.off + h.start * (st.utf16 ? 2 : 1)); t.raw = h.raw; t.has_iso = h.has_iso; t.iso = h.iso;
      t.note = (h.note.empty() ? "" : h.note + " | ") + (st.utf16 ? "utf16" : "ascii");
      t.context = st.text.size() <= 120 ? st.text : st.text.substr(h.start > 40 ? h.start - 40 : 0, (h.start > 40 ? 40 : h.start) + 80);
      hits.push_back(std::move(t)); if (hits.size() >= MAX_HITS) { if (truncated) *truncated = true; return hits; }
    }
  }
  if (deep) {
    auto push = [&](const char* kind, size_t off, const std::string& raw, const std::string& iso, const char* note) { TimeHit t; t.kind = kind; t.confidence = "low"; t.offset = static_cast<int64_t>(off); t.raw = raw; t.has_iso = true; t.iso = iso; t.note = note; hits.push_back(std::move(t)); return hits.size() >= MAX_HITS; };
    for (size_t i = 0; i + 4 <= n; i += 4) { uint32_t v; std::memcpy(&v, b + i, 4); if (v >= LO32 && v < HI32 && push("epoch32", i, std::to_string(v), unix_iso(v) + "Z", "unix seconds (aligned u32)")) { if (truncated) *truncated = true; return hits; } }
    for (size_t i = 0; i + 8 <= n; i += 8) {
      uint64_t v; std::memcpy(&v, b + i, 8);
      if (v >= static_cast<uint64_t>(LO32) * 1000 && v < static_cast<uint64_t>(HI32) * 1000) { if (push("epoch_ms", i, std::to_string(v), unix_iso(static_cast<int64_t>(v / 1000)) + fmt(".%03dZ", static_cast<int>(v % 1000)), "unix milliseconds (aligned u64)")) { if (truncated) *truncated = true; return hits; } }
      else if (v >= static_cast<uint64_t>(TICKS_UNIX + LO32 * 10000000) && v < static_cast<uint64_t>(TICKS_UNIX + HI32 * 10000000)) { if (push("ticks", i, std::to_string(v), ticks_to_iso(static_cast<int64_t>(v)), ".NET / FDateTime ticks (aligned u64)")) { if (truncated) *truncated = true; return hits; } }
    }
  }
  return hits;
}

Json find_times(const std::vector<std::string>& paths, bool deep, const Package* pk) {
  Json res = Json::object(); res["files"] = Json::array(); res["typed"] = Json::array(); int64_t total = 0;
  for (const auto& p : paths) {
    std::ifstream f(p, std::ios::binary); if (!f) continue;
    std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); bool trunc = false; auto hits = scan_bytes(b.data(), b.size(), deep, &trunc);
    Json hj = Json::array();
    for (const auto& h : hits) hj.push_back({{"kind", h.kind}, {"confidence", h.confidence}, {"offset", h.offset}, {"raw", h.raw}, {"iso", h.has_iso ? Json(h.iso) : Json(nullptr)}, {"note", h.note}, {"context", h.context}});
    std::string fn = p.substr(p.find_last_of("/\\") == std::string::npos ? 0 : p.find_last_of("/\\") + 1);
    struct stat st; Json fs = Json::object(); if (stat(p.c_str(), &st) == 0) fs["modified"] = unix_iso(static_cast<int64_t>(st.st_mtime)) + "Z";
    res["files"].push_back({{"file", fn}, {"size", b.size()}, {"filesystem", fs}, {"hits", hj}, {"truncated", trunc}}); total += static_cast<int64_t>(hits.size());
  }
  if (pk) for (const auto& e : pk->exports) {
    std::vector<TypedTime> typed; PropOptions opt; opt.typed = &typed;
    try { dump_export(*pk, e, opt); } catch (const std::exception&) {}
    for (const auto& t : typed) { bool dt = t.kind == "DateTime"; res["typed"].push_back({{"export", e.name}, {"cls", e.cls}, {"property", t.property}, {"kind", t.kind}, {"ticks", t.ticks}, {"iso", dt ? Json(ticks_to_iso(t.ticks)) : Json(nullptr)}, {"duration", dt ? Json(nullptr) : Json(span_to_text(t.ticks))}, {"confidence", "high"}}); ++total; }
  }
  res["total"] = total; return res;
}

}  // namespace ue
