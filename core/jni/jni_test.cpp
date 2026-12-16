#include <jni.h>
#include <cstdio>
#include <cstring>
#include <string>
#include "nlohmann/json.hpp"
extern "C" {
jlong Java_com_ueviewer_app_Core_nativeOpen(JNIEnv*, jclass, jstring);
void Java_com_ueviewer_app_Core_nativeClose(JNIEnv*, jclass, jlong);
jstring Java_com_ueviewer_app_Core_nativeLastError(JNIEnv*, jclass);
jstring Java_com_ueviewer_app_Core_nativeStatus(JNIEnv*, jclass, jlong);
jstring Java_com_ueviewer_app_Core_nativeList(JNIEnv*, jclass, jlong, jstring, jstring, jint, jint);
jstring Java_com_ueviewer_app_Core_nativeViews(JNIEnv*, jclass, jlong, jstring);
jstring Java_com_ueviewer_app_Core_nativeModelInfo(JNIEnv*, jclass, jlong, jstring);
jstring Java_com_ueviewer_app_Core_nativeSkeletonInfo(JNIEnv*, jclass, jlong, jstring);
jstring Java_com_ueviewer_app_Core_nativeAnimInfo(JNIEnv*, jclass, jlong, jstring);
jstring Java_com_ueviewer_app_Core_nativeTimes(JNIEnv*, jclass, jlong, jstring, jboolean);
jstring Java_com_ueviewer_app_Core_nativeText(JNIEnv*, jclass, jlong, jstring);
jbyteArray Java_com_ueviewer_app_Core_nativeThumb(JNIEnv*, jclass, jlong, jstring, jint);
jbyteArray Java_com_ueviewer_app_Core_nativeTexturePng(JNIEnv*, jclass, jlong, jstring, jint, jstring);
jbyteArray Java_com_ueviewer_app_Core_nativeModelGlb(JNIEnv*, jclass, jlong, jstring, jboolean);
jbyteArray Java_com_ueviewer_app_Core_nativeAnimGlb(JNIEnv*, jclass, jlong, jstring, jstring, jboolean);
}
using Json = nlohmann::json;
static JNIEnv* env; static int ok = 0, bad = 0;
static void check(bool c, const char* what) { if (c) ++ok; else { ++bad; std::printf("FAIL %s\n", what); } }
static std::string S(jstring s) { if (!s) return ""; const char* c = env->GetStringUTFChars(s, nullptr); std::string r = c; env->ReleaseStringUTFChars(s, c); return r; }
static jstring J(const std::string& s) { return env->NewStringUTF(s.c_str()); }
static std::string B(jbyteArray a, size_t* n = nullptr) { if (!a) return ""; jsize l = env->GetArrayLength(a); std::string r(static_cast<size_t>(l), 0); env->GetByteArrayRegion(a, 0, l, reinterpret_cast<jbyte*>(&r[0])); if (n) *n = r.size(); return r; }
static std::string find_id(jlong h, const char* cat, const char* q) { Json l = Json::parse(S(Java_com_ueviewer_app_Core_nativeList(env, nullptr, h, J(cat), J(q), 0, 1))); return l["items"].empty() ? "" : l["items"][0]["id"].get<std::string>(); }

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  JavaVM* vm; JavaVMInitArgs args; JavaVMOption opt[1]; opt[0].optionString = const_cast<char*>("-Xcheck:jni"); args.version = JNI_VERSION_1_8; args.nOptions = 1; args.options = opt; args.ignoreUnrecognized = JNI_TRUE;
  if (JNI_CreateJavaVM(&vm, reinterpret_cast<void**>(&env), &args) != JNI_OK) { std::printf("cannot start JVM\n"); return 3; }
  jlong h = Java_com_ueviewer_app_Core_nativeOpen(env, nullptr, J(argv[1])); check(h != 0, "open");
  Json st = Json::parse(S(Java_com_ueviewer_app_Core_nativeStatus(env, nullptr, h))); check(st["total"].get<int>() > 0, "status total"); std::printf("status %s\n", st.dump().c_str());
  Json l = Json::parse(S(Java_com_ueviewer_app_Core_nativeList(env, nullptr, h, J("Textures"), J("pet"), 0, 5))); check(l.contains("total") && l.contains("items"), "list returns total + items");
  std::string tex = find_id(h, "Textures", "T_Pet_int_032_Football_D");
  if (!tex.empty()) {
    size_t n = 0; std::string png = B(Java_com_ueviewer_app_Core_nativeThumb(env, nullptr, h, J(tex), 64), &n); check(n > 100 && png.compare(1, 3, "PNG") == 0, "thumbnail png");
    png = B(Java_com_ueviewer_app_Core_nativeTexturePng(env, nullptr, h, J(tex), 0, J("a")), &n); check(n > 1000 && png.compare(1, 3, "PNG") == 0, "texture png"); std::printf("texture png %zu bytes\n", n);
    Json v = Json::parse(S(Java_com_ueviewer_app_Core_nativeViews(env, nullptr, h, J(tex)))); check(v["views"].size() >= 1, "texture views");
  } else std::printf("(texture T_Pet_int_032_Football_D not in roots - skipped)\n");
  std::string sk = find_id(h, "Skeletons", "CH_Base"); if (!sk.empty()) { Json i = Json::parse(S(Java_com_ueviewer_app_Core_nativeSkeletonInfo(env, nullptr, h, J(sk)))); check(i["bones"].size() == 98, "skeleton bones 98"); }
  std::string an = find_id(h, "Animations", "NJ_Run"); std::string mesh = find_id(h, "Models", "AT_F_Jacket_1048_int_DT");
  if (!an.empty()) {
    Json i = Json::parse(S(Java_com_ueviewer_app_Core_nativeAnimInfo(env, nullptr, h, J(an)))); check(i["frames"].get<int>() == 17, "NJ_Run frames"); check(i["skeleton_asset"].get<bool>(), "NJ_Run skeleton asset found");
    if (!mesh.empty()) { size_t n = 0; std::string g = B(Java_com_ueviewer_app_Core_nativeAnimGlb(env, nullptr, h, J(an), J(mesh), JNI_FALSE), &n); check(n > 10000 && g.compare(0, 4, "glTF") == 0, "animated glb"); std::printf("animated glb %zu bytes\n", n); }
  }
  if (!mesh.empty()) {
    Json v = Json::parse(S(Java_com_ueviewer_app_Core_nativeViews(env, nullptr, h, J(mesh)))); check(v.contains("views"), "model views");
    Json i = Json::parse(S(Java_com_ueviewer_app_Core_nativeModelInfo(env, nullptr, h, J(mesh)))); check(i["kind"] == "SkeletalMesh", "model info kind");
    size_t n = 0; std::string g = B(Java_com_ueviewer_app_Core_nativeModelGlb(env, nullptr, h, J(mesh), JNI_TRUE), &n); check(n > 10000 && g.compare(0, 4, "glTF") == 0, "model glb"); std::printf("model glb %zu bytes\n", n);
  }
  std::string f = find_id(h, "Files", "pubgm_patch"); if (!f.empty()) {
    Json t = Json::parse(S(Java_com_ueviewer_app_Core_nativeTimes(env, nullptr, h, J(f), JNI_FALSE))); check(t["total"].get<int>() >= 1, "times in text file");
    Json x = Json::parse(S(Java_com_ueviewer_app_Core_nativeText(env, nullptr, h, J(f)))); check(x.contains("kind"), "text view");
  }
  Json e = Json::parse(S(Java_com_ueviewer_app_Core_nativeViews(env, nullptr, h, J("nope")))); check(e.contains("error"), "unknown id -> error json");
  jbyteArray none = Java_com_ueviewer_app_Core_nativeThumb(env, nullptr, h, J("nope"), 64); check(none == nullptr && !S(Java_com_ueviewer_app_Core_nativeLastError(env, nullptr)).empty(), "unknown id -> null + last error");
  Java_com_ueviewer_app_Core_nativeClose(env, nullptr, h);
  std::printf("JNI bridge checks: passed %d failed %d\n", ok, bad); vm->DestroyJavaVM(); return bad ? 1 : 0;
}
