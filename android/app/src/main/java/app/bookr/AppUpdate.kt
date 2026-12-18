package app.bookr

import android.app.Activity
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInstaller
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.provider.Settings
import android.widget.Toast
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest

/**
 * Updates the app from Bookr's GitHub releases. At launch the ticket list asks GitHub for the
 * latest release; if its version is newer than this app's, the user is asked, and on yes the
 * release's Bookr-android.apk is downloaded, checked against the size and SHA-256 GitHub lists,
 * and handed to Android's package installer, which asks the user to confirm. Android only
 * accepts it over this app if it is signed with the same key.
 */
object AppUpdate {
    private const val API = "https://api.github.com/repos/windowsxpchan/Bookr/releases/latest"
    private const val ASSET = "Bookr-android.apk"
    private const val MAX_APK = 64 * 1024 * 1024

    private class Release(val version: String, val url: String, val size: Long, val sha: String)

    private val ui = Handler(Looper.getMainLooper())
    @Volatile private var asked = false // once per run of the app

    /** Checks in the background; asks only when there is something newer. loud: also say when not. */
    fun check(activity: Activity, loud: Boolean = false) {
        if (asked && !loud) return
        asked = true
        Thread {
            val result = runCatching { latest() }
            ui.post {
                if (activity.isFinishing || activity.isDestroyed) return@post
                val r = result.getOrNull()
                val mine = currentVersion(activity)
                when {
                    r == null -> if (loud) toast(activity, "Couldn't reach GitHub to check for updates.")
                    newer(r.version, mine) -> offer(activity, r, mine)
                    loud -> toast(activity, "You have the latest version of the app ($mine).")
                }
            }
        }.start()
    }

    private fun currentVersion(c: Context): String =
        c.packageManager.getPackageInfo(c.packageName, 0).versionName ?: "0"

    private fun newer(a: String, b: String): Boolean {
        fun parts(v: String) = v.trimStart('v', 'V').split('.').map { it.takeWhile(Char::isDigit).toIntOrNull() ?: 0 }
        val x = parts(a); val y = parts(b)
        for (i in 0 until maxOf(x.size, y.size)) {
            val p = x.getOrElse(i) { 0 }; val q = y.getOrElse(i) { 0 }
            if (p != q) return p > q
        }
        return false
    }

    private fun get(url: String, max: Int): ByteArray {
        val c = URL(url).openConnection() as HttpURLConnection
        c.connectTimeout = 15_000
        c.readTimeout = 30_000
        c.setRequestProperty("Accept", "application/vnd.github+json")
        c.setRequestProperty("User-Agent", "Bookr-android")
        try {
            if (c.responseCode != 200) throw Exception("GitHub answered with error ${c.responseCode}.")
            val out = ByteArrayOutputStream()
            c.inputStream.use { s ->
                val buf = ByteArray(64 * 1024)
                while (true) {
                    val n = s.read(buf)
                    if (n < 0) break
                    out.write(buf, 0, n)
                    if (out.size() > max) throw Exception("The download is larger than expected.")
                }
            }
            return out.toByteArray()
        } finally {
            c.disconnect()
        }
    }

    private fun latest(): Release? {
        val j = JSONObject(String(get(API, 4 * 1024 * 1024)))
        val tag = j.optString("tag_name").ifEmpty { return null }
        val assets = j.optJSONArray("assets") ?: return null
        for (i in 0 until assets.length()) {
            val a = assets.getJSONObject(i)
            if (a.optString("name") != ASSET) continue
            val digest = a.optString("digest")
            return Release(tag.trimStart('v', 'V'), a.getString("browser_download_url"), a.optLong("size"),
                if (digest.startsWith("sha256:")) digest.substring(7).lowercase() else "")
        }
        return null
    }

    private fun offer(activity: Activity, r: Release, mine: String) {
        MaterialAlertDialogBuilder(activity)
            .setTitle("Update the Bookr app?")
            .setMessage("Version ${r.version} of the app is out (this phone has $mine). " +
                    "It downloads from GitHub and installs over this one, keeping its settings.")
            .setPositiveButton("Update") { _, _ -> download(activity, r) }
            .setNegativeButton("Not now", null)
            .show()
    }

    private fun download(activity: Activity, r: Release) {
        val app = activity.applicationContext
        if (Build.VERSION.SDK_INT >= 26 && !app.packageManager.canRequestPackageInstalls()) {
            toast(activity, "Allow Bookr to install apps, then go back and tap Update again.")
            activity.startActivity(Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                Uri.parse("package:${app.packageName}")))
            asked = false // ask again when the list comes back
            return
        }
        toast(activity, "Downloading the update…")
        Thread {
            val error = runCatching {
                val apk = get(r.url, MAX_APK)
                if (r.size > 0 && apk.size.toLong() != r.size) throw Exception("The download was incomplete.")
                if (r.sha.isNotEmpty()) {
                    val hex = MessageDigest.getInstance("SHA-256").digest(apk).joinToString("") { "%02x".format(it) }
                    if (hex != r.sha) throw Exception("The download didn't match its checksum, so it wasn't used.")
                }
                install(app, apk)
            }.exceptionOrNull()
            if (error != null) ui.post { toast(app, error.message ?: "The update couldn't be downloaded.") }
        }.start()
    }

    private fun install(c: Context, apk: ByteArray) {
        val pi = c.packageManager.packageInstaller
        val params = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL)
        params.setAppPackageName(c.packageName)
        val id = pi.createSession(params)
        pi.openSession(id).use { s ->
            s.openWrite("bookr.apk", 0, apk.size.toLong()).use { out ->
                out.write(apk)
                s.fsync(out)
            }
            val flags = if (Build.VERSION.SDK_INT >= 31) PendingIntent.FLAG_MUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
                        else PendingIntent.FLAG_UPDATE_CURRENT
            val done = PendingIntent.getBroadcast(c, id, Intent(c, InstallReceiver::class.java), flags)
            s.commit(done.intentSender)
        }
    }

    private fun toast(c: Context, text: String) = Toast.makeText(c, text, Toast.LENGTH_LONG).show()

    /** Hears back from the package installer: shows its confirm screen, or says why it failed. */
    class InstallReceiver : BroadcastReceiver() {
        override fun onReceive(c: Context, i: Intent) {
            when (i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)) {
                PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                    @Suppress("DEPRECATION")
                    val confirm = if (Build.VERSION.SDK_INT >= 33)
                        i.getParcelableExtra(Intent.EXTRA_INTENT, Intent::class.java)
                    else i.getParcelableExtra<Intent>(Intent.EXTRA_INTENT)
                    confirm?.let { c.startActivity(it.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }
                }
                PackageInstaller.STATUS_SUCCESS -> {}
                PackageInstaller.STATUS_FAILURE_ABORTED -> {}
                else -> toast(c, "The update wasn't installed: " +
                        (i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE) ?: "unknown error"))
            }
        }
    }
}
