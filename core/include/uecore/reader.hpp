// reader.hpp - bounds-checked little-endian binary reader. Every read that would pass the end throws ue::Error (never UB).
#pragma once
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "uecore assumes a little-endian host (Android arm64 / x86_64)");

namespace ue {

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

std::string utf16le_to_utf8(const uint8_t* p, size_t nbytes);   // lossy ('replace' semantics), handles surrogate pairs

class Reader {
 public:
  Reader(const uint8_t* b, size_t n, size_t o = 0) : b_(b), n_(n), o_(o) {}
  size_t pos() const { return o_; }
  size_t size() const { return n_; }
  const uint8_t* data() const { return b_; }
  void seek(size_t o) { o_ = o; }                       // seeking past the end is allowed, the next read throws
  template <class T> T rd() {
    if (o_ > n_ || n_ - o_ < sizeof(T)) throw Error("read past end @" + std::to_string(o_));
    T v; std::memcpy(&v, b_ + o_, sizeof(T)); o_ += sizeof(T); return v;
  }
  uint8_t u8() { return rd<uint8_t>(); }
  int8_t i8() { return rd<int8_t>(); }
  uint16_t u16() { return rd<uint16_t>(); }
  int16_t i16() { return rd<int16_t>(); }
  uint32_t u32() { return rd<uint32_t>(); }
  int32_t i32() { return rd<int32_t>(); }
  int64_t i64() { return rd<int64_t>(); }
  uint64_t u64() { return rd<uint64_t>(); }
  float f32() { return rd<float>(); }
  double f64() { return rd<double>(); }
  const uint8_t* raw(int64_t n) {
    if (n < 0 || o_ > n_ || static_cast<uint64_t>(n) > n_ - o_) throw Error("raw past end @" + std::to_string(o_) + " n=" + std::to_string(n));
    const uint8_t* p = b_ + o_; o_ += static_cast<size_t>(n); return p;
  }
  std::string fstr();                                     // UE FString: i32 len; >0 utf8/ascii incl. NUL, <0 utf16 incl. NUL

 private:
  const uint8_t* b_; size_t n_; size_t o_;
};

}  // namespace ue
