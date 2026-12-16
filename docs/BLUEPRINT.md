# UE Asset Viewer - native Android app blueprint
Reference engine = the Python tools in `ue4tools/` (working, tested on real data). The app = a native port of that engine + a native UI.
`golden/golden.json` = oracle: for 45 real assets the exact info / views / missing lists / RGBA hashes / GLB stats the ported engine must reproduce (`python golden.py <folder> <out>` regenerates it).

Files: ARCHITECTURE.md (layers, engine API, view ladder, smart filter, UI, export) - BINARIES.md (every library / binary) - PROMPTS.md (milestone prompts for your code-assist app).

## Decisions (change only if you have a reason)
| Topic | Choice | Why |
|---|---|---|
| Language | Kotlin (UI) + C++17 core via NDK/JNI | no Python on phone, fast, one parser for everything |
| Target | Android 8+ (API 26), arm64-v8a only | all modern phones |
| UI | Jetpack Compose | resizable panes, themes are easy |
| 3D | Google Filament + gltfio (Maven AARs) | native, skinned meshes + animation + PBR, renders to any Surface (screen or video encoder) |
| Video | MediaCodec + MediaMuxer (built in) | no ffmpeg needed, H.264/H.265, any size/fps the phone's encoder allows |
| Audio | wem -> ogg/wav in C++ (vgmstream or ww2ogg+libvorbis), play with MediaPlayer | see BINARIES.md |
| Index | SQLite (Room) + fingerprint | instant start, incremental re-scan |
| Fast MVP shortcut | Chaquopy (embedded Python) running `ue4tools` | only if `texture2ddecoder` wheel is available for it - NOT verified, so the plan is C++ |
