# Milestone prompts for your code-assist app (do them in order, keep the golden tests green)
Always attach: ARCHITECTURE.md, the relevant `ue4tools/*.py` reference file, and `golden/golden.json`.
Rule for every prompt: "Port <module> to C++17 in /core/<module>, expose it through JNI, and add a test that reproduces the values in golden.json for the same files."

M0 Project: Compose app, CMake + JNI `libuecore.so`, `ue_version()` call from Kotlin, storage permission screen, fixed library folder.
M1 Package + props: port `ue4tex.Package` + `ue4props.py` (mmap, .uasset+.uexp as one buffer). Test: all 856 packages of the sample parse, `issues` empty for kept classes, unreadable = 42.
M2 Catalog + smart filter: port `ue4clean.classify`, fingerprint, Room DB, Library screen (tabs Models/Textures/Animations/Skeletons/Audio/Files, search, grid/list, "Needs attention", Clean button).
M3 Textures: port texture parse + decoders (texture2ddecoder sources + crn_dump header fix), thumbnails, texture viewer (zoom/pan, channels, mips) + PNG/TGA export. Test: RGBA sha256 == golden for every texture and sprite.
M4 Models: port ue4mesh/ue4static -> GLB writer; Filament viewer with orbit camera; info panel. Test: vertex/triangle/joint counts == golden.glb.
M5 Resolve + views + missing: port materials, resolver, `api_views`; textured view with per-slot fallback; missing panel; view chips. Test: views/missing == golden.
M6 Skeleton + animation: Skeleton tab (bones, sockets), ACL decode (acl headers), animated GLB, playback controls.
M7 Video export: Filament offscreen -> MediaCodec input Surface -> MediaMuxer; options resolution/fps/bitrate/camera/background; progress + cancel; foreground service.
M8 Audio: bnk/wem parse, wem->ogg/wav (BINARIES #9/#10), player, export one/all.
M9 Polish: themes (dark/light/system), backgrounds, camera sensitivities/zoom speed, resizable viewer pane, batch export queue, settings screen, crash-safe decoding (catch + show reason, never crash on a bad file).

Status note: M7/M8 audio is skipped by the owner's decision. Added instead: dates/times finder + text/locres view (datetime.cpp, text.cpp, golden/times_golden.json).
