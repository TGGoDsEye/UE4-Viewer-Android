package com.ueviewer.app

import org.json.JSONArray
import org.json.JSONObject

data class Asset(val id: String, val name: String, val cls: String, val cat: String, val rel: String, val size: Long, val x: Int)

fun JSONObject.str(key: String): String = if (has(key) && !isNull(key)) optString(key) else ""
fun JSONArray.strings(): List<String> = (0 until length()).map { optString(it) }
fun JSONArray.objects(): List<JSONObject> = (0 until length()).mapNotNull { optJSONObject(it) }

fun parseAssets(arr: JSONArray): List<Asset> = arr.objects().map {
    Asset(it.str("id"), it.str("name"), it.str("cls"), it.str("cat"), it.str("rel"), it.optLong("size"), it.optInt("x", 1))
}

/** Parses a JSON answer of the engine: (object, null) on success, (null, message) when the engine answered {"error": ...}. */
fun parseJson(text: String): Pair<JSONObject?, String?> {
    return try {
        val o = JSONObject(text)
        if (o.has("error")) Pair(null, o.optString("error")) else Pair(o, null)
    } catch (e: Exception) {
        Pair(null, "bad JSON from engine: ${e.message}")
    }
}

fun humanSize(n: Long): String = when {
    n >= 1048576L -> String.format("%.1f MB", n / 1048576.0)
    n >= 1024L -> String.format("%.1f KB", n / 1024.0)
    else -> "$n B"
}
