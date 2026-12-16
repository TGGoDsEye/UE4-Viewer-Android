// datetime.hpp - find dates / times inside ANY file (port of ue4tools/uetimes.py; hand written scanner, identical behaviour).
// Confidence: filesystem (certain) > typed DateTime/Timespan property (high) > separated text dates (high) > compact digits (medium) > time-only (low) > numeric epochs (low, deep mode only).
#pragma once
#include <string>
#include <vector>
#include "uecore/props.hpp"

namespace ue {

struct TextHit { std::string kind, confidence; size_t start = 0; std::string raw; bool has_iso = false; std::string iso, note; };
std::vector<TextHit> scan_text(const std::string& s);                      // s: ASCII text (non-ASCII bytes never match)

struct TimeHit { std::string kind, confidence; int64_t offset = 0; std::string raw; bool has_iso = false; std::string iso, note, context; };
// strings (ASCII + UTF-16LE) of `data` scanned for dates; deep adds aligned numeric epochs. Stops at 500 hits (truncated = true).
std::vector<TimeHit> scan_bytes(const uint8_t* data, size_t n, bool deep, bool* truncated = nullptr);

std::string ticks_to_iso(int64_t ticks);                                    // FDateTime / .NET ticks (100 ns since 0001-01-01) -> ISO-8601 UTC, "" if out of range
std::string span_to_text(int64_t ticks);                                    // FTimespan -> [-][d.]hh:mm:ss[.fffffff]

// All findings of one file / one asset: {files:[{file,size,hits[],truncated}], typed:[...], total}
Json find_times(const std::vector<std::string>& paths, bool deep, const Package* pk = nullptr);

}  // namespace ue
