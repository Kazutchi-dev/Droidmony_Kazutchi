package moe.n4tsu.ash

import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import androidx.core.content.FileProvider
import droidmony.Release
import java.io.File
import java.net.URL
import javax.net.ssl.HttpsURLConnection
import java.security.MessageDigest
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

object PvrDownload {
    private const val APP = "moe.n4tsu.ash.pixel.pvr"
    private const val SIGNER = "e6b71d4b0c8891f690fc63e1bddbd5f010b5ab97acd7640bfdc7c6c3d94cb975"
    private val lock = Mutex()
    private fun hex(bytes: ByteArray) = bytes.joinToString("") { "%02x".format(it) }

    private fun java.io.InputStream.readBytesBounded(): ByteArray {
        val result = java.io.ByteArrayOutputStream()
        repeat(512) {
            val next = read()
            if (next < 0) return result.toByteArray()
            result.write(next)
        }
        error("Checksum file too large")
    }

    private fun connect(source: String): HttpsURLConnection {
        var url = URL(source)
        repeat(6) {
            check(url.protocol == "https" && url.userInfo == null && url.port in listOf(-1, 443)
                && url.host in setOf("github.com", "release-assets.githubusercontent.com", "objects.githubusercontent.com"))
            val connection = url.openConnection() as HttpsURLConnection
            connection.instanceFollowRedirects = false
            connection.connectTimeout = 10000
            connection.readTimeout = 15000
            val status = connection.responseCode
            if (status == 200) return connection
            val location = connection.getHeaderField("Location")
            connection.disconnect()
            check(status in 300..399 && location != null) { "HTTP $status" }
            url = URL(url, location)
        }
        error("Too many redirects")
    }

    suspend fun fetch(c: Context, release: Release, progress: (Long) -> Unit): File = lock.withLock {
        val name = "droidmony-pvr-${release.code}.apk"
        check(release.apk == "${Release.PVR}/releases/download/pvr-${release.code}/$name")
        val dir = File(c.cacheDir, "pvr-updates").apply { mkdirs() }
        val file = File(dir, name)
        val temp = File(dir, "$name.part")
        val pm = c.packageManager
        val flags = PackageManager.GET_SIGNING_CERTIFICATES
        val installed = pm.getPackageInfo(APP, flags)
        check(release.code > installed.longVersionCode)
        fun valid(apk: File): Boolean {
            if (apk.length() != release.size) return false
            val incoming = pm.getPackageArchiveInfo(apk.path, flags) ?: return false
            fun signer(info: android.content.pm.PackageInfo) = info.signingInfo?.apkContentsSigners?.singleOrNull()
                ?.let { hex(MessageDigest.getInstance("SHA-256").digest(it.toByteArray())) }
            return incoming.packageName == APP && incoming.longVersionCode == release.code &&
                signer(installed) == SIGNER && signer(incoming) == SIGNER
        }
        val context = currentCoroutineContext()
        fun checksum(apk: File): String {
            val sha = MessageDigest.getInstance("SHA-256")
            apk.inputStream().use { input ->
                val buffer = ByteArray(65536)
                while (true) {
                    context.ensureActive()
                    val n = input.read(buffer)
                    if (n < 0) break
                    sha.update(buffer, 0, n)
                }
            }
            return hex(sha.digest())
        }
        if (valid(file) && checksum(file) == release.digest) return@withLock file
        file.delete()
        try {
            val sum = connect("${release.apk}.sha256")
            try {
                val line = sum.inputStream.use { it.readBytesBounded() }.decodeToString().trim()
                check(line == "${release.digest}  $name") { "Invalid release checksum" }
            } finally { sum.disconnect() }
            val connection = connect(release.apk)
            try {
                connection.inputStream.use { input ->
                    temp.outputStream().use { output ->
                        val buffer = ByteArray(65536)
                        var bytes = 0L
                        while (true) {
                            context.ensureActive()
                            val n = input.read(buffer)
                            if (n < 0) break
                            bytes += n
                            check(bytes <= release.size) { "APK exceeds published size" }
                            output.write(buffer, 0, n)
                            progress(bytes)
                        }
                    }
                }
            } finally { connection.disconnect() }
            check(checksum(temp) == release.digest) { "APK checksum mismatch" }
            check(temp.renameTo(file)) { "Could not save update" }
            check(valid(file)) { file.delete(); "APK identity or signature mismatch" }
            dir.listFiles()?.filter { it != file }?.forEach { it.delete() }
            file
        } finally { temp.delete() }
    }

    fun install(c: Context, file: File) {
        if (!c.packageManager.canRequestPackageInstalls()) {
            c.startActivity(Intent(android.provider.Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:${c.packageName}")))
            return
        }
        val uri = FileProvider.getUriForFile(c, "${c.packageName}.updates", file)
        c.startActivity(Intent(Intent.ACTION_VIEW).setDataAndType(uri, "application/vnd.android.package-archive")
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION))
    }
}
