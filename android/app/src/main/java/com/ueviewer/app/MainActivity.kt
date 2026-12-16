package com.ueviewer.app

import android.Manifest
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.BitmapFactory
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.provider.Settings
import android.util.LruCache
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTransformGestures
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.ScrollableTabRow
import androidx.compose.material3.Surface
import androidx.compose.material3.Tab
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import androidx.lifecycle.viewmodel.compose.viewModel
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONObject

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent { UeApp() }
    }
}

object ThumbCache {
    private val cache = LruCache<String, ImageBitmap>(300)
    fun get(id: String): ImageBitmap? = cache.get(id)
    fun put(id: String, b: ImageBitmap) { cache.put(id, b) }
}

fun hasStorageAccess(ctx: Context): Boolean =
    if (Build.VERSION.SDK_INT >= 30) Environment.isExternalStorageManager()
    else ContextCompat.checkSelfPermission(ctx, Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED

@Composable
fun UeApp(vm: AppVm = viewModel()) {
    val ctx = LocalContext.current
    var theme by remember { mutableStateOf(savedTheme(ctx)) }
    var access by remember { mutableStateOf(hasStorageAccess(ctx)) }
    LifecycleEventEffect(Lifecycle.Event.ON_RESUME) { access = hasStorageAccess(ctx) }
    val dark = when (theme) { "dark" -> true; "light" -> false; else -> isSystemInDarkTheme() }
    val sel = vm.selected
    MaterialTheme(colorScheme = if (dark) darkColorScheme() else lightColorScheme()) {
        Surface(Modifier.fillMaxSize()) {
            if (!access) PermissionScreen()
            else if (vm.handle == 0L) SetupScreen(vm)
            else if (sel != null) DetailScreen(vm, sel)
            else LibraryScreen(vm, theme) { t -> theme = t; saveTheme(ctx, t) }
        }
    }
}

@Composable
fun PermissionScreen() {
    val ctx = LocalContext.current
    val legacy = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { }
    Column(Modifier.fillMaxSize().padding(24.dp), verticalArrangement = Arrangement.Center) {
        Text("Storage access needed", fontSize = 22.sp)
        Text("The app reads your unpacked asset folders directly (.uasset / .uexp / .ubulk). Allow \"All files access\" for this app.", Modifier.padding(vertical = 12.dp))
        Button(onClick = {
            if (Build.VERSION.SDK_INT >= 30) {
                val i = Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + ctx.packageName))
                try { ctx.startActivity(i) } catch (e: Exception) { ctx.startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)) }
            } else {
                legacy.launch(Manifest.permission.READ_EXTERNAL_STORAGE)
            }
        }) { Text("Grant access") }
    }
}

@Composable
fun SetupScreen(vm: AppVm) {
    val ctx = LocalContext.current
    var path by remember { mutableStateOf(savedRoots(ctx)) }
    Column(Modifier.fillMaxSize().padding(24.dp), verticalArrangement = Arrangement.Center) {
        Text("UE Asset Viewer", fontSize = 24.sp)
        Text("Folder with your unpacked files (several folders: separate with ;)", Modifier.padding(vertical = 12.dp))
        OutlinedTextField(value = path, onValueChange = { path = it }, modifier = Modifier.fillMaxWidth(), singleLine = true, label = { Text("Folder path") })
        Row(Modifier.padding(top = 16.dp), verticalAlignment = Alignment.CenterVertically) {
            Button(enabled = !vm.scanning && path.isNotBlank(), onClick = { vm.open(ctx, path.trim()) }) { Text("Open") }
            if (vm.scanning) {
                CircularProgressIndicator(Modifier.padding(start = 16.dp).size(28.dp))
                Text("  scanning...")
            }
        }
        val err = vm.error
        if (err != null) Text(err, color = MaterialTheme.colorScheme.error, modifier = Modifier.padding(top = 12.dp))
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun LibraryScreen(vm: AppVm, theme: String, onTheme: (String) -> Unit) {
    val ctx = LocalContext.current
    var settings by remember { mutableStateOf(false) }
    Scaffold(topBar = {
        TopAppBar(title = { Text("UE Asset Viewer") }, actions = {
            TextButton(onClick = { vm.open(ctx, vm.roots) }) { Text("Rescan") }
            TextButton(onClick = { settings = true }) { Text("Settings") }
        })
    }) { pad ->
        Column(Modifier.padding(pad).fillMaxSize()) {
            ScrollableTabRow(selectedTabIndex = TABS.indexOf(vm.tab).coerceAtLeast(0)) {
                TABS.forEach { t -> Tab(selected = vm.tab == t, onClick = { vm.tab = t; vm.refresh() }, text = { Text(t + " " + (vm.counts[t] ?: 0)) }) }
            }
            OutlinedTextField(value = vm.query, onValueChange = { vm.query = it; vm.refresh() }, modifier = Modifier.fillMaxWidth().padding(8.dp), singleLine = true, label = { Text("Search") })
            if (vm.unreadable > 0) Text("${vm.unreadable} package(s) have encrypted / compressed headers and cannot be read", Modifier.padding(horizontal = 12.dp), fontSize = 12.sp, color = MaterialTheme.colorScheme.error)
            if (vm.total > vm.items.size) Text("showing ${vm.items.size} of ${vm.total} - refine the search", Modifier.padding(horizontal = 12.dp), fontSize = 12.sp)
            LazyColumn(Modifier.fillMaxSize()) {
                items(vm.items, key = { it.id }) { a -> AssetRow(vm, a) }
            }
        }
    }
    if (settings) {
        AlertDialog(onDismissRequest = { settings = false }, confirmButton = { TextButton(onClick = { settings = false }) { Text("Close") } },
            title = { Text("Settings") }, text = {
                Column {
                    Text("Theme")
                    listOf("system", "dark", "light").forEach { t ->
                        Row(Modifier.fillMaxWidth().clickable { onTheme(t) }, verticalAlignment = Alignment.CenterVertically) {
                            RadioButton(selected = theme == t, onClick = { onTheme(t) })
                            Text(t)
                        }
                    }
                    Text("Folders: " + vm.roots, fontSize = 12.sp, modifier = Modifier.padding(top = 12.dp))
                }
            })
    }
}

@Composable
fun AssetRow(vm: AppVm, a: Asset) {
    Row(Modifier.fillMaxWidth().clickable { vm.selected = a }.padding(horizontal = 12.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(56.dp).background(Color(0x22888888)), contentAlignment = Alignment.Center) {
            if (a.cat == "Textures") Thumb(vm, a)
            else Text(when (a.cat) { "Models" -> "3D"; "Animations" -> "ANIM"; "Skeletons" -> "BONE"; else -> "TXT" }, fontSize = 12.sp)
        }
        Column(Modifier.padding(start = 12.dp)) {
            Text(a.name, fontSize = 15.sp)
            Text(a.cls + " - " + humanSize(a.size) + (if (a.x == 0) " - .uexp missing" else ""), fontSize = 11.sp,
                color = if (a.x == 0) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurfaceVariant)
            Text(a.rel, fontSize = 10.sp, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}

@Composable
fun Thumb(vm: AppVm, a: Asset) {
    val bmp by produceState<ImageBitmap?>(ThumbCache.get(a.id), a.id) {
        if (value == null) {
            val b = withContext(Dispatchers.Default) {
                val png = Core.nativeThumb(vm.handle, a.id, 96)
                if (png == null) null else BitmapFactory.decodeByteArray(png, 0, png.size)?.asImageBitmap()
            }
            if (b != null) ThumbCache.put(a.id, b)
            value = b
        }
    }
    val b = bmp
    if (b != null) Image(b, contentDescription = null, modifier = Modifier.fillMaxSize(), contentScale = ContentScale.Fit)
}

@OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class)
@Composable
fun DetailScreen(vm: AppVm, a: Asset) {
    val ctx = LocalContext.current
    val scope = rememberCoroutineScope()
    BackHandler { vm.selected = null }
    var views by remember(a.id) { mutableStateOf<JSONObject?>(null) }
    var info by remember(a.id) { mutableStateOf<JSONObject?>(null) }
    var text by remember(a.id) { mutableStateOf<String?>(null) }
    var err by remember(a.id) { mutableStateOf<String?>(null) }
    var meshId by remember(a.id) { mutableStateOf<String?>(null) }
    var showTimes by remember(a.id) { mutableStateOf(false) }
    var pending by remember { mutableStateOf<(() -> ByteArray?)?>(null) }
    val saver = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { uri: Uri? ->
        val make = pending
        pending = null
        if (uri != null && make != null) {
            scope.launch {
                val ok = withContext(Dispatchers.IO) {
                    val bytes = make()
                    if (bytes == null) false else {
                        val os = ctx.contentResolver.openOutputStream(uri)
                        if (os != null) { os.use { it.write(bytes) }; true } else false
                    }
                }
                val msg = if (ok) "Saved" else "Export failed: " + withContext(Dispatchers.Default) { Core.nativeLastError() }
                Toast.makeText(ctx, msg, Toast.LENGTH_LONG).show()
            }
        }
    }
    fun export(name: String, make: () -> ByteArray?) { pending = make; saver.launch(name) }

    LaunchedEffect(a.id) {
        withContext(Dispatchers.Default) {
            val v = parseJson(Core.nativeViews(vm.handle, a.id))
            views = v.first
            if (v.second != null) err = v.second
            if (a.cat == "Models") { val r = parseJson(Core.nativeModelInfo(vm.handle, a.id)); info = r.first; if (r.second != null) err = r.second }
            if (a.cat == "Skeletons") { val r = parseJson(Core.nativeSkeletonInfo(vm.handle, a.id)); info = r.first; if (r.second != null) err = r.second }
            if (a.cat == "Animations") {
                val r = parseJson(Core.nativeAnimInfo(vm.handle, a.id))
                info = r.first
                if (r.second != null) err = r.second
                val ms = r.first?.optJSONArray("meshes")?.objects()
                meshId = if (ms != null && ms.isNotEmpty()) ms[0].str("id") else null
            }
            if (a.cat == "Files") {
                val r = parseJson(Core.nativeText(vm.handle, a.id))
                val o = r.first
                text = if (o != null) o.str("kind") + "\n\n" + o.str("text") else null
                if (r.second != null) err = r.second
            }
        }
    }

    Scaffold(topBar = { TopAppBar(title = { Text(a.name, maxLines = 1) }, navigationIcon = { TextButton(onClick = { vm.selected = null }) { Text("Back") } }) }) { pad ->
        Column(Modifier.padding(pad).fillMaxSize().verticalScroll(rememberScrollState()).padding(12.dp)) {
            Text(a.cls + " - " + a.rel, fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurfaceVariant)
            val e = err
            if (e != null) Text(e, color = MaterialTheme.colorScheme.error, modifier = Modifier.padding(vertical = 6.dp))
            val v = views
            if (v != null) {
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    v.optJSONArray("views")?.objects()?.forEach { w ->
                        val ok = w.optBoolean("available")
                        val partial = w.optBoolean("partial")
                        FilterChip(selected = ok && !partial, onClick = {}, enabled = ok, label = { Text(w.str("label") + (if (partial) " (partial)" else "")) })
                    }
                }
                val missing = v.optJSONArray("missing")?.strings() ?: emptyList()
                if (missing.isNotEmpty()) {
                    Text("Missing in the folder:", color = MaterialTheme.colorScheme.error, modifier = Modifier.padding(top = 8.dp))
                    missing.forEach { Text("  - $it", color = MaterialTheme.colorScheme.error, fontSize = 13.sp) }
                }
            }
            Box(Modifier.padding(vertical = 8.dp)) {
                if (a.cat == "Textures") TexturePreview(vm, a)
                else if (a.cat == "Models" || a.cat == "Animations" || a.cat == "Skeletons") Text("3D viewer: next milestone (Filament). Info and export work already.", fontSize = 13.sp)
            }
            if (a.cat == "Textures") {
                Button(onClick = { export(a.name + ".png") { Core.nativeTexturePng(vm.handle, a.id, 0, "a") } }) { Text("Export PNG (full size)") }
            }
            if (a.cat == "Models") {
                Row {
                    Button(onClick = { export(a.name + ".glb") { Core.nativeModelGlb(vm.handle, a.id, true) } }) { Text("Export GLB (textured)") }
                    OutlinedButton(onClick = { export(a.name + ".glb") { Core.nativeModelGlb(vm.handle, a.id, false) } }, modifier = Modifier.padding(start = 8.dp)) { Text("plain") }
                }
            }
            if (a.cat == "Animations") {
                val meshes = info?.optJSONArray("meshes")?.objects() ?: emptyList()
                if (meshes.isEmpty()) Text("No SkeletalMesh for this skeleton in the folder - nothing to animate.", color = MaterialTheme.colorScheme.error)
                meshes.take(12).forEach { m ->
                    Row(Modifier.fillMaxWidth().clickable { meshId = m.str("id") }, verticalAlignment = Alignment.CenterVertically) {
                        RadioButton(selected = meshId == m.str("id"), onClick = { meshId = m.str("id") })
                        Text(m.str("name"), fontSize = 13.sp)
                    }
                }
                val mid = meshId
                Button(enabled = mid != null, onClick = { if (mid != null) export(a.name + ".glb") { Core.nativeAnimGlb(vm.handle, a.id, mid, true) } }) { Text("Export animated GLB") }
            }
            OutlinedButton(onClick = { showTimes = true }, modifier = Modifier.padding(top = 8.dp)) { Text("Dates & times") }
            val inf = info
            if (inf != null) Text(prettyInfo(a, inf), fontSize = 12.sp, modifier = Modifier.padding(top = 12.dp))
            val t = text
            if (t != null) Text(t, fontSize = 12.sp, modifier = Modifier.padding(top = 12.dp))
        }
    }
    if (showTimes) TimesDialog(vm, a) { showTimes = false }
}

fun prettyInfo(a: Asset, o: JSONObject): String {
    val sb = StringBuilder()
    if (a.cat == "Models") {
        sb.append("kind: ${o.str("kind")}\nskeleton: ${o.str("skeleton")}\nbones: ${o.optJSONArray("bones")?.length() ?: 0}\n")
        o.optJSONArray("lods")?.objects()?.forEachIndexed { i, l -> sb.append("LOD$i: ${l.optInt("verts")} verts / ${l.optInt("tris")} tris\n") }
        o.optJSONArray("materials")?.objects()?.forEach { m ->
            sb.append("material ${m.str("slot")} (${m.str("material")})\n")
            m.optJSONArray("textures")?.objects()?.forEach { t -> sb.append("   ${t.str("param")} = ${t.str("name")}${if (t.isNull("id")) "  [missing]" else ""}\n") }
        }
        sb.append("compatible animations: ${o.optJSONArray("anims")?.length() ?: 0}\n")
    } else if (a.cat == "Skeletons") {
        sb.append("bones: ${o.optJSONArray("bones")?.length() ?: 0}   sockets: ${o.optJSONArray("sockets")?.length() ?: 0}\nmeshes using it: ${o.optInt("meshes")}   animations: ${o.optInt("anims")}\n")
        val b = o.optJSONArray("bones")
        if (b != null) for (i in 0 until b.length()) { val e = b.optJSONArray(i); sb.append("$i ${e?.optString(0)}  <- ${e?.optInt(1)}\n") }
    } else if (a.cat == "Animations") {
        sb.append("skeleton: ${o.str("skeleton")} (asset in folder: ${o.optBoolean("skeleton_asset")})\nframes: ${o.opt("frames")}  length: ${o.opt("length")} s\ntracks: ${o.opt("tracks")}\nacl: ${o.optJSONObject("acl")}\n")
    } else {
        sb.append(o.toString(2))
    }
    return sb.toString()
}

@Composable
fun TexturePreview(vm: AppVm, a: Asset) {
    val bmp by produceState<ImageBitmap?>(null, a.id) {
        value = withContext(Dispatchers.Default) {
            val png = Core.nativeTexturePng(vm.handle, a.id, 0, "a")
            if (png == null) null else BitmapFactory.decodeByteArray(png, 0, png.size)?.asImageBitmap()
        }
    }
    var scale by remember { mutableStateOf(1f) }
    var offset by remember { mutableStateOf(Offset.Zero) }
    Box(
        Modifier.fillMaxWidth().height(340.dp).background(Color(0xFF222222)).clipToBounds()
            .pointerInput(Unit) { detectTransformGestures { _, pan, zoom, _ -> scale = (scale * zoom).coerceIn(0.2f, 16f); offset += pan } },
        contentAlignment = Alignment.Center
    ) {
        val b = bmp
        if (b == null) Text("decoding...", color = Color.White)
        else Image(b, contentDescription = null, contentScale = ContentScale.Fit,
            modifier = Modifier.fillMaxSize().graphicsLayer(scaleX = scale, scaleY = scale, translationX = offset.x, translationY = offset.y))
    }
}

@Composable
fun TimesDialog(vm: AppVm, a: Asset, onClose: () -> Unit) {
    var deep by remember { mutableStateOf(false) }
    val res by produceState<JSONObject?>(null, a.id, deep) {
        value = null
        value = withContext(Dispatchers.Default) { parseJson(Core.nativeTimes(vm.handle, a.id, deep)).first }
    }
    AlertDialog(onDismissRequest = onClose, confirmButton = { TextButton(onClick = onClose) { Text("Close") } },
        title = { Text("Dates & times") }, text = {
            Column(Modifier.verticalScroll(rememberScrollState())) {
                TextButton(onClick = { deep = !deep }) { Text(if (deep) "Deep scan ON (low confidence)" else "Deep scan (numeric epochs, noisy)") }
                val r = res
                if (r == null) Text("searching...") else {
                    r.optJSONArray("files")?.objects()?.forEach { f ->
                        Text(f.str("file") + "  (" + humanSize(f.optLong("size")) + ", modified " + (f.optJSONObject("filesystem")?.str("modified") ?: "?") + ")", fontSize = 12.sp)
                        val hits = f.optJSONArray("hits")?.objects() ?: emptyList()
                        if (hits.isEmpty()) Text("   no date/time text found", fontSize = 12.sp)
                        hits.take(60).forEach { h -> Text("   " + h.str("iso").ifBlank { h.str("raw") } + "  [" + h.str("confidence") + "] " + h.str("context").take(70), fontSize = 12.sp) }
                    }
                    r.optJSONArray("typed")?.objects()?.forEach { t -> Text(t.str("export") + "." + t.str("property") + ": " + t.str("iso").ifBlank { t.str("duration") } + " [" + t.str("kind") + "]", fontSize = 12.sp) }
                }
            }
        })
}
