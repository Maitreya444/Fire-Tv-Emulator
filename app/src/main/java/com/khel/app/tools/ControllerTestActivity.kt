package com.khel.app.tools

import android.app.Activity
import android.graphics.Color
import android.os.Bundle
import android.os.SystemClock
import android.view.Gravity
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.widget.LinearLayout
import android.widget.TextView
import com.khel.app.input.BluetoothWaker
import com.khel.app.input.ControllerMapper
import com.khel.app.input.PlayerSlots
import kotlin.math.sqrt

/**
 * The lag test screen from the spec.
 *
 *  - For each controller: how often it reports (events per second while you
 *    move the stick or D-pad) and how uneven the gaps are (jitter).
 *  - A big square flashes white on every button press. Film the controller and
 *    the TV together in slow motion: frames between the press and the flash
 *    = total lag (controller + stick + app + TV). At 240 fps, 1 frame ≈ 4 ms.
 *
 * Press Back on the remote to leave.
 */
class ControllerTestActivity : Activity() {

    private class Stats(val name: String) {
        val gaps = ArrayDeque<Long>()
        var last = 0L
        var lastButton = "-"
        fun add(time: Long) {
            if (last != 0L) {
                gaps.addLast(time - last)
                if (gaps.size > 120) gaps.removeFirst()
            }
            last = time
        }
    }

    private val stats = LinkedHashMap<Int, Stats>()
    private lateinit var bluetoothWaker: BluetoothWaker
    private lateinit var flash: View
    private lateinit var text: TextView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        bluetoothWaker = BluetoothWaker(this)
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            setBackgroundColor(Color.rgb(10, 18, 14))
            setPadding(64, 64, 64, 64)
        }
        flash = View(this).apply { setBackgroundColor(Color.DKGRAY) }
        text = TextView(this).apply {
            setTextColor(Color.rgb(233, 255, 244))
            textSize = 22f
            gravity = Gravity.TOP
            setPadding(64, 0, 0, 0)
            text = "Press buttons and move the stick on each controller."
        }
        root.addView(flash, LinearLayout.LayoutParams(480, 480))
        root.addView(text, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1f))
        setContentView(root)
    }

    // As in a game, so the numbers here are the ones that count.
    override fun onResume() {
        super.onResume()
        bluetoothWaker.start()
    }

    override fun onPause() {
        bluetoothWaker.stop()
        super.onPause()
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (!PlayerSlots.isGameController(event.device)) return super.dispatchKeyEvent(event)
        val s = stats.getOrPut(event.deviceId) { Stats(event.device.name) }
        if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) {
            s.lastButton = KeyEvent.keyCodeToString(ControllerMapper.keyCodeOf(event)).removePrefix("KEYCODE_")
            flash.setBackgroundColor(Color.WHITE)
        } else if (event.action == KeyEvent.ACTION_UP) {
            flash.setBackgroundColor(Color.DKGRAY)
        }
        render()
        return true
    }

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        if (!PlayerSlots.isGameController(event.device)) return super.dispatchGenericMotionEvent(event)
        val s = stats.getOrPut(event.deviceId) { Stats(event.device.name) }
        // Batched samples carry their own times; count each one.
        for (i in 0 until event.historySize) s.add(event.getHistoricalEventTime(i))
        s.add(event.eventTime)
        render()
        return true
    }

    private fun render() {
        val now = SystemClock.uptimeMillis()
        text.text = stats.values.joinToString("\n\n") { s ->
            val gaps = s.gaps
            val line = if (gaps.size < 10 || now - s.last > 1000) {
                "move the stick or D-pad to measure"
            } else {
                val mean = gaps.average()
                val jitter = sqrt(gaps.map { (it - mean) * (it - mean) }.average())
                "%.0f reports/s, jitter %.1f ms".format(1000.0 / mean, jitter)
            }
            "${s.name}\n  $line\n  last button: ${s.lastButton}"
        }
    }
}
