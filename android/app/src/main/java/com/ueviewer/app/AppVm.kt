package com.ueviewer.app

import android.content.Context
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray

val TABS = listOf("Models", "Textures", "Animations", "Skeletons", "Files")

class AppVm : ViewModel() {
    var handle by mutableStateOf(0L)
    var scanning by mutableStateOf(false)
    var error by mutableStateOf<String?>(null)
    var roots by mutableStateOf("")
    var counts by mutableStateOf<Map<String, Int>>(emptyMap())
    var unreadable by mutableStateOf(0)
    var tab by mutableStateOf("Models")
    var query by mutableStateOf("")
    var items by mutableStateOf<List<Asset>>(emptyList())
    var total by mutableStateOf(0)
    var selected by mutableStateOf<Asset?>(null)
    private var listJob: Job? = null

    /** rootsText: folders separated by ';'. Scanning runs in the native engine on a background thread. */
    fun open(ctx: Context, rootsText: String) {
        if (scanning) return
        roots = rootsText
        ctx.getSharedPreferences("ue", Context.MODE_PRIVATE).edit().putString("roots", rootsText).apply()
        viewModelScope.launch {
            scanning = true
            error = null
            val old = handle
            val h = withContext(Dispatchers.Default) {
                if (old != 0L) Core.nativeClose(old)
                Core.nativeOpen(rootsText)
            }
            if (h == 0L) {
                handle = 0L
                val msg = withContext(Dispatchers.Default) { Core.nativeLastError() }
                error = if (msg.isBlank()) "could not open the folder" else msg
            } else {
                handle = h
                val st = withContext(Dispatchers.Default) { Core.nativeStatus(h) }
                val parsed = parseJson(st)
                val o = parsed.first
                if (o != null) {
                    val c = o.optJSONObject("counts")
                    val m = HashMap<String, Int>()
                    if (c != null) { val it = c.keys(); while (it.hasNext()) { val k = it.next(); m[k] = c.optInt(k) } }
                    counts = m
                    unreadable = o.optInt("unreadable_zstd") + o.optInt("unreadable_other")
                } else {
                    error = parsed.second
                }
                refresh()
            }
            scanning = false
        }
    }

    fun refresh() {
        val h = handle
        if (h == 0L) return
        listJob?.cancel()
        listJob = viewModelScope.launch {
            delay(150)                                                    // debounce typing
            val txt = withContext(Dispatchers.Default) { Core.nativeList(h, tab, query, 0, 400) }
            val parsed = parseJson(txt)
            val o = parsed.first
            if (o != null) {
                items = parseAssets(o.optJSONArray("items") ?: JSONArray())
                total = o.optInt("total")
            } else {
                error = parsed.second
            }
        }
    }

    override fun onCleared() {
        if (handle != 0L) Core.nativeClose(handle)
        super.onCleared()
    }
}

fun savedRoots(ctx: Context): String =
    ctx.getSharedPreferences("ue", Context.MODE_PRIVATE).getString("roots", null) ?: "/storage/emulated/0/UE_Assets"

fun savedTheme(ctx: Context): String = ctx.getSharedPreferences("ue", Context.MODE_PRIVATE).getString("theme", "system") ?: "system"

fun saveTheme(ctx: Context, v: String) {
    ctx.getSharedPreferences("ue", Context.MODE_PRIVATE).edit().putString("theme", v).apply()
}
