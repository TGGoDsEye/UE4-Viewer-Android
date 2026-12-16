crn_decomp.h / crn_defs.h / crnlib.h: Unity fork of the 'crunch' texture decompressor (zlib license), https://github.com/Unity-Technologies/crunch
crn_dump.cpp: tiny CLI around it (built automatically by ue4tex.py: needs clang++/g++).
UE 'PF_ETC2_*_crunched' mips = CRN with ONE extra header byte (header_size 75 instead of 74) right after the height field.
