#include "uecore/props.hpp"
#include <cmath>
#include <functional>
#include <map>

namespace ue {
namespace {

double rnd(double v, int d) { double m = std::pow(10.0, d); return std::round(v * m) / m; }
Json floats(Reader& r, int n, int d) { Json a = Json::array(); for (int i = 0; i < n; ++i) a.push_back(rnd(r.f32(), d)); return a; }
std::string hex(const uint8_t* p, size_t n) { static const char* h = "0123456789abcdef"; std::string s; for (size_t i = 0; i < n; ++i) { s += h[p[i] >> 4]; s += h[p[i] & 15]; } return s; }

using NativeFn = std::function<Json(Reader&)>;
const std::map<std::string, NativeFn>& natives() {    // structs serialised natively (no tags)
  static const std::map<std::string, NativeFn> m = {
    {"Vector", [](Reader& r) { return floats(r, 3, 5); }}, {"Vector2D", [](Reader& r) { return floats(r, 2, 5); }},
    {"Vector4", [](Reader& r) { return floats(r, 4, 5); }}, {"Rotator", [](Reader& r) { return floats(r, 3, 5); }},
    {"Quat", [](Reader& r) { return floats(r, 4, 6); }}, {"LinearColor", [](Reader& r) { return floats(r, 4, 5); }},
    {"Color", [](Reader& r) { Json a = Json::array(); const uint8_t* p = r.raw(4); for (int i = 0; i < 4; ++i) a.push_back(p[i]); return a; }},
    {"IntPoint", [](Reader& r) { int32_t a = r.i32(), b = r.i32(); return Json::array({a, b}); }},
    {"Guid", [](Reader& r) { return Json(hex(r.raw(16), 16)); }},
    {"DateTime", [](Reader& r) { return Json(r.i64()); }}, {"Timespan", [](Reader& r) { return Json(r.i64()); }},
    {"FrameNumber", [](Reader& r) { return Json(r.i32()); }},
    {"Box", [](Reader& r) { Json o = Json::object(); o["min"] = floats(r, 3, 4); o["max"] = floats(r, 3, 4); o["valid"] = r.u8(); return o; }},
    {"Box2D", [](Reader& r) { Json a = floats(r, 4, 4); a.push_back(r.u8()); return a; }},
    {"Transform", [](Reader& r) { Json o = Json::object(); o["rot"] = floats(r, 4, 6); o["pos"] = floats(r, 3, 4); o["scale"] = floats(r, 3, 4); return o; }},
    {"Matrix", [](Reader& r) { return floats(r, 16, 5); }},
  };
  return m;
}

struct Tag { std::string struct_name, enum_name = "None", inner, key, val; bool boolean = false; };
struct Ctx { const Package& pk; std::vector<std::string>& issues; bool rich = false; std::vector<TypedTime>* typed = nullptr; std::string cur; };

Json read_tags(Ctx& c, Reader& r, size_t limit, int depth, size_t* end);
Json value(Ctx& c, Reader& r, const std::string& typ, const Tag& tag, int32_t size, int depth);

Json ftext(Ctx&, Reader& r) {
  r.u32(); int8_t h = r.i8();
  Json o = Json::object();
  if (h == 0) { o["ns"] = r.fstr(); o["key"] = r.fstr(); o["text"] = r.fstr(); return o; }
  if (h == -1) { if (r.i32()) return Json(r.fstr()); return Json(""); }
  throw Error("FText history " + std::to_string(h));
}

Json struct_value(Ctx& c, Reader& r, const std::string& name, int32_t size, int depth, bool nested_only) {
  if (!nested_only) {
    auto it = natives().find(name);
    if (it != natives().end()) { Json v = it->second(r); if (c.typed && (name == "DateTime" || name == "Timespan") && v.is_number_integer()) c.typed->push_back({c.cur, name, v.get<int64_t>()}); return v; }
  }
  if (depth > 12) throw Error("struct depth");
  size_t limit = size ? r.pos() + static_cast<size_t>(size) : r.size();
  return read_tags(c, r, limit, depth + 1, nullptr);
}

Json elem(Ctx& c, Reader& r, const std::string& typ, int depth) {
  Tag t;
  if (typ == "StructProperty") return struct_value(c, r, "?", 0, depth, true);   // map/set struct elements are always tagged bodies
  return value(c, r, typ, t, 0, depth);
}

Json array_value(Ctx& c, Reader& r, const Tag& tag, int depth) {
  int32_t n = r.i32();
  if (n < 0 || n > 5000000) throw Error("array count " + std::to_string(n));
  const std::string& it = tag.inner; Json out = Json::array();
  if (it == "StructProperty") {
    c.pk.fname(r); c.pk.fname(r); r.i32(); r.i32();                   // inner FPropertyTag: name, type, size, index
    std::string sname = c.pk.fname(r); r.raw(16);                      // struct name + struct guid
    if (r.u8()) r.raw(16);                                             // has-property-guid (UE writes the tag even for empty arrays)
    for (int i = 0; i < n; ++i) {
      auto nit = natives().find(sname);
      if (nit != natives().end()) { Json v = nit->second(r); if (c.typed && (sname == "DateTime" || sname == "Timespan") && v.is_number_integer()) c.typed->push_back({c.cur, sname, v.get<int64_t>()}); out.push_back(std::move(v)); }
      else out.push_back(read_tags(c, r, r.size(), depth + 1, nullptr));
    }
    return out;
  }
  if (it == "ByteProperty") {
    const uint8_t* p = r.raw(n);
    if (n <= 64) { for (int i = 0; i < n; ++i) out.push_back(p[i]); return out; }
    Json o = Json::object(); o["bytes"] = n; o["head"] = hex(p, 32); return o;
  }
  Tag t;
  for (int i = 0; i < n; ++i) out.push_back(value(c, r, it, t, 0, depth));
  return out;
}

Json value(Ctx& c, Reader& r, const std::string& typ, const Tag& tag, int32_t size, int depth) {
  const Package& pk = c.pk;
  if (typ == "IntProperty") return r.i32();
  if (typ == "UInt32Property") return r.u32();
  if (typ == "Int64Property") return r.i64();
  if (typ == "UInt64Property") return r.u64();
  if (typ == "Int16Property") return r.i16();
  if (typ == "UInt16Property") return r.u16();
  if (typ == "Int8Property") return r.i8();
  if (typ == "FloatProperty") return rnd(r.f32(), 6);
  if (typ == "DoubleProperty") return r.f64();
  if (typ == "BoolProperty") return tag.boolean;
  if (typ == "NameProperty") return pk.fname(r);
  if (typ == "StrProperty") return r.fstr();
  if (typ == "TextProperty") return ftext(c, r);
  if (typ == "ObjectProperty" || typ == "ClassProperty" || typ == "InterfaceProperty" || typ == "WeakObjectProperty") {
    int32_t v = r.i32();
    if (c.rich) {                                   // same shape as ue4mat.ref_name
      Json o = Json::object();
      if (v < 0 && static_cast<size_t>(-static_cast<int64_t>(v) - 1) < pk.imports.size()) {
        const Import& im = pk.imports[-static_cast<int64_t>(v) - 1]; std::string outer;
        if (im.outer < 0 && static_cast<size_t>(-static_cast<int64_t>(im.outer) - 1) < pk.imports.size()) outer = pk.imports[-static_cast<int64_t>(im.outer) - 1].object_name;
        o["name"] = im.object_name; o["cls"] = im.class_name; o["package"] = outer; return o;
      }
      if (v > 0 && static_cast<size_t>(v - 1) < pk.exports.size()) { o["name"] = pk.exports[v - 1].name; o["cls"] = pk.exports[v - 1].cls; o["package"] = "(this file)"; return o; }
      return Json(nullptr);
    }
    bool ok; std::string s = pk.ref(v, &ok); return ok ? Json(s) : Json(nullptr);
  }
  if (typ == "LazyObjectProperty") return r.i32();
  if (typ == "SoftObjectProperty" || typ == "SoftClassProperty") { Json o = Json::object(); o["path"] = pk.fname(r); o["sub"] = r.fstr(); return o; }
  if (typ == "EnumProperty") return pk.fname(r);
  if (typ == "ByteProperty") { if (tag.enum_name != "None" && size == 8) return pk.fname(r); return r.u8(); }
  if (typ == "DelegateProperty") { Json o = Json::object(); o["obj"] = r.i32(); o["fn"] = pk.fname(r); return o; }
  if (typ == "StructProperty") return struct_value(c, r, tag.struct_name, size, depth, false);
  if (typ == "ArrayProperty") return array_value(c, r, tag, depth);
  if (typ == "SetProperty") { r.i32(); int32_t n = r.i32(); if (n < 0 || n > 5000000) throw Error("set count"); Json a = Json::array(); for (int i = 0; i < n; ++i) a.push_back(elem(c, r, tag.inner, depth)); return a; }
  if (typ == "MapProperty") {
    r.i32(); int32_t n = r.i32(); if (n < 0 || n > 5000000) throw Error("map count"); Json a = Json::array();
    for (int i = 0; i < n; ++i) { Json k = elem(c, r, tag.key, depth); Json v = elem(c, r, tag.val, depth); a.push_back(Json::array({k, v})); }
    return a;
  }
  throw Error("unknown property type " + typ);
}

Json read_tags(Ctx& c, Reader& r, size_t limit, int depth, size_t* end) {
  const Package& pk = c.pk; Json props = Json::object();
  while (r.pos() < limit) {
    std::string name = pk.fname(r);
    if (name == "None") break;
    std::string typ = pk.fname(r); int32_t size = r.i32(), aidx = r.i32(); Tag tag;
    if (size < 0) throw Error("negative property size in " + name);
    if (typ == "StructProperty") { tag.struct_name = pk.fname(r); r.raw(16); }
    else if (typ == "BoolProperty") tag.boolean = r.u8() != 0;
    else if (typ == "ByteProperty" || typ == "EnumProperty") tag.enum_name = pk.fname(r);
    else if (typ == "ArrayProperty" || typ == "SetProperty") tag.inner = pk.fname(r);
    else if (typ == "MapProperty") { tag.key = pk.fname(r); tag.val = pk.fname(r); }
    if (r.u8()) r.raw(16);                                             // property guid
    size_t start = r.pos(); Json v; std::string key = aidx == 0 ? name : name + "[" + std::to_string(aidx) + "]"; c.cur = name;
    try {
      v = value(c, r, typ, tag, size, depth);
      int64_t used = static_cast<int64_t>(r.pos() - start);
      if (typ != "BoolProperty" && used != size) {
        c.issues.push_back(name + "(" + typ + ") consumed " + std::to_string(used) + " of " + std::to_string(size));
        r.seek(start + size);
      }
    } catch (const Error& e) {
      c.issues.push_back(name + "(" + typ + "): " + e.what()); r.seek(start + size);
      v = Json::object(); v["_unparsed"] = typ; v["_size"] = size;
    }
    props[key] = std::move(v);
  }
  if (end) *end = r.pos();
  return props;
}

}  // namespace

PropResult read_props(const Package& pk, Reader& r, size_t limit, const PropOptions& opt) {
  PropResult res; Ctx c{pk, res.issues, opt.rich_refs, opt.typed, ""};
  res.props = read_tags(c, r, limit, 0, &res.end);
  return res;
}

ExportDump dump_export(const Package& pk, const Export& e, const PropOptions& opt) {
  ExportDump d; d.name = e.name; d.cls = e.cls;
  size_t start, end; pk.export_range(e, &start, &end);
  Reader r = pk.reader(start);
  PropResult pr = read_props(pk, r, end, opt);
  d.props = std::move(pr.props); d.issues = std::move(pr.issues); d.native_start = pr.end; d.native_size = static_cast<int64_t>(end) - static_cast<int64_t>(pr.end);
  return d;
}

Json dump_export_json(const Package& pk, const Export& e) {
  ExportDump d = dump_export(pk, e); Json o = Json::object();
  o["name"] = d.name; o["cls"] = d.cls; o["props"] = d.props; o["native_start"] = d.native_start; o["native_size"] = d.native_size; o["issues"] = d.issues;
  return o;
}

}  // namespace ue
