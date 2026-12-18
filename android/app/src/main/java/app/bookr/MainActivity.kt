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
import com.google.mlkit.vision.barcode.common.Barcode
import com.google.mlkit.vision.codescanner.GmsBarcodeScannerOptions
import com.google.mlkit.vision.codescanner.GmsBarcodeScanning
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
            "Bookr didn't accept the password.\n\nCheck it in Settings: it's the one set in Bookr " +
                    "under Setup > Network ticket view."
        else "Can't reach Bookr at ${Prefs(this).address}.\n\nCheck this phone is on the shop's " +
                "Wi-Fi and Bookr is open on the main PC."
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
        toolbar.subtitle = "${shown.size} ticket${if (shown.size == 1) "" else "s"}"
    }

    /** Scans the barcode on a booking slip (CODE39 of the ticket number) and opens that ticket.
     *  Uses Google's code scanner, which needs no camera permission. */
    private fun scan() {
        val opts = GmsBarcodeScannerOptions.Builder()
            .setBarcodeFormats(Barcode.FORMAT_CODE_39, Barcode.FORMAT_CODE_128, Barcode.FORMAT_QR_CODE,
                Barcode.FORMAT_CODE_93, Barcode.FORMAT_ITF)
            .enableAutoZoom()
            .build()
        GmsBarcodeScanning.getClient(this, opts).startScan()
            .addOnSuccessListener { b -> scanned(b.rawValue ?: "") }
            .addOnFailureListener {
                Toast.makeText(this, "The scanner couldn't start. It needs Google Play services; " +
                        "if this is the first scan, check the phone is online and try again.",
                    Toast.LENGTH_LONG).show()
            }
    }

    private fun scanned(raw: String) {
        val digits = raw.filter { it.isDigit() }
        if (digits.isEmpty() || digits.length > 8) {
            Toast.makeText(this, "That barcode isn't a Bookr ticket number.", Toast.LENGTH_LONG).show()
            return
        }
        openTicket(digits.padStart(8, '0'))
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
        sv.queryHint = "Ticket, customer or device"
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
            val colour = ContextCompat.getColor(c, if (t.completed) R.color.done else R.color.pending)
            h.stripe.setBackgroundColor(colour)
            h.customer.text = t.customer.ifBlank { "No customer" }
            h.booked.text = shortDate(t.booked)
            h.what.text = listOf(t.device, t.fault).filter { it.isNotBlank() }.joinToString(" · ")
            h.what.visibility = if (h.what.text.isEmpty()) View.GONE else View.VISIBLE
            h.number.text = t.no
            h.priority.visibility = if (t.priority) View.VISIBLE else View.GONE
            h.status.text = t.status.ifBlank { "Open" }
            h.status.setTextColor(colour)
            h.status.background = GradientDrawable().apply {
                cornerRadius = 100f
                setColor(Color.argb(46, Color.red(colour), Color.green(colour), Color.blue(colour)))
            }
            h.card.setCardBackgroundColor(ColorStateList.valueOf(ContextCompat.getColor(c, R.color.surface)))
            h.card.setOnClickListener { openTicket(t.no) }
        }
    }

    /** "2026-12-15" -> "15 Dec". */
    private fun shortDate(d: String): String {
        val p = d.split("-")
        if (p.size != 3) return d
        val m = listOf("Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec")
        val mi = p[1].toIntOrNull() ?: return d
        if (mi !in 1..12) return d
        return "${p[2].trimStart('0')} ${m[mi - 1]}"
    }
}
