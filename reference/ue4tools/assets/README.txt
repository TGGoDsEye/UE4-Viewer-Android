FIXED FOLDER - put your unpacked files here (.uasset + .uexp + .ubulk, .wem/.bnk, .json/.txt/.locres ...). Sub-folders are fine.
python webviewer.py scans this folder every start and re-scans automatically when files are added/removed.
CH_Base_SK_Skeleton.* is already here: animations of the CH_Base character need it (track -> bone mapping).
CH_Base_SK_PhysicsAsset*.uasset are NOT needed and not readable: their header is zstd-compressed with a custom dictionary (id 0x305a9c36).
