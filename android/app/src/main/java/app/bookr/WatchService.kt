package app.bookr

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import org.json.JSONObject
import java.text.SimpleDateFormat
import java.util.Locale

/**
 * Runs in the background while the app is set up: every 30 seconds it reads the open
 * tickets from Bookr and notifies about new repairs and repairs still "In progress".
 */
class WatchService : Service() {
    companion object {
        const val CH_WATCH = "watch"
        const val CH_NEW = "new_repairs"
        const val CH_REMIND = "reminders"
        const val ID_WATCH = 1
        const val POLL_MS = 30_000L

        fun start(context: Context) {
            if (!Prefs(context).watching) {
                context.stopService(Intent(context, WatchService::class.java))
                return
            }
            context.startForegroundService(Intent(context, WatchService::class.java))
        }

        fun channels(context: Context) {
            val nm = context.getSystemService(NotificationManager::class.java)
            nm.createNotificationChannel(NotificationChannel(CH_NEW, context.getString(R.string.ch_new),
                NotificationManager.IMPORTANCE_HIGH).apply {
                description = context.getString(R.string.ch_new_desc)
            })
            nm.createNotificationChannel(NotificationChannel(CH_REMIND, context.getString(R.string.ch_remind),
                NotificationManager.IMPORTANCE_HIGH).apply {
                description = context.getString(R.string.ch_remind_desc)
            })
            nm.createNotificationChannel(NotificationChannel(CH_WATCH, context.getString(R.string.ch_watch),
                NotificationManager.IMPORTANCE_MIN).apply {
                description = context.getString(R.string.ch_watch_desc)
                setShowBadge(false)
            })
        }

        /** Opens the app, at a ticket when one is given. */
        fun openIntent(context: Context, ticket: String?, code: Int): PendingIntent {
            val i = Intent(context, MainActivity::class.java)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP)
            if (ticket != null) i.putExtra(MainActivity.EXTRA_TICKET, ticket)
            return PendingIntent.getActivity(context, code, i,
                PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)
        }
    }

    @Volatile private var running = false
    private var thread: Thread? = null
    private var wake: PowerManager.WakeLock? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        channels(this)
        val n = watchNotification(getString(R.string.watch_connecting))
        if (Build.VERSION.SDK_INT >= 34)
            startForeground(ID_WATCH, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE)
        else
            startForeground(ID_WATCH, n)
        if (!running) {
            running = true
            wake = getSystemService(PowerManager::class.java)
                .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "Bookr:watch").apply {
                    setReferenceCounted(false)
                    acquire()
                }
            thread = Thread({ loop() }, "bookr-watch").apply { start() }
        }
        return START_STICKY
    }

    override fun onDestroy() {
        running = false
        thread?.interrupt()
        wake?.let { if (it.isHeld) it.release() }
        super.onDestroy()
    }

    private fun watchNotification(text: String): Notification =
        Notification.Builder(this, CH_WATCH)
            .setSmallIcon(R.drawable.ic_stat)
            .setContentTitle("Bookr")
            .setContentText(text)
            .setOngoing(true)
            .setContentIntent(openIntent(this, null, 0))
            .build()

    private fun setWatchText(text: String) {
        getSystemService(NotificationManager::class.java).notify(ID_WATCH, watchNotification(text))
    }

    private fun loop() {
        var client: BookrClient? = null
        var clientKey = ""
        while (running) {
            val prefs = Prefs(this)
            try {
                val key = "${prefs.address}\n${prefs.password}\n${prefs.who}"
                if (client == null || key != clientKey) {
                    client = BookrClient(prefs.address, prefs.password, prefs.who)
                    clientKey = key
                }
                val data = client.tickets()
                check(prefs, client.base, data)
            } catch (e: WrongPassword) {
                setWatchText(getString(R.string.watch_bad_password))
            } catch (e: InterruptedException) {
                break
            } catch (e: Exception) {
                setWatchText(getString(R.string.watch_unreachable, prefs.address))
            }
            try {
                Thread.sleep(POLL_MS)
            } catch (e: InterruptedException) {
                break
            }
        }
    }

    // ------------------------------------------------------------------ the checks

    private fun check(prefs: Prefs, base: String, data: JSONObject) {
        val state = getSharedPreferences("watch", MODE_PRIVATE)
        val now = System.currentTimeMillis()
        val list = data.getJSONArray("tickets")
        val shop = data.optString("shop", "Bookr")

        // A different Bookr: start again, without notifying about what is already there.
        val first = state.getString("base", "") != base
        val edit = state.edit()
        if (first) {
            edit.clear().putString("base", base)
        }

        // New repairs: ticket numbers count up, so anything above the highest seen is new.
        var highest = if (first) -1L else state.getLong("highest", -1L)
        val newHighest = (0 until list.length())
            .maxOfOrNull { list.getJSONObject(it).getString("no").toLongOrNull() ?: -1L } ?: -1L
        if (highest < 0) highest = newHighest
        if (prefs.notifyNew) {
            for (i in 0 until list.length()) {
                val t = list.getJSONObject(i)
                val n = t.getString("no").toLongOrNull() ?: continue
                if (n > highest) notifyNew(t, n)
            }
        }
        edit.putLong("highest", maxOf(highest, newHighest))

        // Repairs still in progress: remember since when each one has been In progress.
        val nm = getSystemService(NotificationManager::class.java)
        val limit = prefs.remindMinutes.coerceAtLeast(1) * 60_000L
        val seen = HashSet<String>()
        var inProgress = 0
        for (i in 0 until list.length()) {
            val t = list.getJSONObject(i)
            val no = t.getString("no")
            val n = no.toLongOrNull() ?: continue
            val active = !t.optBoolean("completed") &&
                    t.optString("status").equals("In progress", ignoreCase = true)
            if (!active) continue
            inProgress++
            seen.add(no)
            var since = state.getLong("since_$no", -1L)
            var last = state.getLong("remind_$no", -1L)
            if (since < 0 || first) {
                // A ticket just booked in counts from its booking time; one whose status
                // has just changed to In progress counts from now.
                since = if (n > highest || first) booked(t) ?: now else now
                last = if (first) now else since
            }
            if (prefs.remind && now - since >= limit && now - last >= limit) {
                notifyRemind(t, n, now - since)
                last = now
            }
            edit.putLong("since_$no", since).putLong("remind_$no", last)
        }
        // Tickets no longer In progress: forget them and take their reminder away.
        for (k in state.all.keys.filter { it.startsWith("since_") }) {
            val no = k.removePrefix("since_")
            if (no !in seen) {
                edit.remove(k).remove("remind_$no")
                no.toLongOrNull()?.let { nm.cancel(remindId(it)) }
            }
        }
        edit.apply()

        val open = list.length()
        setWatchText(resources.getQuantityString(R.plurals.watch_summary, open, shop, open, inProgress))
    }

    private fun booked(t: JSONObject): Long? {
        val d = t.optString("booked")
        if (d.isEmpty()) return null
        val tm = t.optString("booked_time").ifEmpty { "00:00" }
        return try {
            SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.UK).parse("$d $tm")?.time
        } catch (e: Exception) {
            null
        }
    }

    private fun newId(n: Long) = 1_000_000 + (n % 1_000_000).toInt()
    private fun remindId(n: Long) = 2_000_000 + (n % 1_000_000).toInt()

    private fun describe(t: JSONObject): String {
        val parts = listOf(t.optString("device"), t.optString("fault")).filter { it.isNotBlank() }
        val what = parts.joinToString(" – ")
        val cust = t.optString("customer")
        return if (cust.isBlank()) what else "$what ($cust)"
    }

    private fun notifyNew(t: JSONObject, n: Long) {
        val no = t.getString("no")
        val title = getString(if (t.optBoolean("priority")) R.string.notify_priority else R.string.notify_new, no)
        val nb = Notification.Builder(this, CH_NEW)
            .setSmallIcon(R.drawable.ic_stat)
            .setContentTitle(title)
            .setContentText(describe(t))
            .setStyle(Notification.BigTextStyle().bigText(describe(t)))
            .setCategory(Notification.CATEGORY_MESSAGE)
            .setAutoCancel(true)
            .setGroup("new")
            .setContentIntent(openIntent(this, no, newId(n)))
        getSystemService(NotificationManager::class.java).notify(newId(n), nb.build())
    }

    private fun notifyRemind(t: JSONObject, n: Long, forMs: Long) {
        val no = t.getString("no")
        val mins = forMs / 60_000
        val how = if (mins >= 60) getString(R.string.dur_hm, (mins / 60).toInt(), (mins % 60).toInt())
                  else getString(R.string.dur_m, mins.toInt())
        val nb = Notification.Builder(this, CH_REMIND)
            .setSmallIcon(R.drawable.ic_stat)
            .setContentTitle(getString(R.string.remind_title, no))
            .setContentText("$how · ${describe(t)}")
            .setStyle(Notification.BigTextStyle().bigText(getString(R.string.remind_for, how) + "\n" + describe(t)))
            .setCategory(Notification.CATEGORY_REMINDER)
            .setAutoCancel(true)
            .setGroup("remind")
            .setContentIntent(openIntent(this, no, remindId(n)))
        getSystemService(NotificationManager::class.java).notify(remindId(n), nb.build())
    }
}
