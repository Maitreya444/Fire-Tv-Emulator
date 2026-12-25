package com.khel.app.input

import android.content.Context
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import kotlin.math.abs

/**
 * Turns Android controller events into one libretro button mask per player.
 *
 * Buttons and the D-pad can arrive as key events; many controllers send the
 * D-pad and sticks as axes instead (AXIS_HAT_X/Y, AXIS_X/Y). Both are kept
 * separately per player and OR-ed together, so letting go of one never
 * cancels the other.
 */
class ControllerMapper(context: Context) {

    private val keyBits = IntArray(MAX_PORTS)
    private val axisBits = IntArray(MAX_PORTS)
    private val remaps = context.getSharedPreferences("remap", Context.MODE_PRIVATE)

    fun mask(port: Int): Int = keyBits[port] or axisBits[port]

    /** Returns true if the key is a game button (and updates the mask). */
    fun onKey(port: Int, device: InputDevice, keyCode: Int, down: Boolean): Boolean {
        val bit = bitFor(device, keyCode) ?: return false
        keyBits[port] = if (down) keyBits[port] or bit else keyBits[port] and bit.inv()
        return true
    }

    fun onMotion(port: Int, event: MotionEvent) {
        val hatX = event.getAxisValue(MotionEvent.AXIS_HAT_X)
        val hatY = event.getAxisValue(MotionEvent.AXIS_HAT_Y)
        val x = event.getAxisValue(MotionEvent.AXIS_X)
        val y = event.getAxisValue(MotionEvent.AXIS_Y)
        var bits = 0
        // Left stick only counts past half-way, so a resting stick never moves you.
        if (hatX < -0.5f || x < -STICK_DEADZONE) bits = bits or RetroPad.LEFT
        if (hatX > 0.5f || x > STICK_DEADZONE) bits = bits or RetroPad.RIGHT
        if (hatY < -0.5f || y < -STICK_DEADZONE) bits = bits or RetroPad.UP
        if (hatY > 0.5f || y > STICK_DEADZONE) bits = bits or RetroPad.DOWN
        // Analog triggers on some controllers
        if (event.getAxisValue(MotionEvent.AXIS_LTRIGGER) > 0.5f || event.getAxisValue(MotionEvent.AXIS_BRAKE) > 0.5f) {
            bits = bits or RetroPad.L2
        }
        if (event.getAxisValue(MotionEvent.AXIS_RTRIGGER) > 0.5f || event.getAxisValue(MotionEvent.AXIS_GAS) > 0.5f) {
            bits = bits or RetroPad.R2
        }
        axisBits[port] = bits
    }

    fun clear(port: Int) {
        keyBits[port] = 0
        axisBits[port] = 0
    }

    fun swapPlayers() {
        keyBits[0] = keyBits[1].also { keyBits[1] = keyBits[0] }
        axisBits[0] = axisBits[1].also { axisBits[1] = axisBits[0] }
    }

    /** Saves a custom button for one controller model (used by a remap screen). */
    fun setRemap(device: InputDevice, keyCode: Int, retroBit: Int?) {
        val key = "${device.descriptor}.$keyCode"
        val e = remaps.edit()
        if (retroBit == null) e.remove(key) else e.putInt(key, retroBit)
        e.apply()
    }

    private fun bitFor(device: InputDevice, keyCode: Int): Int? {
        val custom = remaps.getInt("${device.descriptor}.$keyCode", -1)
        if (custom >= 0) return custom
        return DEFAULT_MAP[keyCode]
    }

    companion object {
        const val MAX_PORTS = 4
        private const val STICK_DEADZONE = 0.5f

        /**
         * Android names face buttons by position on an Xbox-style pad
         * (A bottom, B right, X left, Y top); libretro by a SNES pad
         * (B bottom, A right, Y left, X top). Mapping by position:
         *  NES:        bottom = B, right = A
         *  Mega Drive: left/bottom/right = A/B/C, L1/top/R1 = X/Y/Z
         *              (Genesis Plus GX's own default layout)
         */
        private val DEFAULT_MAP = mapOf(
            KeyEvent.KEYCODE_BUTTON_A to RetroPad.B,
            KeyEvent.KEYCODE_BUTTON_B to RetroPad.A,
            KeyEvent.KEYCODE_BUTTON_X to RetroPad.Y,
            KeyEvent.KEYCODE_BUTTON_Y to RetroPad.X,
            KeyEvent.KEYCODE_BUTTON_L1 to RetroPad.L,
            KeyEvent.KEYCODE_BUTTON_R1 to RetroPad.R,
            KeyEvent.KEYCODE_BUTTON_L2 to RetroPad.L2,
            KeyEvent.KEYCODE_BUTTON_R2 to RetroPad.R2,
            KeyEvent.KEYCODE_BUTTON_THUMBL to RetroPad.L3,
            KeyEvent.KEYCODE_BUTTON_THUMBR to RetroPad.R3,
            KeyEvent.KEYCODE_BUTTON_START to RetroPad.START,
            KeyEvent.KEYCODE_BUTTON_SELECT to RetroPad.SELECT,
            KeyEvent.KEYCODE_DPAD_UP to RetroPad.UP,
            KeyEvent.KEYCODE_DPAD_DOWN to RetroPad.DOWN,
            KeyEvent.KEYCODE_DPAD_LEFT to RetroPad.LEFT,
            KeyEvent.KEYCODE_DPAD_RIGHT to RetroPad.RIGHT,
        )

        // Linux button codes (linux/input-event-codes.h).
        private const val SCAN_BTN_SELECT = 314
        private const val SCAN_BTN_START = 315

        /**
         * The key a controller really pressed. Fire TV's key layout for Amazon-style
         * controllers reports SELECT as BACK and START as MENU; the hardware scan
         * code tells them apart from a real Back or Menu button. The scan code alone
         * isn't enough: PlayStation-style pads use the same two for stick clicks.
         */
        fun keyCodeOf(event: KeyEvent): Int = when {
            event.keyCode == KeyEvent.KEYCODE_BACK && event.scanCode == SCAN_BTN_SELECT ->
                KeyEvent.KEYCODE_BUTTON_SELECT
            event.keyCode == KeyEvent.KEYCODE_MENU && event.scanCode == SCAN_BTN_START ->
                KeyEvent.KEYCODE_BUTTON_START
            else -> event.keyCode
        }

        /** Keys that open the pause menu instead of reaching the game. */
        fun isMenuKey(keyCode: Int): Boolean =
            keyCode == KeyEvent.KEYCODE_BUTTON_MODE || keyCode == KeyEvent.KEYCODE_MENU ||
                keyCode == KeyEvent.KEYCODE_BACK

        fun anyAxisActive(event: MotionEvent): Boolean =
            abs(event.getAxisValue(MotionEvent.AXIS_HAT_X)) > 0.5f || abs(event.getAxisValue(MotionEvent.AXIS_HAT_Y)) > 0.5f
    }
}
