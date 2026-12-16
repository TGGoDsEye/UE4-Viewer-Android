#include <jni.h>
#include <mutex>
#include <string>
#include "uecore/datetime.hpp"
#include "uecore/model.hpp"
#include "uecore/text.hpp"
#include "uecore/util.hpp"

using namespace ue;

namespace {
std::mutex g_mu;
std::string g_err;

std::string str(JNIEnv* env, jstring s) {
  if (!s) return "";
  const char* c = env->GetStringUTFChars(s, nullptr); std::string r = c ? c : ""; if (c) env->ReleaseStringUTFChars(s, c); return r;
}
jstring jstr(JNIEnv* env, const std::string& s) {
  std::string t; t.reserve(s.size());
  for (unsigned char c : s) t += c == 0 ? ' ' : static_cast<char>(c);
  return env->NewStringUTF(t.c_str());
}
jbyteArray jbytes(JNIEnv* env, const std::vector<uint8_t>& v) {
  jbyteArray a = env->NewByteArray(static_cast<jsize>(v.size())); if (!a) return nullptr;
  env->SetByteArrayRegion(a, 0, static_cast<jsize>(v.size()), reinterpret_cast<const jbyte*>(v.data())); return a;
}
Library* lib(jlong h) { return reinterpret_cast<Library*>(h); }

template <class F> jstring json_call(JNIEnv* env, jlong h, F fn) {
  std::lock_guard<std::mutex> lk(g_mu);
  try { if (!h) throw Error("library not open"); return jstr(env, fn(*lib(h)).dump()); }
  catch (const std::exception& e) { return jstr(env, Json{{"error", e.what()}}.dump()); }
}
template <class F> jbyteArray bytes_call(JNIEnv* env, jlong h, F fn) {
  std::lock_guard<std::mutex> lk(g_mu);
  try { if (!h) throw Error("library not open"); return jbytes(env, fn(*lib(h))); }
  catch (const std::exception& e) { g_err = e.what(); return nullptr; }
}
const Asset& need(const Library& L, const std::string& id) { const Asset* a = L.by_id(id); if (!a) throw Error("asset not found: " + id); return *a; }
}  // namespace

extern "C" {

JNIEXPORT jlong JNICALL Java_com_ueviewer_app_Core_nativeOpen(JNIEnv* env, jclass, jstring roots) {
  std::lock_guard<std::mutex> lk(g_mu);
  try {
    std::vector<std::string> r; std::string t = str(env, roots); size_t p = 0;
    while (true) { size_t q = t.find(';', p); std::string one = t.substr(p, q == std::string::npos ? std::string::npos : q - p); if (!one.empty()) r.push_back(one); if (q == std::string::npos) break; p = q + 1; }
    return reinterpret_cast<jlong>(new Library(std::move(r)));
  } catch (const std::exception& e) { g_err = e.what(); return 0; }
}

JNIEXPORT void JNICALL Java_com_ueviewer_app_Core_nativeClose(JNIEnv*, jclass, jlong h) { std::lock_guard<std::mutex> lk(g_mu); delete lib(h); }
JNIEXPORT jstring JNICALL Java_com_ueviewer_app_Core_nativeLastError(JNIEnv* env, jclass) { std::lock_guard<std::mutex> lk(g_mu); return jstr(env, g_err); }

JNIEXPORT jstring JNICALL Java_com_ueviewer_app_Core_nativeStatus(JNIEnv* env, jclass, jlong h) {
  return json_call(env, h, [](Library& L) { return Json{{"counts", L.scan().counts}, {"total", L.scan().assets.size()}, {"unreadable_zstd", L.scan().unreadable_zstd}, {"unreadable_other", L.scan().unreadable_other}}; });
}

JNIEXPORT jstring JNICALL Java_com_ueviewer_app_Core_nativeList(JNIEnv* env, jclass, jlong h, jstring cat, jstring query, jint offset, jint limit) {
  std::string c = str(env, cat), q = lower(str(env, query));
  return json_call(env, h, [&](Library& L) {
    std::vector<const Asset*> hit;
    for (const auto& a : L.scan().assets) { if (!c.empty() && a.cat != c) continue; if (!q.empty() && lower(a.name).find(q) == std::string::npos && lower(a.rel).find(q) == std::string::npos) continue; hit.push_back(&a); }
    Json items = Json::array(); size_t o = static_cast<size_t>(std::max(0, offset)), n = static_cast<size_t>(std::max(0, limit));
    for (size_t i = o; i < hit.size() && i < o + n; ++i) { const Asset& a = *hit[i]; items.push_back({{"id", a.id}, {"name", a.name}, {"cls", a.cls}, {"cat", a.cat}, {"rel", a.rel}, {"size", a.size}, {"x", a.x}}); }
    return Json{{"total", hit.size()}, {"items", items}};
  });
}

#define STR_CALL(NAME, EXPR) \
  JNIEXPORT jstring JNICALL Java_com_ueviewer_app_Core_##NAME(JNIEnv* env, jclass, jlong h, jstring id) { std::string i = str(env, id); return json_call(env, h, [&](Library& L) { const Asset& a = need(L, i); return EXPR; }); }
STR_CALL(nativeViews, L.views(a))
STR_CALL(nativeModelInfo, L.model_info(a))
STR_CALL(nativeSkeletonInfo, L.skeleton_info(a))
STR_CALL(nativeAnimInfo, L.anim_info(a))
#undef STR_CALL

JNIEXPORT jstring JNICALL Java_com_ueviewer_app_Core_nativeTimes(JNIEnv* env, jclass, jlong h, jstring id, jboolean deep) {
  std::string i = str(env, id);
  return json_call(env, h, [&](Library& L) {
    const Asset& a = need(L, i); std::vector<std::string> paths; std::shared_ptr<Package> pk;
    if (a.cat == "Audio" || a.cat == "Files") paths.push_back(a.path);
    else { std::string base = a.path.substr(0, a.path.find_last_of('.')); for (const char* e : {".uasset", ".umap", ".uexp", ".ubulk", ".uptnl"}) { FILE* f = std::fopen((base + e).c_str(), "rb"); if (f) { std::fclose(f); paths.push_back(base + e); } } try { pk = Package::open(a.path); } catch (const std::exception&) {} }
    return find_times(paths, deep == JNI_TRUE, pk.get());
  });
}

JNIEXPORT jstring JNICALL Java_com_ueviewer_app_Core_nativeText(JNIEnv* env, jclass, jlong h, jstring id) {
  std::string i = str(env, id);
  return json_call(env, h, [&](Library& L) { TextView v = text_view(need(L, i).path); return Json{{"kind", v.kind}, {"text", v.text}}; });
}

JNIEXPORT jbyteArray JNICALL Java_com_ueviewer_app_Core_nativeThumb(JNIEnv* env, jclass, jlong h, jstring id, jint max_dim) {
  std::string i = str(env, id); return bytes_call(env, h, [&](Library& L) { return L.thumbnail_png(need(L, i), max_dim); });
}
JNIEXPORT jbyteArray JNICALL Java_com_ueviewer_app_Core_nativeTexturePng(JNIEnv* env, jclass, jlong h, jstring id, jint mip, jstring nz) {
  std::string i = str(env, id), n = str(env, nz); if (n.empty()) n = "a";
  return bytes_call(env, h, [&](Library& L) { return encode_png(L.texture_image(need(L, i), mip, n, nullptr), 4); });
}
JNIEXPORT jbyteArray JNICALL Java_com_ueviewer_app_Core_nativeModelGlb(JNIEnv* env, jclass, jlong h, jstring id, jboolean textured) {
  std::string i = str(env, id);
  return bytes_call(env, h, [&](Library& L) {
    const Asset& a = need(L, i); auto pk = Package::open(a.path);
    if (textured == JNI_TRUE) return convert_model(*pk, L.index(), 0, true).glb;
    const Export* e = nullptr; for (auto& x : pk->exports) if (x.name == a.name && x.cls == a.cls) e = &x;
    if (!e) throw Error("mesh export not found");
    if (a.cls == "SkeletalMesh") { SkeletalMesh m = parse_skeletal_mesh(*pk, *e); return skeletal_to_glb(m, 0, true); }
    StaticMesh m = parse_static_mesh(*pk, *e); return static_to_glb(m, 0, material_names(*pk));
  });
}
JNIEXPORT jbyteArray JNICALL Java_com_ueviewer_app_Core_nativeAnimGlb(JNIEnv* env, jclass, jlong h, jstring anim, jstring mesh, jboolean textured) {
  std::string a = str(env, anim), m = str(env, mesh);
  return bytes_call(env, h, [&](Library& L) { return L.animated_glb(need(L, a), need(L, m), 0, textured == JNI_TRUE, false); });
}

}  // extern "C"
