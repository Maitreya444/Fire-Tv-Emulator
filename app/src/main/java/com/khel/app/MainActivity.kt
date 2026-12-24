package com.khel.app

import android.os.Bundle
import android.view.KeyEvent
import android.view.MotionEvent
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import com.khel.app.input.PlayerSlots

/**
 * Milestone 0 test screen: shows that C++ is linked and that up to two
 * controllers are detected and given player slots. The game library and the
 * game screen replace this in later milestones.
 */
class MainActivity : AppCompatActivity() {

    private val players = PlayerSlots()
    private lateinit var playersView: TextView
    private lateinit var lastInputView: TextView
    private val lastButton = arrayOfNulls<String>(PlayerSlots.ACTIVE_PLAYERS)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)
        findViewById<TextView>(R.id.engineVersion).text =
            "Engine ${NativeEngine.engineVersion()}"
        playersView = findViewById(R.id.players)
        lastInputView = findViewById(R.id.lastInput)
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val device = event.device
        if (!PlayerSlots.isGameController(device)) {
            return super.dispatchKeyEvent(event)  // the remote keeps working as normal
        }
        if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) {
            val slot = players.slotFor(device!!)
            if (slot != null) {
                lastButton[slot] = KeyEvent.keyCodeToString(event.keyCode).removePrefix("KEYCODE_")
                render(device.name)
            }
        }
        return true
    }

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        // Sticks and some D-pads arrive here as axes (AXIS_HAT_X / AXIS_HAT_Y).
        if (PlayerSlots.isGameController(event.device)) return true
        return super.dispatchGenericMotionEvent(event)
    }

    private fun render(deviceName: String) {
        playersView.text = (0 until PlayerSlots.ACTIVE_PLAYERS).joinToString("\n") { i ->
            val b = lastButton[i]
            "Player ${i + 1}: " + (b ?: "press A to join")
        }
        lastInputView.text = "Last: $deviceName"
    }
}
