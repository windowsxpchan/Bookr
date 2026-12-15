package app.bookr

import android.annotation.SuppressLint
import android.app.Activity
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.graphics.Typeface
import android.net.Uri
import android.os.Bundle
import android.os.PowerManager
import android.provider.Settings
import android.text.InputType
import android.view.View
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Switch
import android.widget.TextView

/** Where Bookr is, the password, the technician's name and the notifications. */
class SetupActivity : Activity() {
    private lateinit var address: EditText
    private lateinit var password: EditText
    private lateinit var who: EditText
    private lateinit var notifyNew: Switch
    private lateinit var remind: Switch
    private lateinit var minutes: EditText
    private lateinit var result: TextView
    private lateinit var battery: Button

    private val fg = Color.rgb(240, 240, 240)
    private val muted = Color.rgb(150, 150, 150)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val prefs = Prefs(this)
        val col = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(18), dp(14), dp(18), dp(24))
        }
        fun heading(t: String) = col.addView(TextView(this).apply {
            text = t.uppercase(); setTextColor(muted); textSize = 13f
            typeface = Typeface.DEFAULT_BOLD; setPadding(0, dp(18), 0, dp(4))
        })
        fun label(t: String) = col.addView(TextView(this).apply {
            text = t; setTextColor(muted); textSize = 14f; setPadding(0, dp(10), 0, 0)
        })
        fun field(value: String, type: Int, hint: String = "") = EditText(this).apply {
            isSingleLine = true // before inputType, or it undoes the password dots
            setText(value); inputType = type; this.hint = hint
            setTextColor(fg); setHintTextColor(Color.rgb(110, 110, 110))
            col.addView(this)
        }
        fun note(t: String) = col.addView(TextView(this).apply {
            text = t; setTextColor(muted); textSize = 13f; setPadding(0, dp(4), 0, 0)
        })

        heading("Bookr on the main PC")
        label("Address")
        address = field(prefs.address, InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_URI,
            "192.168.1.20:8080")
        note("Shown in Bookr under Setup > Network ticket view, and in its status bar.")
        label("Password")
        password = field(prefs.password,
            InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD)
        label("Your name")
        who = field(prefs.who, InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_CAP_WORDS,
            "e.g. Sam")
        note("Stamped on the notes you add.")

        heading("Notifications")
        notifyNew = Switch(this).apply {
            text = "New repairs"; setTextColor(fg); textSize = 16f; isChecked = prefs.notifyNew
            setPadding(0, dp(10), 0, dp(6)); col.addView(this)
        }
        remind = Switch(this).apply {
            text = "Remind me about repairs still In progress"; setTextColor(fg); textSize = 16f
            isChecked = prefs.remind; setPadding(0, dp(10), 0, dp(6)); col.addView(this)
        }
        label("Remind after (minutes), then again every")
        minutes = field(prefs.remindMinutes.toString(), InputType.TYPE_CLASS_NUMBER)
        note("A ticket counts from when it was booked in, or from when its status was changed " +
                "back to In progress. Bookr is checked every 30 seconds while this phone is on " +
                "the shop's network.")

        battery = Button(this).apply {
            text = "Let Bookr run in the background"
            setOnClickListener { askBattery() }
        }
        col.addView(battery)

        val save = Button(this).apply { text = "Save and connect"; setOnClickListener { save() } }
        col.addView(save)
        result = TextView(this).apply { setTextColor(fg); textSize = 15f; setPadding(0, dp(10), 0, 0) }
        col.addView(result)

        setContentView(ScrollView(this).apply {
            setBackgroundColor(Color.rgb(32, 32, 32))
            addView(col)
        })
    }

    override fun onResume() {
        super.onResume()
        battery.visibility = if (getSystemService(PowerManager::class.java)
                .isIgnoringBatteryOptimizations(packageName)) View.GONE else View.VISIBLE
    }

    private fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()

    @SuppressLint("BatteryLife")
    private fun askBattery() {
        // Without this, Android may stop the checks when the phone is idle.
        try {
            startActivity(Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS,
                Uri.parse("package:$packageName")))
        } catch (e: Exception) {
            startActivity(Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS))
        }
    }

    private fun save() {
        val addr = address.text.toString().trim()
        val base = try { BookrClient.normalise(addr) } catch (e: Exception) { "" }
        if (base.isEmpty()) {
            result.text = "Type the address shown in Bookr, such as 192.168.1.20:8080."
            return
        }
        val mins = minutes.text.toString().toIntOrNull()
        if (mins == null || mins < 1 || mins > 24 * 60) {
            result.text = "Remind after should be between 1 and 1440 minutes."
            return
        }
        result.text = "Connecting…"
        val pw = password.text.toString()
        val name = who.text.toString().trim()
        val ctx: Context = this
        Thread {
            val c = BookrClient(addr, pw, name)
            val msg = try {
                c.logOn()
                val data = c.tickets()
                val prefs = Prefs(ctx)
                prefs.address = base
                prefs.password = pw
                prefs.who = name
                prefs.notifyNew = notifyNew.isChecked
                prefs.remind = remind.isChecked
                prefs.remindMinutes = mins
                null.also { _ ->
                    runOnUiThread {
                        result.text = "Connected to ${data.optString("shop", "Bookr")}."
                        WatchService.start(ctx)
                        finish()
                    }
                }
            } catch (e: WrongPassword) {
                "Bookr didn't accept that password."
            } catch (e: Exception) {
                "Can't reach Bookr at $base. Check the address, that this phone is on the " +
                        "shop's Wi-Fi, and that the network ticket view is turned on in Bookr."
            }
            if (msg != null) runOnUiThread { result.text = msg }
        }.start()
    }
}
