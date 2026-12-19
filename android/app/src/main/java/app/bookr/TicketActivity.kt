package app.bookr

import android.annotation.SuppressLint
import android.content.ActivityNotFoundException
import android.content.Intent
import android.graphics.Bitmap
import android.net.Uri
import android.os.Bundle
import android.view.View
import android.webkit.CookieManager
import android.webkit.WebChromeClient
import android.webkit.WebResourceError
import android.webkit.WebResourceRequest
import android.webkit.WebView
import android.webkit.WebViewClient
import android.widget.Toast
import androidx.activity.OnBackPressedCallback
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import androidx.swiperefreshlayout.widget.SwipeRefreshLayout
import com.google.android.material.appbar.MaterialToolbar
import com.google.android.material.progressindicator.LinearProgressIndicator

/** One ticket: Bookr's own ticket page, without its web header, under a native toolbar. */
class TicketActivity : AppCompatActivity() {
    private lateinit var web: WebView
    private lateinit var toolbar: MaterialToolbar
    private lateinit var progress: LinearProgressIndicator
    private lateinit var swipe: SwipeRefreshLayout
    private var base = ""
    private var no = ""
    private var retried = false

    /** Hides the page's own header and tabs: the app's toolbar takes their place. */
    private val css = """
        .top,.tabs,a[href="/tickets"]{display:none!important}
        body{padding-top:0!important;background:#1c1c1e!important}
        .main{padding-top:6px!important}
        h1{font-size:20px!important;margin-top:4px!important}
        .card{border-radius:16px!important;border:0!important;background:#2a2a2d!important}
        .mark{display:none!important}
        a,button,input,select,textarea{-webkit-tap-highlight-color:transparent}
    """.trimIndent().replace("\n", "")

    @SuppressLint("SetJavaScriptEnabled")
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_ticket)
        toolbar = findViewById(R.id.toolbar)
        setSupportActionBar(toolbar)
        supportActionBar?.setDisplayHomeAsUpEnabled(true)
        progress = findViewById(R.id.progress)
        swipe = findViewById(R.id.swipe)
        web = findViewById(R.id.web)

        no = intent.getStringExtra(MainActivity.EXTRA_TICKET) ?: ""
        title = getString(R.string.ticket_title, no)
        base = Prefs(this).address.let { try { BookrClient.normalise(it) } catch (e: Exception) { it } }

        web.setBackgroundColor(ContextCompat.getColor(this, R.color.bg))
        web.settings.javaScriptEnabled = true
        web.settings.domStorageEnabled = true
        web.webChromeClient = WebChromeClient() // the pages' "Delete this note?" questions
        web.webViewClient = object : WebViewClient() {
            override fun shouldOverrideUrlLoading(view: WebView, req: WebResourceRequest): Boolean {
                val url = req.url
                if (url.scheme == "http" || url.scheme == "https") {
                    val here = Uri.parse(base)
                    if (url.host == here.host && url.port == here.port) {
                        // The page's links back to the list return to the app's own list.
                        if (url.path == "/tickets" || url.path == "/") {
                            finish()
                            return true
                        }
                        return false
                    }
                }
                openOutside(url.toString())
                return true
            }

            override fun onPageStarted(view: WebView, url: String, favicon: Bitmap?) {
                progress.visibility = View.VISIBLE
            }

            override fun onPageFinished(view: WebView, url: String) {
                progress.visibility = View.GONE
                swipe.isRefreshing = false
                view.evaluateJavascript(
                    "(function(){var s=document.getElementById('app-css');" +
                    "if(!s){s=document.createElement('style');s.id='app-css';" +
                    "document.head.appendChild(s);}s.textContent=${quote(css)};" +
                    // The top bar already says "Ticket 0000…": drop it from the heading.
                    "var h=document.querySelector('.head h1');" +
                    "if(h&&h.firstChild&&h.firstChild.nodeType==3)h.firstChild.textContent='';" +
                    "})()", null)
                // The log-on page means Bookr was restarted: log on again, once.
                view.evaluateJavascript("document.querySelector('input[name=pw]')!=null") {
                    if (it == "true" && !retried) {
                        retried = true
                        logOnThen { web.reload() }
                    }
                }
            }

            override fun onReceivedError(view: WebView, req: WebResourceRequest, err: WebResourceError) {
                if (req.isForMainFrame) {
                    progress.visibility = View.GONE
                    swipe.isRefreshing = false
                    Toast.makeText(this@TicketActivity, getString(R.string.cant_reach), Toast.LENGTH_LONG).show()
                }
            }
        }
        // Pull to refresh only at the top of the page, so scrolling up doesn't trigger it.
        swipe.setOnChildScrollUpCallback { _, _ -> web.scrollY > 0 }
        swipe.setColorSchemeColors(ContextCompat.getColor(this, R.color.accent))
        swipe.setProgressBackgroundColorSchemeColor(ContextCompat.getColor(this, R.color.surface))
        swipe.setOnRefreshListener { web.reload() }

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                if (web.canGoBack()) web.goBack() else finish()
            }
        })

        logOnThen { web.loadUrl("$base/ticket?no=" + Uri.encode(no)) }
    }

    override fun onSupportNavigateUp(): Boolean {
        finish()
        return true
    }

    private fun quote(s: String) = "'" + s.replace("\\", "\\\\").replace("'", "\\'") + "'"

    /** Hands the page view the log-on cookies, logging on first if needed. */
    private fun logOnThen(next: () -> Unit) {
        progress.visibility = View.VISIBLE
        Thread {
            val ok = try {
                Session.get(this).ensureLoggedOn()
                true
            } catch (e: Exception) {
                false
            }
            runOnUiThread {
                if (!ok) {
                    progress.visibility = View.GONE
                    Toast.makeText(this, getString(R.string.cant_log_on), Toast.LENGTH_LONG).show()
                    return@runOnUiThread
                }
                val s = Session.get(this)
                val cm = CookieManager.getInstance()
                for (c in s.cookies()) cm.setCookie(s.base, "$c; Path=/")
                cm.flush()
                next()
            }
        }.start()
    }

    /** Calls, texts, WhatsApp and email go to the phone's own apps. */
    private fun openOutside(url: String) {
        try {
            val i = if (url.startsWith("intent:")) Intent.parseUri(url, Intent.URI_INTENT_SCHEME)
                    else Intent(Intent.ACTION_VIEW, Uri.parse(url))
            startActivity(i)
        } catch (e: ActivityNotFoundException) {
            Toast.makeText(this, getString(R.string.no_app_for_link), Toast.LENGTH_SHORT).show()
        } catch (e: Exception) {
            Toast.makeText(this, getString(R.string.link_cant_open), Toast.LENGTH_SHORT).show()
        }
    }
}
