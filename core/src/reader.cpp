#include "uecore/reader.hpp"

namespace ue {

std::string utf16le_to_utf8(const uint8_t* p, size_t nbytes) {
  std::string out; out.reserve(nbytes);
  size_t n = nbytes / 2;
  for (size_t i = 0; i < n; ++i) {
    uint32_t c = p[2 * i] | (p[2 * i + 1] << 8);
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < n) {
      uint32_t d = p[2 * i + 2] | (p[2 * i + 3] << 8);
      if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); ++i; }
    }
    if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;                 // lone surrogate
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) { out += static_cast<char>(0xC0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 63)); }
    else if (c < 0x10000) { out += static_cast<char>(0xE0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 63)); out += static_cast<char>(0x80 | (c & 63)); }
    else { out += static_cast<char>(0xF0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 63)); out += static_cast<char>(0x80 | ((c >> 6) & 63)); out += static_cast<char>(0x80 | (c & 63)); }
  }
  return out;
}

std::string Reader::fstr() {
  int32_t n = i32();
  if (n == 0) return "";
  if (n > 4096 || n < -4096 || n == INT32_MIN) throw Error("bad FString len " + std::to_string(n));
  if (n > 0) {
    const uint8_t* p = raw(n);
    return std::string(reinterpret_cast<const char*>(p), static_cast<size_t>(n) - 1);   // drop trailing NUL (valid UTF-8 / ASCII assumed)
  }
  const uint8_t* p = raw(static_cast<int64_t>(-n) * 2);
  return utf16le_to_utf8(p, static_cast<size_t>(-n) * 2 - 2);
}

}  // namespace ue
