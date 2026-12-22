package app.bookr

import android.Manifest
import android.content.Intent
import android.content.res.Configuration
import android.content.pm.PackageManager
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.LayoutInflater
import android.view.Menu
import android.view.MenuItem
import android.view.View
import android.view.ViewGroup
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.appcompat.widget.SearchView
import androidx.core.content.ContextCompat
import androidx.recyclerview.widget.GridLayoutManager
import androidx.recyclerview.widget.RecyclerView
import androidx.swiperefreshlayout.widget.SwipeRefreshLayout
import com.google.android.material.appbar.MaterialToolbar
import com.google.android.material.card.MaterialCardView
import com.google.android.material.chip.ChipGroup
import com.google.android.material.floatingactionbutton.FloatingActionButton
import org.json.JSONObject

/** The open tickets, as a native list. Tapping one opens it in TicketActivity. */
class MainActivity : AppCompatActivity() {
    companion object {
        const val EXTRA_TICKET = "ticket"
        const val REFRESH_MS = 15_000L
    }

    data class Ticket(
        val no: String, val customer: String, val device: String, val fault: String,
        val status: String, val completed: Boolean, val priority: Boolean, val booked: String,
    )

    private lateinit var toolbar: MaterialToolbar
    private lateinit var swipe: SwipeRefreshLayout
    private lateinit var filters: ChipGroup
    private lateinit var problem: LinearLayout
    private lateinit var problemText: TextView
    private val adapter = Adapter()
    private val ui = Handler(Looper.getMainLooper())
    private var all: List<Ticket> = emptyList()
    private var query = ""
    private var loading = false
    private var visible = false

    private val tick = object : Runnable {
        override fun run() {
            if (visible) load(quiet = true)
            ui.postDelayed(this, REFRESH_MS)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WatchService.channels(this)
        setContentView(R.layout.activity_main)
        toolbar = findViewById(R.id.toolbar)
        setSupportActionBar(toolbar)
        swipe = findViewById(R.id.swipe)
        filters = findViewById(R.id.filters)
        problem = findViewById(R.id.problem)
        problemText = findViewById(R.id.problem_text)

        val list = findViewById<RecyclerView>(R.id.list)
        grid = GridLayoutManager(this, columns())
        list.layoutManager = grid
        list.adapter = adapter
        swipe.setColorSchemeColors(ContextCompat.getColor(this, R.color.accent))
        swipe.setProgressBackgroundColorSchemeColor(ContextCompat.getColor(this, R.color.surface))
        swipe.setOnRefreshListener { load(quiet = false) }
        findViewById<FloatingActionButton>(R.id.scan).setOnClickListener { scan() }
        filters.setOnCheckedStateChangeListener { _, _ -> show() }
        findViewById<View>(R.id.retry).setOnClickListener { load(quiet = false) }
        findViewById<View>(R.id.open_settings).setOnClickListener { openSettings() }

        askForNotifications()
        openFromIntent(intent)
        AppUpdate.check(this)
    }

    private lateinit var grid: GridLayoutManager

    /** One column on a phone, two or more on a tablet or in landscape. */
    private fun columns() = (resources.configuration.screenWidthDp / 520).coerceIn(1, 3)

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        grid.spanCount = columns()
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        openFromIntent(intent)
    }

    /** A tapped notification carries the ticket to open. */
    private fun openFromIntent(i: Intent?) {
        val no = i?.getStringExtra(EXTRA_TICKET) ?: return
        i.removeExtra(EXTRA_TICKET)
        if (Prefs(this).configured) openTicket(no)
    }

    override fun onResume() {
        super.onResume()
        visible = true
        if (!Prefs(this).configured) {
            openSettings()
            return
        }
        WatchService.start(this)
        load(quiet = all.isNotEmpty())
        ui.removeCallbacks(tick)
        ui.postDelayed(tick, REFRESH_MS)
    }

    override fun onPause() {
        super.onPause()
        visible = false
        ui.removeCallbacks(tick)
    }

    private fun load(quiet: Boolean) {
        if (loading) return
        loading = true
        if (!quiet) swipe.isRefreshing = true
        Thread {
            var r = try {
                Result.success(Session.get(this).tickets())
            } catch (e: Exception) {
                Result.failure(e)
            }
            // Can't reach it: the PC may have a new address, so look for Bookr on the Wi-Fi.
            if (r.isFailure && r.exceptionOrNull() !is WrongPassword) {
                val found = try { Discovery.find() } catch (e: Exception) { null }
                val prefs = Prefs(this)
                if (found != null && found != prefs.address) {
                    prefs.address = found
                    r = try {
                        Result.success(Session.get(this).tickets())
                    } catch (e: Exception) {
                        Result.failure(e)
                    }
                }
            }
            ui.post {
                loading = false
                swipe.isRefreshing = false
                r.onSuccess { got(it) }
                r.onFailure { failed(it, quiet) }
            }
        }.start()
    }

    private fun got(data: JSONObject) {
        problem.visibility = View.GONE
        toolbar.title = data.optString("shop").ifBlank { "Bookr" }
        val arr = data.getJSONArray("tickets")
        all = (0 until arr.length()).map {
            val t = arr.getJSONObject(it)
            Ticket(t.getString("no"), t.optString("customer"), t.optString("device"),
                t.optString("fault"), t.optString("status"), t.optBoolean("completed"),
                t.optBoolean("priority"), t.optString("booked"))
        }.sortedByDescending { it.no }
        show()
    }

    private fun failed(e: Throwable, quiet: Boolean) {
        if (quiet && all.isNotEmpty()) return // keep the list; try again on the next tick
        problemText.text = if (e is WrongPassword)
            getString(R.string.err_password_main)
        else getString(R.string.err_unreachable_main, Prefs(this).address)
        problem.visibility = View.VISIBLE
    }

    private fun show() {
        val q = query.trim().lowercase()
        val f = filters.checkedChipId
        val shown = all.filter { t ->
            val inProgress = !t.completed && t.status.equals("In progress", ignoreCase = true)
            val pass = when (f) {
                R.id.f_progress -> inProgress
                R.id.f_pending -> !t.completed
                R.id.f_done -> t.completed
                else -> true
            }
            pass && (q.isEmpty() || t.no.contains(q) || t.customer.lowercase().contains(q) ||
                    t.device.lowercase().contains(q) || t.fault.lowercase().contains(q))
        }
        adapter.set(shown)
        toolbar.subtitle = resources.getQuantityString(R.plurals.tickets_count, shown.size, shown.size)
    }

    /** Scans the barcode on a booking slip (see ScanActivity) and opens that ticket. */
    private val scanner = registerForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.StartActivityForResult()
    ) { r ->
        val no = r.data?.getStringExtra(EXTRA_TICKET)
        if (r.resultCode == RESULT_OK && no != null) openScanned(no)
    }

    private fun scan() = scanner.launch(Intent(this, ScanActivity::class.java))

    private fun openScanned(no: String) {
        Toast.makeText(this, getString(R.string.opening_ticket, no), Toast.LENGTH_SHORT).show()
        openTicket(no)
    }

    private fun openTicket(no: String) =
        startActivity(Intent(this, TicketActivity::class.java).putExtra(EXTRA_TICKET, no))

    private fun openSettings() = startActivity(Intent(this, SetupActivity::class.java))

    private fun askForNotifications() {
        if (Build.VERSION.SDK_INT >= 33 &&
            checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
            requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 1)
    }

    override fun onCreateOptionsMenu(menu: Menu): Boolean {
        menuInflater.inflate(R.menu.main, menu)
        val sv = menu.findItem(R.id.search).actionView as SearchView
        sv.queryHint = getString(R.string.search_hint)
        sv.setOnQueryTextListener(object : SearchView.OnQueryTextListener {
            override fun onQueryTextSubmit(s: String?) = true
            override fun onQueryTextChange(s: String?): Boolean {
                query = s ?: ""
                show()
                return true
            }
        })
        return true
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean {
        if (item.itemId == R.id.check_update) {
            AppUpdate.check(this, loud = true)
            return true
        }
        if (item.itemId == R.id.settings) {
            openSettings()
            return true
        }
        return super.onOptionsItemSelected(item)
    }

    // ------------------------------------------------------------------ the list

    private inner class Holder(v: View) : RecyclerView.ViewHolder(v) {
        val card = v as MaterialCardView
        val stripe: View = v.findViewById(R.id.stripe)
        val customer: TextView = v.findViewById(R.id.customer)
        val booked: TextView = v.findViewById(R.id.booked)
        val what: TextView = v.findViewById(R.id.what)
        val number: TextView = v.findViewById(R.id.number)
        val priority: TextView = v.findViewById(R.id.priority)
        val status: TextView = v.findViewById(R.id.status)
    }

    private inner class Adapter : RecyclerView.Adapter<Holder>() {
        private var items: List<Ticket> = emptyList()

        fun set(list: List<Ticket>) {
            items = list
            @Suppress("NotifyDataSetChanged") notifyDataSetChanged()
        }

        override fun getItemCount() = items.size

        override fun onCreateViewHolder(parent: ViewGroup, type: Int) =
            Holder(LayoutInflater.from(parent.context).inflate(R.layout.item_ticket, parent, false))

        override fun onBindViewHolder(h: Holder, pos: Int) {
            val t = items[pos]
            val c = this@MainActivity
            val colour = ContextCompat.getColor(c, when {
                repairStopped(t.status) -> R.color.stopped
                t.completed -> R.color.done
                else -> R.color.pending
            })
            h.stripe.setBackgroundColor(colour)
            h.customer.text = t.customer.ifBlank { c.getString(R.string.no_customer) }
            h.booked.text = shortDate(t.booked)
            h.what.text = listOf(t.device, t.fault).filter { it.isNotBlank() }.joinToString(" · ")
            h.what.visibility = if (h.what.text.isEmpty()) View.GONE else View.VISIBLE
            h.number.text = t.no
            h.priority.visibility = if (t.priority) View.VISIBLE else View.GONE
            h.status.text = statusText(c, t.status)
            h.status.setTextColor(colour)
            h.status.background = GradientDrawable().apply {
                cornerRadius = 100f
                setColor(Color.argb(46, Color.red(colour), Color.green(colour), Color.blue(colour)))
            }
            h.card.setCardBackgroundColor(ColorStateList.valueOf(ContextCompat.getColor(c, R.color.surface)))
            h.card.setOnClickListener { openTicket(t.no) }
        }
    }

    /** "2026-12-15" -> "15 Dec", in the phone's language. */
    private fun shortDate(d: String): String = try {
        val day = java.text.SimpleDateFormat("yyyy-MM-dd", java.util.Locale.ROOT).parse(d)!!
        java.text.SimpleDateFormat(android.text.format.DateFormat.getBestDateTimePattern(
            java.util.Locale.getDefault(), "dMMM"), java.util.Locale.getDefault()).format(day)
    } catch (e: Exception) {
        d
    }
}

/** The repair isn't going ahead: shown in red, as in Bookr. */
fun repairStopped(s: String): Boolean =
    s.trim().lowercase() in setOf("beyond economical repair", "estimate declined")

/** A status from Bookr (always in English) in the phone's language. */
fun statusText(c: android.content.Context, s: String): String = when (s.trim().lowercase()) {
    "", "open" -> c.getString(R.string.status_open)
    "in progress" -> c.getString(R.string.status_in_progress)
    "waiting for parts" -> c.getString(R.string.status_waiting_parts)
    "waiting for approval" -> c.getString(R.string.status_waiting_approval)
    "estimate declined" -> c.getString(R.string.status_declined)
    "beyond economical repair" -> c.getString(R.string.status_beyond)
    "work complete" -> c.getString(R.string.status_work_complete)
    "ready for collection" -> c.getString(R.string.status_ready)
    else -> s
}
