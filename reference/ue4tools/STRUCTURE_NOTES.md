# Verified file structure (sample unpack.zip: 898 packages, measured with ue4audit.py + byte accounting)
`python ue4audit.py <folder>` re-runs all of this. Property issues in the kept classes: **0**. Native payload fully accounted for (below).

## Package (.uasset + .uexp)  — identical in all 856 readable packages
legacy -7 | FileVersionUE4 = 0 (cooked, unversioned header) | 0 custom versions | pkg flags 0x80000000 (6x 0x80040000) | name table = FString + 4-byte hash | export entry 104 B |
.uasset size == TotalHeaderSize | export data lives in .uexp | .uexp ends with 0x9E2A83C1 (855/855) | bulk data: .ubulk (34 files) / .uptnl.
Unreadable headers: 42 = random bytes (AES-encrypted, mostly BP/ABP). PhysicsAsset uploads: zstd frame (28 B5 2F FD), dictionary id 0x305a9c36 -> needs that dictionary, not needed for viewing.

## Per class (props = tagged properties; native = bytes after them)
| Class | n | props seen | native payload | accounted |
|---|---|---|---|---|
| Texture2D | 37 | ImportedSize, LightingGuid, LODGroup, SRGB, CompressionSettings | platform data: PF_ name, size, N mips (inline / .ubulk / end) | 100% (0 B left). ETC2 RGB/RGBA/R11 + *_crunched |
| PaperSprite | 256 | SourceUV, SourceDimension, SourceTexture, DefaultMaterial, PixelsPerUnrealUnit, BodySetup, BakedRenderData | none (atlas crop) | n/a |
| SkeletalMesh | 84 | Skeleton, LODInfo[], bHasVertexColors, CullingScreenSize, PhysicsAsset | LODs, bones, pose | 84/84, constant 4 B tail |
| StaticMesh | 13 | StaticMaterials, LightMap*, CullingScreenSize, ExtendedBounds | LODs | 13/13, constant 114 B tail (bounds floats + flags, not needed) |
| MaterialInstanceConstant | 67 | Parent, Scalar/Vector/TextureParameterValues, PhysMaterial, TextureStreamingData, BasePropertyOverrides | 33: 4 B; 34: cooked shader resource 44 KB-1 MB (bHasStaticPermutationResource) | not needed |
| Skeleton | 8+1 | BoneTree (retarget mode per bone), VirtualBoneGuid, Sockets, SlotGroups | ref skeleton (names, parents, poses) + tail = N, name->index map (12 B/bone) + 40..61 B | bones yes, tail understood |
| SkeletalMeshSocket | 53 (CH_Base) | SocketName, BoneName, RelativeLocation/Rotation/Scale | 4 B | 100% |
| AnimSequence | 5 | NumFrames, SequenceLength, Skeleton, TrackToSkeletonMapTable | pre block (GUID + track tables, 156-284 B) + ACL v4 clip + 4 B | 100% |
Skeleton vs mesh: a mesh keeps a SUBSET of the skeleton bones in another order (67 of 98 bones, only 3/32 meshes share the order) -> animations REQUIRE the Skeleton asset (no guessing).
Unused classes with remaining reader gaps (not needed): MovieScene*/WidgetAnimation/CurveFloat native structs, Blueprint default FTransform.

## Crunched textures (PF_ETC2_*_crunched)
Each mip = one CRN (Unity crunch) blob; header 75 B instead of 74 (1 extra byte after height). Remove it, pad 1 byte after the header, decode with crnd (crn/) -> ETC2 blocks.

## Audio / text
.bnk: BKHD, DIDX (id, offset, size), DATA, HIRC. Embedded: RIFF .wem (Wwise Vorbis 0xFFFF, 48 kHz) or custom "ADM2". .locres v1 (namespaces -> key/hash/index, string array at offset). .lua = compiled bytecode (often scrambled).
