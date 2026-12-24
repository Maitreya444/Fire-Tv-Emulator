package com.khel.app.input

import android.view.InputDevice

/**
 * Assigns controllers to player slots: the first controller to press a button
 * becomes Player 1, the next a different one becomes Player 2, and so on.
 *
 * Slots are keyed by the device's descriptor, which stays the same when a
 * Bluetooth controller reconnects (its numeric device ID can change).
 */
class PlayerSlots(private val maxPlayers: Int = ACTIVE_PLAYERS) {

    private val slots = arrayOfNulls<String>(maxPlayers)

    /** Returns the player index (0-based) for this device, joining it if a slot is free. */
    fun slotFor(device: InputDevice): Int? {
        val id = device.descriptor
        val existing = slots.indexOf(id)
        if (existing >= 0) return existing
        val free = slots.indexOfFirst { it == null }
        if (free < 0) return null
        slots[free] = id
        return free
    }

    fun release(device: InputDevice) {
        val i = slots.indexOf(device.descriptor)
        if (i >= 0) slots[i] = null
    }

    fun joinedCount(): Int = slots.count { it != null }

    companion object {
        /** The spec's first version: 2 players. The engine keeps room for 4. */
        const val ACTIVE_PLAYERS = 2
        const val MAX_PORTS = 4

        /** True for game controllers; false for the Fire TV remote and keyboards. */
        fun isGameController(device: InputDevice?): Boolean {
            if (device == null || device.isVirtual) return false
            val s = device.sources
            return (s and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
                (s and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
        }
    }
}
