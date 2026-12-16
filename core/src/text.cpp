#include "uecore/text.hpp"
#include <cstdio>
#include <fstream>
#include "uecore/util.hpp"

namespace ue {
namespace {

std::string lossy_utf8(const uint8_t* p, size_t n) {                       // invalid bytes -> U+FFFD (python 'replace' for the data we meet)
  std::string out; size_t i = 0;
  while (i < n) {
    uint8_t c = p[i]; size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0; bool ok = len && i + len <= n;
    for (size_t k = 1; ok && k < len; ++k) if ((p[i + k] & 0xC0) != 0x80) ok = false;
    if (ok) { out.append(reinterpret_cast<const char*>(p + i), len); i += len; } else { out += "\xEF\xBF\xBD"; ++i; }
  }
  return out;
}

std::string rd_fstr(const uint8_t* b, size_t n, size_t* p) {
  if (*p + 4 > n) throw Error("read past end");
  int32_t len; std::memcpy(&len, b + *p, 4); *p += 4;
  if (len == 0) return "";
  if (len < 0) { int64_t bytes = -static_cast<int64_t>(len) * 2; if (bytes > 8192 || *p + bytes > n) throw Error("bad string"); std::string s = utf16le_to_utf8(b + *p, static_cast<size_t>(bytes - 2)); *p += static_cast<size_t>(bytes); return s; }
  if (len > 4096 || *p + len > n) throw Error("bad string");
  std::string s = lossy_utf8(b + *p, static_cast<size_t>(len - 1)); *p += static_cast<size_t>(len); return s;
}

// strict UTF-8 -> number of code points, -1 if invalid (python utf-8 rules: no overlongs, no surrogates, max U+10FFFF)
bool utf8_valid(const uint8_t* p, size_t n) {
  size_t i = 0;
  while (i < n) {
    uint8_t c = p[i];
    if (c < 0x80) { ++i; continue; }
    size_t len = (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
    if (!len || i + len > n) return false;
    for (size_t k = 1; k < len; ++k) if ((p[i + k] & 0xC0) != 0x80) return false;
    if (c == 0xE0 && p[i + 1] < 0xA0) return false;
    if (c == 0xED && p[i + 1] > 0x9F) return false;
    if (c == 0xF0 && p[i + 1] < 0x90) return false;
    if (c == 0xF4 && p[i + 1] > 0x8F) return false;
    i += len;
  }
  return true;
}

}  // namespace

std::string locres_to_text(const uint8_t* b, size_t n) {
  static const uint8_t magic[16] = {0x0e,0x14,0x74,0x75,0x67,0x4a,0x03,0xfc,0x4a,0x15,0x90,0x9d,0xc3,0x37,0x7f,0x1b};
  if (n < 17 || std::memcmp(b, magic, 16) != 0) throw Error("locres magic nahi");
  uint8_t ver = b[16]; size_t p = 17; int64_t off = 0;
  if (ver >= 1) { if (p + 8 > n) throw Error("read past end"); std::memcpy(&off, b + p, 8); p += 8; }
  if (ver >= 3) p += 4;
  std::vector<std::string> strs;
  if (off) {
    size_t q = static_cast<size_t>(off); if (off < 0 || q + 4 > n) throw Error("bad string table offset");
    int32_t c; std::memcpy(&c, b + q, 4); q += 4; if (c < 0 || c > 5000000) throw Error("bad string count");
    for (int32_t i = 0; i < c; ++i) { strs.push_back(rd_fstr(b, n, &q)); if (ver >= 2) q += 4; }
  }
  if (p + 4 > n) throw Error("read past end");
  uint32_t ns; std::memcpy(&ns, b + p, 4); p += 4; std::string out; int lines = 0;
  for (uint32_t k = 0; k < ns; ++k) {
    std::string nsn = rd_fstr(b, n, &p); if (p + 4 > n) throw Error("read past end"); uint32_t kc; std::memcpy(&kc, b + p, 4); p += 4;
    for (uint32_t j = 0; j < kc; ++j) {
      std::string key = rd_fstr(b, n, &p); p += 4; std::string t;
      if (ver >= 1) { if (p + 4 > n) throw Error("read past end"); int32_t idx; std::memcpy(&idx, b + p, 4); p += 4; if (idx >= 0 && static_cast<size_t>(idx) < strs.size()) t = strs[idx]; }
      else t = rd_fstr(b, n, &p);
      if (lines) out += "\n";
      out += "[" + nsn + "] " + key + " = " + t;
      if (++lines >= 5000) return out;
    }
  }
  return out;
}

TextView text_view(const std::string& path) {
  std::ifstream f(path, std::ios::binary); if (!f) throw Error("cannot open " + path);
  std::vector<uint8_t> b(2000000); f.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size())); b.resize(static_cast<size_t>(f.gcount()));
  const size_t n = b.size();
  if (ends_with_any(path, {".locres"})) {
    try { return {"locres", locres_to_text(b.data(), n)}; } catch (const std::exception& e) { return {"binary", std::string("locres parse fail: ") + e.what()}; }
  }
  if (n >= 4 && b[0] == 0x1b && b[1] == 'L' && b[2] == 'u' && b[3] == 'a') {
    std::vector<std::string> runs; size_t i = 0;
    auto ok = [](uint8_t c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '/' || c == ':' || c == '%' || c == '{' || c == '}' || c == '-' || c == ' '; };
    while (i < n) { size_t j = i; while (j < n && ok(b[j])) ++j; if (j - i >= 6) runs.emplace_back(reinterpret_cast<const char*>(&b[i]), j - i); i = j == i ? i + 1 : j; }
    if (runs.size() < 5) return {"lua bytecode (encrypted/obfuscated)", "Readable strings nahi mile - ye lua file encrypted ya custom-packed hai."};
    std::string t; for (size_t k = 0; k < runs.size(); ++k) { if (k) t += "\n"; t += runs[k]; if (t.size() >= 200000) break; }
    return {"lua bytecode - sirf strings", t.substr(0, 200000)};
  }
  size_t start = (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) ? 3 : 0;
  if (utf8_valid(b.data() + start, n - start)) {
    bool bad = false; int ctrl = 0; size_t cp = 0, cut = n; 
    for (size_t i = start; i < n;) {
      uint8_t c = b[i]; size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
      if (cp == 200000) cut = i;
      if (c == 0) bad = true;
      if (cp < 4000 && c < 0x20 && c != '\r' && c != '\n' && c != '\t') ++ctrl;
      i += len; ++cp;
    }
    if (!bad && ctrl <= 40) return {"text", std::string(reinterpret_cast<const char*>(b.data()) + start, (cp > 200000 ? cut : n) - start)};
  }
  std::string hex; for (size_t i = 0; i < std::min<size_t>(n, 1024); i += 16) { if (i) hex += "\n"; for (size_t k = i; k < std::min<size_t>(n, i + 16); ++k) { char t[4]; std::snprintf(t, sizeof t, "%02x", b[k]); if (k > i) hex += " "; hex += t; } }
  return {"binary/encrypted - hex", hex};
}

}  // namespace ue
