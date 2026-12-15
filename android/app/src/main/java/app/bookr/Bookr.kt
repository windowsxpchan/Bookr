package app.bookr

import android.content.Context
import org.json.JSONObject
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder

/** The app's settings, kept on this phone only. */
class Prefs(context: Context) {
    private val p = context.getSharedPreferences("settings", Context.MODE_PRIVATE)

    var address: String
        get() = p.getString("address", "") ?: ""
        set(v) = p.edit().putString("address", v).apply()
    var password: String
        get() = p.getString("password", "") ?: ""
        set(v) = p.edit().putString("password", v).apply()
    var who: String
        get() = p.getString("who", "") ?: ""
        set(v) = p.edit().putString("who", v).apply()
    var notifyNew: Boolean
        get() = p.getBoolean("notify_new", true)
        set(v) = p.edit().putBoolean("notify_new", v).apply()
    var remind: Boolean
        get() = p.getBoolean("remind", true)
        set(v) = p.edit().putBoolean("remind", v).apply()
    /** Minutes a ticket may stay "In progress" before a reminder, and between reminders. */
    var remindMinutes: Int
        get() = p.getInt("remind_minutes", 60)
        set(v) = p.edit().putInt("remind_minutes", v).apply()

    val configured get() = address.isNotBlank()
    val watching get() = configured && (notifyNew || remind)
}

class WrongPassword : Exception("The password was not accepted.")

/** Talks to Bookr's network ticket view on the shop PC. */
class BookrClient(rawAddress: String, private val password: String, private val who: String) {
    val base: String = normalise(rawAddress)

    /** Cookies from the last log-on, "name=value" each. */
    var cookies: List<String> = emptyList()
        private set

    companion object {
        /** "192.168.1.20:8080" -> "http://192.168.1.20:8080" (no path, no trailing slash). */
        fun normalise(raw: String): String {
            var a = raw.trim()
            if (a.isEmpty()) return ""
            if (!a.contains("://")) a = "http://$a"
            val u = URL(a)
            val port = if (u.port > 0) ":${u.port}" else ""
            return "${u.protocol}://${u.host}$port"
        }
    }

    private fun open(path: String): HttpURLConnection {
        val c = URL(base + path).openConnection() as HttpURLConnection
        c.connectTimeout = 8000
        c.readTimeout = 15000
        c.instanceFollowRedirects = false
        c.setRequestProperty("User-Agent", "Bookr-Android")
        if (cookies.isNotEmpty()) c.setRequestProperty("Cookie", cookies.joinToString("; "))
        return c
    }

    /** Logs on. Throws WrongPassword, or IOException when Bookr can't be reached. */
    fun logOn() {
        val c = open("/logon")
        c.requestMethod = "POST"
        c.doOutput = true
        // Bookr refuses forms that don't say they came from its own address.
        c.setRequestProperty("Origin", base)
        c.setRequestProperty("Content-Type", "application/x-www-form-urlencoded")
        val body = "pw=" + URLEncoder.encode(password, "UTF-8") +
                "&who=" + URLEncoder.encode(who, "UTF-8") + "&back=%2Fapi%2Ftickets"
        try {
            c.outputStream.use { it.write(body.toByteArray()) }
            val code = c.responseCode
            val got = (c.headerFields["Set-Cookie"] ?: c.headerFields["set-cookie"] ?: emptyList())
                .map { it.substringBefore(';').trim() }
                .filter { it.contains('=') }
            if (code != 303 && code != 302) throw WrongPassword()
            cookies = got
        } finally {
            c.disconnect()
        }
    }

    /** The open tickets. Logs on again once if Bookr has forgotten us (it was restarted). */
    fun tickets(): JSONObject {
        for (attempt in 0..1) {
            val c = open("/api/tickets")
            try {
                val code = c.responseCode
                if (code == 401) {
                    c.disconnect()
                    if (attempt == 0) { logOn(); continue }
                    throw WrongPassword()
                }
                if (code != 200) throw IOException("Bookr answered $code")
                val text = c.inputStream.bufferedReader(Charsets.UTF_8).use { it.readText() }
                return JSONObject(text)
            } finally {
                c.disconnect()
            }
        }
        throw WrongPassword()
    }
}

/** The one connection to Bookr the screens share, logged on once. */
class Session private constructor(private val context: android.content.Context) {
    companion object {
        @Volatile private var one: Session? = null
        fun get(context: android.content.Context): Session =
            one ?: synchronized(this) { one ?: Session(context.applicationContext).also { one = it } }
    }

    private var client: BookrClient? = null
    private var key = ""

    val base: String get() = client()!!.base

    @Synchronized
    private fun client(): BookrClient? {
        val p = Prefs(context)
        val k = "${p.address}\n${p.password}\n${p.who}"
        if (client == null || k != key) {
            client = BookrClient(p.address, p.password, p.who)
            key = k
        }
        return client
    }

    fun cookies(): List<String> = client()!!.cookies

    fun ensureLoggedOn() {
        val c = client()!!
        if (c.cookies.isEmpty()) c.logOn()
    }

    fun tickets(): JSONObject = client()!!.tickets()
}

/** Finds Bookr on the shop's Wi-Fi: Bookr answers "BOOKR <port>" to a "BOOKR?" broadcast. */
object Discovery {
    private const val PORT = 48270

    /** The address of the first Bookr that answers, such as "http://192.168.1.20:8080", or null. */
    fun find(timeoutMs: Int = 2500): String? {
        val targets = mutableSetOf<java.net.InetAddress>(java.net.InetAddress.getByName("255.255.255.255"))
        try {
            for (ni in java.net.NetworkInterface.getNetworkInterfaces()) {
                if (!ni.isUp || ni.isLoopback) continue
                for (ia in ni.interfaceAddresses) ia.broadcast?.let { targets.add(it) }
            }
        } catch (e: Exception) { /* the general broadcast is still tried */ }
        java.net.DatagramSocket().use { s ->
            s.broadcast = true
            s.soTimeout = 400
            val ask = "BOOKR?".toByteArray()
            val end = System.currentTimeMillis() + timeoutMs
            var nextSend = 0L
            val buf = ByteArray(64)
            while (System.currentTimeMillis() < end) {
                if (System.currentTimeMillis() >= nextSend) {
                    for (t in targets) try { s.send(java.net.DatagramPacket(ask, ask.size, t, PORT)) } catch (e: Exception) {}
                    nextSend = System.currentTimeMillis() + 800
                }
                val p = java.net.DatagramPacket(buf, buf.size)
                try {
                    s.receive(p)
                } catch (e: java.net.SocketTimeoutException) {
                    continue
                }
                val msg = String(p.data, 0, p.length)
                val port = msg.removePrefix("BOOKR ").trim().toIntOrNull()
                if (msg.startsWith("BOOKR ") && port != null && port in 1..65535)
                    return "http://${p.address.hostAddress}:$port"
            }
        }
        return null
    }
}
