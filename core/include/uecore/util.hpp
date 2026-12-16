#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace ue {
std::string sha256_hex(const uint8_t* data, size_t n);
std::string fnv_hex(const std::string& s);                                   // stable 16-hex id
std::string lower(std::string s);
bool ends_with_any(const std::string& s, std::initializer_list<const char*> suffixes);   // case-insensitive
}  // namespace ue
