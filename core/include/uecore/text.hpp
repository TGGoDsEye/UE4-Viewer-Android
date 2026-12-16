// text.hpp - readable view of text-like files: .txt/.json/.ini/.lua/.csv, .locres (Unreal localisation) and a hex fallback.
#pragma once
#include <string>
#include "uecore/props.hpp"
namespace ue {
struct TextView { std::string kind, text; };
std::string locres_to_text(const uint8_t* b, size_t n);                     // "[namespace] key = text" lines (max 5000); throws ue::Error
TextView text_view(const std::string& path);                                // {kind: text | locres | lua bytecode ... | binary/encrypted - hex, text}
}  // namespace ue
