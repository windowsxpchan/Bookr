package app.bookr

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.content.ActivityNotFoundException
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Color
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.Menu
import android.view.MenuItem
import android.view.View
import android.webkit.CookieManager
import android.webkit.WebChromeClient
import android.webkit.WebResourceRequest
import android.webkit.WebView
import android.webkit.WebViewClient
import android.widget.Button
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast

/** The tickets: Bookr's network ticket view, with the phone's own apps for calls and messages. */
class MainActivity : Activity() {
    companion object {
        const val EXTRA_TICKET = "ticket"
    }

    private lateinit var web: WebView
    private lateinit var problem: LinearLayout
    private lateinit var problemText: TextView
    private val ui = Handler(Looper.getMainLooper())
    private var base = ""
    private var loggedOnAt = 0L
    private var pendingTicket: String? = null

    @SuppressLint("SetJavaScriptEnabled")
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WatchService.channels(this)
        actionBar?.title = "Bookr"

        web = WebView(this)
        web.setBackgroundColor(Color.rgb(32, 32, 32))
        web.settings.javaScriptEnabled = true
        web.settings.domStorageEnabled = true
        web.webChromeClient = WebChromeClient() // shows the pages' "Delete this note?" questions
        web.webViewClient = object : WebViewClient() {
            override fun shouldOverrideUrlLoading(view: WebView, req: WebResourceRequest): Boolean {
                val url = req.url
                if (url.scheme == "http" || url.scheme == "https") {
                    val here = Uri.parse(base)
                    if (url.host == here.host && url.port == here.port) return false
                }
                openOutside(url.toString())
                return true
            }

            override fun onPageFinished(view: WebView, url: String) {
                actionBar?.title = view.title?.substringAfterLast(" - ")?.ifBlank { null } ?: "Bookr"
                // The log-on page means Bookr was restarted: log on again for the technician.
                view.evaluateJavascript("document.querySelector('input[name=pw]')!=null") {
                    if (it == "true" && System.currentTimeMillis() - loggedOnAt > 15_000)
                        logOnThen { web.reload() }
                }
            }

            override fun onReceivedError(view: WebView, req: WebResourceRequest,
                                         err: android.webkit.WebResourceError) {
                if (req.isForMainFrame) showProblem("Can't reach Bookr at $base.\n\n" +
                        "Check this phone is on the shop's Wi-Fi and Bookr is open on the main PC.")
            }
        }

        problemText = TextView(this).apply {
            setTextColor(Color.rgb(240, 240, 240))
            textSize = 16f
            gravity = Gravity.CENTER
        }
        val retry = Button(this).apply { text = "Try again"; setOnClickListener { start() } }
        val settings = Button(this).apply { text = "Settings"; setOnClickListener { openSettings() } }
        problem = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            setPadding(48, 48, 48, 48)
            setBackgroundColor(Color.rgb(32, 32, 32))
            addView(problemText)
            addView(retry)
            addView(settings)
            visibility = View.GONE
        }
        setContentView(FrameLayout(this).apply {
            addView(web)
            addView(problem)
        })

        pendingTicket = intent.getStringExtra(EXTRA_TICKET)
        askForNotifications()
    }

    override fun onResume() {
        super.onResume()
        val prefs = Prefs(this)
        if (!prefs.configured) {
            openSettings()
            return
        }
        val b = try { BookrClient.normalise(prefs.address) } catch (e: Exception) { "" }
        if (b != base || web.url == null) {
            base = b
            start()
        } else if (pendingTicket != null) {
            web.loadUrl("$base/ticket?no=${pendingTicket}")
            pendingTicket = null
        }
        WatchService.start(this)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        intent.getStringExtra(EXTRA_TICKET)?.let { pendingTicket = it }
    }

    private fun start() {
        problem.visibility = View.GONE
        logOnThen {
            val t = pendingTicket
            pendingTicket = null
            web.loadUrl(if (t != null) "$base/ticket?no=$t" else "$base/tickets")
        }
    }

    /** Logs on in the background, hands the cookies to the page view, then runs next. */
    private fun logOnThen(next: () -> Unit) {
        val prefs = Prefs(this)
        Thread {
            val client = BookrClient(prefs.address, prefs.password, prefs.who)
            try {
                client.logOn()
                loggedOnAt = System.currentTimeMillis()
                ui.post {
                    val cm = CookieManager.getInstance()
                    for (c in client.cookies) cm.setCookie(client.base, "$c; Path=/")
                    cm.flush()
                    problem.visibility = View.GONE
                    next()
                }
            } catch (e: WrongPassword) {
                ui.post { showProblem("Bookr didn't accept the password.\n\nCheck it in Settings: " +
                        "it's the one set in Bookr under Setup > Network ticket view.") }
            } catch (e: Exception) {
                ui.post { showProblem("Can't reach Bookr at ${client.base}.\n\n" +
                        "Check this phone is on the shop's Wi-Fi and Bookr is open on the main PC.") }
            }
        }.start()
    }

    private fun showProblem(text: String) {
        problemText.text = text
        problem.visibility = View.VISIBLE
    }

    /** Calls, texts, WhatsApp and email go to the phone's own apps. */
    private fun openOutside(url: String) {
        try {
            val i = if (url.startsWith("intent:")) Intent.parseUri(url, Intent.URI_INTENT_SCHEME)
                    else Intent(Intent.ACTION_VIEW, Uri.parse(url))
            startActivity(i)
        } catch (e: ActivityNotFoundException) {
            Toast.makeText(this, "No app on this phone can open that.", Toast.LENGTH_SHORT).show()
        } catch (e: Exception) {
            Toast.makeText(this, "That link can't be opened.", Toast.LENGTH_SHORT).show()
        }
    }

    private fun askForNotifications() {
        if (Build.VERSION.SDK_INT >= 33 &&
            checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
            requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 1)
    }

    private fun openSettings() = startActivity(Intent(this, SetupActivity::class.java))

    override fun onCreateOptionsMenu(menu: Menu): Boolean {
        menu.add(0, 1, 0, "Tickets").setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM)
        menu.add(0, 2, 1, "Refresh")
        menu.add(0, 3, 2, "Settings")
        return true
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean {
        when (item.itemId) {
            1 -> web.loadUrl("$base/tickets")
            2 -> web.reload()
            3 -> openSettings()
            else -> return super.onOptionsItemSelected(item)
        }
        return true
    }

    @Deprecated("Back on older Android versions")
    override fun onBackPressed() {
        if (problem.visibility != View.VISIBLE && web.canGoBack()) web.goBack()
        else @Suppress("DEPRECATION") super.onBackPressed()
    }
}
