package com.khel.app.input

import android.view.InputDevice

/**
 * Assigns controllers to players: the first controller to press a button
 * becomes Player 1, the next different one Player 2.
 *
 * Slots are remembered by the device's descriptor, which stays the same when
 * a Bluetooth controller reconnects (its numeric id can change).
 */
class PlayerSlots(private val maxPlayers: Int = ACTIVE_PLAYERS) {

    private val descriptors = arrayOfNulls<String>(maxPlayers)
    private val deviceIds = IntArray(maxPlayers) { NO_DEVICE }

    /** The player index (0-based) for this device, joining it if a slot is free. */
    fun slotFor(device: InputDevice): Int? {
        val existing = descriptors.indexOf(device.descriptor)
        if (existing >= 0) {
            deviceIds[existing] = device.id
            return existing
        }
        val free = descriptors.indexOfFirst { it == null }
        if (free < 0) return null
        descriptors[free] = device.descriptor
        deviceIds[free] = device.id
        return free
    }

    /** The slot a removed device had, or null. Its slot is kept for when it comes back. */
    fun slotOfDeviceId(deviceId: Int): Int? = deviceIds.indexOf(deviceId).takeIf { it >= 0 }

    fun deviceDisconnected(deviceId: Int) {
        val i = deviceIds.indexOf(deviceId)
        if (i >= 0) deviceIds[i] = NO_DEVICE
    }

    /** Swaps Player 1 and Player 2. */
    fun swap() {
        if (maxPlayers < 2) return
        descriptors[0] = descriptors[1].also { descriptors[1] = descriptors[0] }
        deviceIds[0] = deviceIds[1].also { deviceIds[1] = deviceIds[0] }
    }

    fun joinedCount(): Int = descriptors.count { it != null }

    companion object {
        /** The spec's first version: 2 players. The engine keeps room for 4 ports. */
        const val ACTIVE_PLAYERS = 2
        private const val NO_DEVICE = -1

        /** True for game controllers; false for the Fire TV remote and keyboards. */
        fun isGameController(device: InputDevice?): Boolean {
            if (device == null || device.isVirtual) return false
            val s = device.sources
            return (s and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
                (s and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
        }
    }
}
