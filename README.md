# UE Asset Viewer

An Android app for browsing, previewing and exporting Unreal Engine 4 assets straight from an **unpacked** game folder
(.uasset / .uexp / .ubulk) — models, textures, skeletons, animations, plus a dates/times finder and text/locres viewer.

## Layout
| Folder | What |
|---|---|
| `core/` | The engine: one C++17 library (`uecore`) that reads UE4 packages, decodes textures, builds GLB meshes/animations, finds dates — no Android dependency, builds and tests standalone. |
| `core/jni/` | `uebridge.cpp` (JNI entry points) + `jni_test.cpp` (a standalone check that exercises the bridge inside an embedded JVM, no device needed). |
| `android/` | The Gradle project (Jetpack Compose UI + `core/` built as a native library via CMake). |
| `golden/` | Reference outputs (hashes, JSON) produced by `reference/ue4tools` on real game files, and `golden/testdata` (a small, redistributable Skeleton + AnimSequence pair) used by CI. |
| `reference/ue4tools` | The original Python prototype. Kept only so the golden files can be regenerated (`core/tests/*_compare.py --make-golden reference/ue4tools`) and to cross-check the C++ port; not part of the shipped app. |
| `docs/` | Architecture notes, the binaries/licenses list, and the milestone plan this was built from. |

## Build

**Core only (Linux/macOS, needs cmake + a C++17 compiler):**
```
cmake -S core -B build -G Ninja && cmake --build build
python3 core/tests/ci_smoke.py build/uecore_cli golden      # data-free checks
```
To check against a real unpacked folder, see `core/tests/run_all.sh` and `core/README.md`.

**Android APK:** open `android/` in Android Studio (SDK 34, NDK 26.1.10909125), or from the command line:
```
cd android && ./gradlew assembleDebug
```
The CMake build of `core/` is wired in automatically through `android/app/src/main/cpp/CMakeLists.txt` — no separate native build step.

**CI (`.github/workflows/ci.yml`)** builds the core, runs the smoke tests under ASan/UBSan, exercises the real JNI bridge inside an
embedded JVM, and builds a debug APK as a downloadable artifact — all on GitHub's own runners, no self-hosted machine needed.

## Status
Engine (`core/`): package/property parsing, textures (incl. crunch), meshes, materials → textured GLB, skeletons, ACL animation → animated
GLB, dates/times finder, text/locres viewer — all verified bit-exact against the Python prototype on real game files (see `core/README.md`).
App (`android/`): library list + search, per-asset info/missing/views, texture viewer with pan/zoom, PNG/GLB export, dates/times dialog,
theme switch. **Not yet built:** the 3D viewer (Filament) and video export — `docs/PROMPTS.md` has the milestone plan for those.
