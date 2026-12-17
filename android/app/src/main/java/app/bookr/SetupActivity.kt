package app.bookr

import android.annotation.SuppressLint
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.os.PowerManager
import android.provider.Settings
import android.text.InputType
import android.view.View
import android.widget.LinearLayout
import android.content.res.Configuration
import android.view.Gravity
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.ScrollView
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import com.google.android.material.appbar.MaterialToolbar
import com.google.android.material.button.MaterialButton
import com.google.android.material.materialswitch.MaterialSwitch
import com.google.android.material.textfield.TextInputEditText
import com.google.android.material.textfield.TextInputLayout

/** Where Bookr is, the password, the technician's name and the notifications. */
class SetupActivity : AppCompatActivity() {
    private lateinit var address: TextInputEditText
    private lateinit var password: TextInputEditText
    private lateinit var who: TextInputEditText
    private lateinit var minutes: TextInputEditText
    private lateinit var notifyNew: MaterialSwitch
    private lateinit var remind: MaterialSwitch
    private lateinit var result: TextView
    private lateinit var battery: MaterialButton
    private lateinit var save: MaterialButton
    private lateinit var find: MaterialButton

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val prefs = Prefs(this)
        val muted = ContextCompat.getColor(this, R.color.muted)
        val text = ContextCompat.getColor(this, R.color.text)

        val col = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(20), dp(4), dp(20), dp(32))
        }
        fun heading(t: String) = col.addView(TextView(this).apply {
            this.text = t
            setTextAppearance(com.google.android.material.R.style.TextAppearance_Material3_TitleSmall)
            setTextColor(ContextCompat.getColor(this@SetupActivity, R.color.accent))
            setPadding(0, dp(24), 0, dp(8))
        })
        fun field(label: String, value: String, type: Int, helper: String? = null,
                  password: Boolean = false): TextInputEditText {
            val box = TextInputLayout(this, null,
                com.google.android.material.R.attr.textInputOutlinedStyle).apply {
                hint = label
                helperText = helper
                if (password) endIconMode = TextInputLayout.END_ICON_PASSWORD_TOGGLE
            }
            val edit = TextInputEditText(box.context).apply {
                isSingleLine = true // before inputType, or it undoes the password dots
                inputType = type
                setText(value)
            }
            box.addView(edit)
            col.addView(box, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(8) })
            return edit
        }
        fun switch(label: String, on: Boolean) = MaterialSwitch(this).apply {
            this.text = label
            setTextColor(text)
            textSize = 16f
            isChecked = on
            minHeight = dp(52)
            col.addView(this, LinearLayout.LayoutParams(-1, -2))
        }
        fun note(t: String) = col.addView(TextView(this).apply {
            this.text = t
            setTextColor(muted)
            textSize = 13f
            setPadding(dp(2), dp(6), 0, 0)
        })

        heading("Bookr on the main PC")
        address = field("Address", prefs.address,
            InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_URI,
            "Shown in Bookr under Setup > Network ticket view, such as 192.168.1.20:8080")
        find = MaterialButton(this, null,
            com.google.android.material.R.attr.materialButtonOutlinedStyle).apply {
            this.text = "Find Bookr on this Wi-Fi"
            setOnClickListener { findBookr() }
        }
        col.addView(find, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(4) })
        password = field("Password", prefs.password,
            InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD, password = true)
        who = field("Your name", prefs.who,
            InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_CAP_WORDS,
            "Stamped on the notes you add")

        heading("Notifications")
        notifyNew = switch("New repairs", prefs.notifyNew)
        remind = switch("Repairs still In progress", prefs.remind)
        minutes = field("Remind after, and then every (minutes)", prefs.remindMinutes.toString(),
            InputType.TYPE_CLASS_NUMBER)
        note("A ticket counts from when it was booked in, or from when its status was changed " +
                "back to In progress. Bookr is checked every 30 seconds while this phone is on " +
                "the shop's Wi-Fi.")

        battery = MaterialButton(this, null,
            com.google.android.material.R.attr.materialButtonOutlinedStyle).apply {
            this.text = "Let Bookr run in the background"
            setOnClickListener { askBattery() }
        }
        col.addView(battery, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(20) })

        save = MaterialButton(this).apply {
            this.text = "Save and connect"
            setOnClickListener { save() }
        }
        col.addView(save, LinearLayout.LayoutParams(-1, dp(52)).apply { topMargin = dp(8) })
        result = TextView(this).apply {
            setTextColor(text)
            textSize = 15f
            setPadding(dp(2), dp(12), 0, 0)
        }
        col.addView(result)

        val toolbar = MaterialToolbar(this).apply { title = "Settings" }
        val page = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            fitsSystemWindows = true
            addView(toolbar, LinearLayout.LayoutParams(-1, -2))
            addView(ScrollView(this@SetupActivity).apply {
                // On a tablet the form stays a readable width, centred.
                addView(FrameLayout(this@SetupActivity).apply {
                    addView(col, FrameLayout.LayoutParams(-1, -2, Gravity.CENTER_HORIZONTAL))
                }, FrameLayout.LayoutParams(-1, -2))
            }, LinearLayout.LayoutParams(-1, -1))
        }
        form = col
        fitForm()
        setContentView(page)
        setSupportActionBar(toolbar)
        // Back is only offered once there is somewhere to go back to.
        supportActionBar?.setDisplayHomeAsUpEnabled(prefs.configured)
        if (prefs.address.isBlank()) findBookr()
    }

    override fun onSupportNavigateUp(): Boolean {
        finish()
        return true
    }

    override fun onResume() {
        super.onResume()
        battery.visibility = if (getSystemService(PowerManager::class.java)
                .isIgnoringBatteryOptimizations(packageName)) View.GONE else View.VISIBLE
    }

    private var form: View? = null

    /** Caps the form at 640dp wide, so it doesn't stretch across a tablet. */
    private fun fitForm() {
        val f = form ?: return
        val w = resources.configuration.screenWidthDp
        f.layoutParams = (f.layoutParams as FrameLayout.LayoutParams).apply {
            width = if (w > 680) dp(640) else ViewGroup.LayoutParams.MATCH_PARENT
        }
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        fitForm()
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

    private fun findBookr() {
        find.isEnabled = false
        find.text = "Looking for Bookr…"
        Thread {
            val got = try { Discovery.find() } catch (e: Exception) { null }
            runOnUiThread {
                find.isEnabled = true
                find.text = "Find Bookr on this Wi-Fi"
                if (got != null) {
                    address.setText(got.removePrefix("http://"))
                    result.text = "Found Bookr at ${got.removePrefix("http://")}. Type the password and your name, then Save and connect."
                } else {
                    result.text = "Bookr didn't answer. Check this phone is on the shop's Wi-Fi and the network ticket view is turned on in Bookr, or type the address yourself."
                }
            }
        }.start()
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
        save.isEnabled = false
        val pw = password.text.toString()
        val name = who.text.toString().trim()
        val newOn = notifyNew.isChecked
        val remindOn = remind.isChecked
        Thread {
            val c = BookrClient(addr, pw, name)
            val msg = try {
                c.logOn()
                c.tickets()
                val prefs = Prefs(this)
                prefs.address = base
                prefs.password = pw
                prefs.who = name
                prefs.notifyNew = newOn
                prefs.remind = remindOn
                prefs.remindMinutes = mins
                null
            } catch (e: WrongPassword) {
                "Bookr didn't accept that password."
            } catch (e: Exception) {
                "Can't reach Bookr at $base. Check the address, that this phone is on the " +
                        "shop's Wi-Fi, and that the network ticket view is turned on in Bookr."
            }
            runOnUiThread {
                save.isEnabled = true
                if (msg != null) {
                    result.text = msg
                } else {
                    WatchService.start(this)
                    finish()
                }
            }
        }.start()
    }
}
