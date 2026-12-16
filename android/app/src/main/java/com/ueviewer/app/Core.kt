package com.ueviewer.app

/** JNI bridge to the C++ engine (core/jni/uebridge.cpp). All calls are serialised natively; call them from a background thread. */
object Core {
    init { System.loadLibrary("uebridge") }

    @JvmStatic external fun nativeOpen(roots: String): Long
    @JvmStatic external fun nativeClose(h: Long)
    @JvmStatic external fun nativeLastError(): String
    @JvmStatic external fun nativeStatus(h: Long): String
    @JvmStatic external fun nativeList(h: Long, cat: String, query: String, offset: Int, limit: Int): String
    @JvmStatic external fun nativeViews(h: Long, id: String): String
    @JvmStatic external fun nativeModelInfo(h: Long, id: String): String
    @JvmStatic external fun nativeSkeletonInfo(h: Long, id: String): String
    @JvmStatic external fun nativeAnimInfo(h: Long, id: String): String
    @JvmStatic external fun nativeTimes(h: Long, id: String, deep: Boolean): String
    @JvmStatic external fun nativeText(h: Long, id: String): String
    @JvmStatic external fun nativeThumb(h: Long, id: String, maxDim: Int): ByteArray?
    @JvmStatic external fun nativeTexturePng(h: Long, id: String, mip: Int, nz: String): ByteArray?
    @JvmStatic external fun nativeModelGlb(h: Long, id: String, textured: Boolean): ByteArray?
    @JvmStatic external fun nativeAnimGlb(h: Long, anim: String, mesh: String, textured: Boolean): ByteArray?
}
