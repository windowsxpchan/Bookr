package app.bookr

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Color
import android.os.Bundle
import android.view.Gravity
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import com.google.android.material.button.MaterialButton
import com.google.zxing.BarcodeFormat
import com.google.zxing.DecodeHintType
import com.google.zxing.client.android.BeepManager
import com.journeyapps.barcodescanner.BarcodeCallback
import com.journeyapps.barcodescanner.BarcodeResult
import com.journeyapps.barcodescanner.DecoratedBarcodeView
import com.journeyapps.barcodescanner.DefaultDecoderFactory

/**
 * Scans the barcode on a booking slip with ZXing. Bookr prints the ticket number as CODE39, so
 * only CODE39 is decoded, only an 8-character ticket number counts, and the same number has to be read
 * twice in a row before it is accepted: a single misread never opens the wrong ticket.
 * Returns the ticket number as EXTRA_TICKET.
 */
class ScanActivity : AppCompatActivity() {
    companion object {
        private const val CAMERA_REQUEST = 7
        private const val READS_NEEDED = 2
    }

    private lateinit var view: DecoratedBarcodeView
    private lateinit var beep: BeepManager
    private var last = ""
    private var count = 0
    private var done = false
    private var torch = false

    private val callback = object : BarcodeCallback {
        override fun barcodeResult(result: BarcodeResult) {
            if (done) return
            val text = result.text?.trim() ?: return
            if (text.length != 8 || !text.all { it.isDigit() || it in 'A'..'Z' }) {
                count = 0
                return
            }
            if (text == last) count++ else { last = text; count = 1 }
            if (count < READS_NEEDED) return
            done = true
            try { beep.playBeepSoundAndVibrate() } catch (e: Exception) { }
            setResult(RESULT_OK, Intent().putExtra(MainActivity.EXTRA_TICKET, text))
            finish()
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        title = "Scan a booking slip"
        supportActionBar?.setDisplayHomeAsUpEnabled(true)

        view = DecoratedBarcodeView(this)
        view.barcodeView.decoderFactory = DefaultDecoderFactory(
            listOf(BarcodeFormat.CODE_39),
            mapOf(DecodeHintType.TRY_HARDER to true),
            null, 0)
        view.setStatusText("Hold the barcode on the booking slip inside the box")
        view.decodeContinuous(callback)

        val light = MaterialButton(this).apply {
            text = "Light"
            setOnClickListener {
                torch = !torch
                if (torch) view.setTorchOn() else view.setTorchOff()
            }
        }
        val root = FrameLayout(this).apply {
            fitsSystemWindows = true
            setBackgroundColor(Color.BLACK)
            addView(view, ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT))
            addView(light, FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply {
                bottomMargin = (48 * resources.displayMetrics.density).toInt()
            })
        }
        setContentView(root)
        beep = BeepManager(this).apply { isBeepEnabled = false; isVibrateEnabled = true }

        if (checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED)
            requestPermissions(arrayOf(Manifest.permission.CAMERA), CAMERA_REQUEST)
    }

    override fun onRequestPermissionsResult(code: Int, perms: Array<out String>, results: IntArray) {
        super.onRequestPermissionsResult(code, perms, results)
        if (code != CAMERA_REQUEST) return
        if (results.firstOrNull() == PackageManager.PERMISSION_GRANTED) view.resume()
        else {
            setContentView(TextView(this).apply {
                text = "Bookr needs the camera to scan booking slips. Allow it in the phone's settings for Bookr."
                gravity = Gravity.CENTER
                setPadding(64, 64, 64, 64)
            })
        }
    }

    override fun onResume() {
        super.onResume()
        if (checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED)
            view.resume()
    }

    override fun onPause() {
        super.onPause()
        view.pause()
    }

    override fun onSupportNavigateUp(): Boolean {
        finish()
        return true
    }
}
