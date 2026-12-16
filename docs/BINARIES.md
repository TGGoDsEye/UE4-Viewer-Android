# Binaries / libraries checklist (Android arm64-v8a)
"Build" = compile with the NDK inside CMake (source in the app repo). "Maven" = Gradle dependency, nothing to compile.

| # | Need | Library / binary | License | How to get | Used for |
|---|---|---|---|---|---|
| 1 | Toolchain | Android Studio or AndroidIDE, JDK 17, Android SDK 34, NDK r26+, CMake 3.22+ | - | developer.android.com | build the app |
| 2 | Texture decode (ETC1/2, EAC R11/RG11, BCn, ASTC, PVRTC, ATC) | texture2ddecoder C++ sources (K0lb3/texture2ddecoder) | MIT | build | all textures |
| 3 | Crunch textures | Unity fork of crunch: `crn_decomp.h`, `crn_defs.h`, `crnlib.h` (Unity-Technologies/crunch, branch unity) - already in `ue4tools/crn/` | zlib | build (header-only) | `*_crunched` mips |
| 4 | Animation | ACL v1.2.1 (nfrechette/acl) + RTM (nfrechette/rtm) headers - see `acl_dump.cpp` | MIT | build (header-only) | AnimSequence tracks |
| 5 | Inflate | zlib (ships with Android NDK: `-lz`) | zlib | built in | compressed mips/blocks |
| 6 | AES-256 | `javax.crypto` AES/ECB/NoPadding (built in) | - | built in | only if you have the AES key |
| 7 | zstd | libzstd (facebook/zstd) | BSD | build | only if the zstd DICTIONARY (id 0x305a9c36) is found - without it the 42+ files stay unreadable |
| 8 | Oodle | proprietary, cannot be bundled | - | only from the game's own libs if your paks use Oodle | not needed for the sample data (zlib only) |
| 9 | Audio wem -> ogg | EITHER **wem2ogg** (Rust crate, one step, needs `cargo` + `rustup target add aarch64-linux-android`) OR **ww2ogg** + **revorb** with `packed_codebooks_aoTuV_603.bin` + libogg + libvorbis (xiph.org) | MIT/BSD | build | Wwise Vorbis .wem (tested: wem2ogg output decodes, 48 kHz mono) |
| 10 | Audio, more codecs (optional, recommended) | vgmstream (vgmstream/vgmstream, `libvgmstream`) | ISC | build | Wwise Opus/ADPCM/PCM and unknown wem variants -> PCM -> WAV |
| 11 | Audio "ADM2" entries (Vehicle banks) | unknown custom format - needs reverse engineering, no library | - | later | skipped for now |
| 12 | Audio playback | `MediaPlayer` / ExoPlayer (Media3) | Apache-2 | Maven `androidx.media3:media3-exoplayer` | preview |
| 13 | 3D renderer | Filament: `com.google.android.filament:filament-android`, `gltfio-android`, `filament-utils-android` | Apache-2 | Maven | 3D view, skinning, animation, offscreen render |
| 14 | glTF writer | own (see ue4mesh.write_glb) or tinygltf (syoyo/tinygltf) | MIT | build | GLB export |
| 15 | PNG / TGA writer | `android.graphics.Bitmap.compress` or stb_image_write.h (nothings/stb) | public domain | built in / build | texture export |
| 16 | Video | `MediaCodec` + `MediaMuxer` (H.264 / H.265) | built in | built in | animation -> MP4. Avoid FFmpeg: large, license issues, FFmpegKit retired |
| 17 | JSON | nlohmann/json (C++) , kotlinx.serialization (Kotlin) | MIT/Apache | build / Maven | JNI payloads |
| 18 | DB | Room (AndroidX) | Apache-2 | Maven | catalog |
| 19 | UI | Jetpack Compose + Material3, Coil (thumbnails) | Apache-2 | Maven | screens |
| 20 | Files | Storage Access Framework / `MANAGE_EXTERNAL_STORAGE` for big unpacked folders | - | manifest | read asset folders |

Not possible / do not bother: Autodesk FBX SDK (proprietary) -> export GLB/OBJ, optionally PSK/PSA; a pure Python wheel set (Chaquopy) for texture2ddecoder is unverified.
Python reference tooling (desktop/Termux only): pillow, numpy, texture2ddecoder, zstandard, wem2ogg.
