package moe.n4tsu.ash.ui

import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.*
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.*
import androidx.compose.ui.unit.dp
import moe.n4tsu.ash.*
import moe.n4tsu.ash.R
import droidmony.*
import droidmony.Settings
import kotlinx.coroutines.*
import java.text.DateFormat
import java.util.Date

@Composable private fun Notes.Kind.text() = t(when (this) { Notes.Kind.BEFORE -> R.string.before_updating; Notes.Kind.NEW -> R.string.new_in_it; Notes.Kind.FIXED -> R.string.fixed_in_it; Notes.Kind.SYSTEM -> R.string.container_system; Notes.Kind.KNOWN -> R.string.known_issues })
/** A release's text as it is meant: the line that sums it up, then its parts as lists. */
@Composable private fun NotesText(n: Notes) = Column(verticalArrangement = Arrangement.spacedBy(16.dp)) { val s = MaterialTheme.colorScheme
    if (n.intro.isNotEmpty()) Text(n.intro, style = MaterialTheme.typography.bodyLarge, color = s.onSurface)
    for ((k, l) in n.parts) Column(verticalArrangement = Arrangement.spacedBy(4.dp)) { Text(k.text(), Modifier.semantics { heading() }, if (k == Notes.Kind.BEFORE) s.error else s.primary, style = MaterialTheme.typography.titleSmallEmphasized); for (x in l) Row { Text("•", Modifier.width(16.dp), s.onSurfaceVariant); Text(x, style = MaterialTheme.typography.bodyMedium, color = s.onSurface) } } }

/** What the newer versions bring, and the way to them. */
@Composable fun UpdateDialog(all: List<Release>, close: () -> Unit) { val c = LocalContext.current; val r = all.firstOrNull() ?: return; val lang = Updates.language(c)
    if (Updates.pvr) {
        PvrUpdateDialog(r, close)
        return
    }
    AlertDialog(close, icon = { Art(R.drawable.ic_download, 56.dp) }, title = { Text(t(R.string.droidmony_is_available, r.version)) }, text = { Column(Modifier.verticalScroll(rememberScrollState()), Arrangement.spacedBy(20.dp)) {
        for (x in all) { val n = remember(x, lang) { Notes.read(x.text, lang) }; if (all.size > 1) Text(t(R.string.version_settings, x.version), Modifier.semantics { heading() }, MaterialTheme.colorScheme.onSurface, style = MaterialTheme.typography.titleMediumEmphasized); NotesText(n) } } },
        confirmButton = { Button({ web(c, r.apk.ifEmpty { r.page }); close() }, shapes = ButtonDefaults.shapes()) { Text(t(R.string.download)) } },
        dismissButton = { TextButton({ Store.app(c, Settings.LATER, "${r.version}"); close() }, shapes = ButtonDefaults.shapes()) { Text(t(R.string.later)) } }) }

private val Changed.Area.sign get() = when (this) { Changed.Area.RECOVERY -> R.drawable.ic_build; Changed.Area.GPU -> R.drawable.ic_memory; Changed.Area.SCREEN -> R.drawable.ic_fullscreen; Changed.Area.SOUND -> R.drawable.ic_volume_up; Changed.Area.VIDEO -> R.drawable.ic_play_arrow; Changed.Area.CAMERA -> R.drawable.ic_camera; Changed.Area.WIFI -> R.drawable.ic_wifi; Changed.Area.SIM -> R.drawable.ic_signal_cellular_alt; Changed.Area.SECURITY -> R.drawable.ic_lock; Changed.Area.MOUSE -> R.drawable.ic_tune; Changed.Area.LIBRARY -> R.drawable.ic_layers; Changed.Area.START -> R.drawable.ic_settings }
private val Changed.Area.text get() = when (this) { Changed.Area.RECOVERY -> R.string.area_recovery; Changed.Area.GPU -> R.string.area_gpu; Changed.Area.SCREEN -> R.string.area_screen; Changed.Area.SOUND -> R.string.area_sound; Changed.Area.VIDEO -> R.string.area_video; Changed.Area.CAMERA -> R.string.area_camera; Changed.Area.WIFI -> R.string.area_wifi; Changed.Area.SIM -> R.string.area_sim; Changed.Area.SECURITY -> R.string.area_security; Changed.Area.MOUSE -> R.string.area_mouse; Changed.Area.LIBRARY -> R.string.area_library; Changed.Area.START -> R.string.area_start }

/** What one upgrade of a container has changed in its system: in words, if the release said it, and by the files. */
@Composable fun UpgradePage(d: Device, number: Int, back: () -> Unit) { val c = LocalContext.current; val l = LocalLive.current
    class Seen(val e: Record.Event, val files: List<Changed>?, val words: List<Pair<Version, List<String>>>)
    val x by produceState<Seen?>(null, d.id, number) { value = withContext(Dispatchers.IO) { val f = Store.folder(c, d.id); Record.events(Record.read(f)).getOrNull(number - 1)?.let { e -> val a = Version.of(e.from); val b = Version.of(e.to)
        Seen(e, Record.changes(f, number), if (a == null || b == null) emptyList() else Updates.known(c).filter { it.version > a && it.version <= b }.map { it.version to Notes.read(it.text, Updates.language(c))[Notes.Kind.SYSTEM] }.filter { it.second.isNotEmpty() }) } } }
    Page(t(R.string.upgrade_details), back, d.name) { p -> Column(p) { val s = x ?: return@Column; val e = s.e
        Group { info(R.drawable.ic_info, "Droidmony", (if (e.from.isEmpty() || e.from == e.to) "" else e.from + " → ") + e.to); info(R.drawable.ic_schedule, t(R.string.time), DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(e.at))); if (e.old != e.new) info(R.drawable.ic_account_tree, t(R.string.format_of_the_container), "${e.old} → ${e.new}") }
        if (s.words.isNotEmpty()) Group(t(R.string.what_has_changed)) { for ((v, w) in s.words) for (i in w) line(R.drawable.ic_check_circle, i, if (s.words.size > 1) "$v" else null) }
        val f = s.files; if (f == null) Nothing(R.drawable.ic_description, t(R.string.no_list_of_files), t(R.string.which_files_an_upgrade_changes)) else if (f.isEmpty()) Nothing(R.drawable.ic_check_circle, t(R.string.no_file_has_changed), "")
        else Group(t(R.string.changed_system_files), t(R.string.apps_data_and_settings_were)) { for ((a, m) in f.groupBy { it.area }.entries.sortedWith(compareBy({ it.key == Changed.Area.RECOVERY }, { it.key }))) line(a.sign, l.t(a.text), m.joinToString("\n") { l.t(when (it.how) { Changed.How.ADDED -> R.string.file_added; Changed.How.CHANGED -> R.string.file_changed; Changed.How.REMOVED -> R.string.file_removed }, it.path.substringAfterLast('/')) }) }
    } } }

@Composable private fun PvrUpdateDialog(r: Release, close: () -> Unit) {
    val c = LocalContext.current
    val scope = rememberCoroutineScope()
    var job by remember { mutableStateOf<kotlinx.coroutines.Job?>(null) }
    var bytes by remember { mutableLongStateOf(0) }
    var began by remember { mutableLongStateOf(0) }
    var error by remember { mutableStateOf("") }
    var file by remember { mutableStateOf<java.io.File?>(null) }
    val ja = Updates.language(c) == "ja"
    fun words(j: String, en: String) = if (ja) j else en
    val current = c.packageManager.getPackageInfo(c.packageName, 0).longVersionCode
    AlertDialog(onDismissRequest = { job?.cancel(); close() },
        title = { Text("PVR $current → ${r.label}") },
        text = { Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("${r.published} · ${Meter.size(r.size)}")
            NotesText(Notes.read(r.text, Updates.language(c)))
            if (job != null) {
                LinearProgressIndicator(progress = { (bytes.toFloat() / r.size).coerceIn(0f, 1f) })
                val seconds = (android.os.SystemClock.elapsedRealtime() - began).coerceAtLeast(1) / 1000.0
                val speed = (bytes / seconds).toLong().coerceAtLeast(1)
                Text(if (bytes == r.size) words("検証中", "Verifying") else "${Meter.size(speed)}/s · ${(r.size - bytes) / speed}s")
            }
            if (file != null) Text(words("検証済み", "Verified"))
            if (error.isNotEmpty()) Text(error, color = MaterialTheme.colorScheme.error)
        } },
        confirmButton = {
            Button(enabled = job == null, onClick = {
                error = ""
                bytes = 0
                began = android.os.SystemClock.elapsedRealtime()
                job = scope.launch {
                    try {
                        val verified = withContext(Dispatchers.IO) {
                            PvrDownload.fetch(c, r) { bytes = it }
                        }
                        file = verified
                        if (withContext(Dispatchers.IO) { Store.running().isNotEmpty() } || Installer.jobs.any { it.running }) {
                            error = words("HarmonyOSを終了し、処理の完了を待ってから更新して下さい。", "Stop HarmonyOS and wait for active jobs to finish before installing.")
                        } else PvrDownload.install(c, verified)
                    } catch (e: CancellationException) {
                        throw e
                    } catch (e: Exception) {
                        error = words("更新できませんでした", "Update failed") + " · " + (e.localizedMessage ?: "")
                    } finally { job = null }
                }
            }) { Text(if (file == null) words("ダウンロード", "Download") else words("インストール", "Install")) }
        },
        dismissButton = { TextButton(onClick = { job?.cancel(); close() }) { Text(t(R.string.cancel)) } })
}
