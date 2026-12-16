// props.hpp - generic UE4 tagged-property reader (port of ue4props.py). Every tag is size-checked and the cursor re-synced to
// tag_start+size; any mismatch / unknown type is reported in `issues` (that is the byte accounting used by the audit).
#pragma once
#include <string>
#include <vector>
#include "nlohmann/json.hpp"
#include "uecore/package.hpp"

namespace ue {

using Json = nlohmann::ordered_json;

struct PropResult { Json props = Json::object(); size_t end = 0; std::vector<std::string> issues; };

struct TypedTime { std::string property, kind; int64_t ticks = 0; };      // DateTime / Timespan struct values met while reading
struct PropOptions { bool rich_refs = false; std::vector<TypedTime>* typed = nullptr; };   // rich_refs: ObjectProperty -> {name, cls, package} (package = outer import, i.e. the /Game/... path) instead of "Class:Name"

// Reads tags from the reader's current position until the "None" terminator or `limit`.
PropResult read_props(const Package& pk, Reader& r, size_t limit, const PropOptions& opt = PropOptions());

// Reads the tagged properties of one export; native_size = bytes left after the properties inside the export.
struct ExportDump { std::string name, cls; Json props; size_t native_start = 0; int64_t native_size = 0; std::vector<std::string> issues; };
ExportDump dump_export(const Package& pk, const Export& e, const PropOptions& opt = PropOptions());
Json dump_export_json(const Package& pk, const Export& e);

}  // namespace ue
