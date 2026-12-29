package com.khel.app.input

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.os.SystemClock
import android.util.Log
import android.view.InputDevice
import java.io.IOException
import java.util.UUID
import kotlin.concurrent.thread

private const val TAG = "khel"

/**
 * Keeps controllers that use classic Bluetooth quick while the app is open.
 *
 * Fire OS puts such a controller's link into power saving seven seconds after it last
 * sent the controller something, even while its buttons are being pressed. From then on
 * the controller may only send once every 112 ms, so presses arrive up to 112 ms late.
 * Awake, it sends every 5 ms.
 *
 * So every few seconds we have Android send it something: see [HidService]. That keeps a
 * link awake but doesn't wake one that sleeps. Opening a new channel does: see [PadWaker].
 *
 * Bluetooth LE controllers aren't put to sleep like this and are left alone.
 */
class BluetoothWaker(private val context: Context) {

    private val hidService = HidService(context)
    private var worker: HandlerThread? = null

    fun start() {
        // From Android 12 on this needs a permission the player would have to grant.
        if (worker != null || Build.VERSION.SDK_INT > Build.VERSION_CODES.R) return
        hidService.connect()
        // Not the UI thread: these calls wait for the Bluetooth service.
        val thread = HandlerThread("bluetooth-waker").apply { start() }
        worker = thread
        val handler = Handler(thread.looper)
        val pads = HashMap<String, PadWaker>()
        handler.post(object : Runnable {
            override fun run() {
                handler.postDelayed(this, LOOK_EVERY_MS)
                lookForPads(pads, handler)
            }
        })
    }

    fun stop() {
        worker?.quit()
        worker = null
        hidService.disconnect()
    }

    /** Players switch controllers on and off at any time. */
    @SuppressLint("MissingPermission")  // BLUETOOTH is in the manifest for these versions
    private fun lookForPads(pads: MutableMap<String, PadWaker>, handler: Handler) {
        val connected = classicControllers().associateBy { it.address }
        if (connected.keys == pads.keys) return
        Log.i(TAG, "bluetooth: keeping awake: ${connected.values.map { it.name }}")
        for (gone in pads.keys - connected.keys) pads.remove(gone)?.stop()
        for (new in connected.keys - pads.keys) {
            pads[new] = PadWaker(hidService, connected.getValue(new), handler).also { it.start() }
        }
    }

    /**
     * The connected controllers that use classic Bluetooth. Android doesn't say which
     * paired device an input device is, so they are matched by name.
     */
    @SuppressLint("MissingPermission")
    private fun classicControllers(): List<BluetoothDevice> {
        val manager = context.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager
        val paired = manager?.adapter?.bondedDevices.orEmpty()
        val connected = InputDevice.getDeviceIds().map { InputDevice.getDevice(it) }
            .filter { PlayerSlots.isGameController(it) }
            .groupingBy { it?.name }.eachCount()
        return paired.filter { it.type == BluetoothDevice.DEVICE_TYPE_CLASSIC && it.name in connected }
            .groupBy { it.name }
            .flatMap { (name, same) ->
                // Two paired pads with one name but only one connected: which one? Asking the absent
                // one makes the stick search for it, which slows every controller down.
                if (same.size <= (connected[name] ?: 0)) same else same.filter { hidService.isConnected(it) == true }
            }
    }

    private companion object {
        const val LOOK_EVERY_MS = 5000L
    }
}

/**
 * Wakes one controller and keeps it awake. Everything here runs on the [handler]'s thread.
 *
 * Android wakes a link whenever it opens a new channel to the device. Any request that needs
 * one will do; the answer doesn't matter. But now and then a controller forgets its half of
 * opening the channel, and until Android gives up on it, the same kind of request does
 * nothing. So there are two kinds, and one can be stuck without holding up the other.
 */
@SuppressLint("MissingPermission")
private class PadWaker(
    private val hidService: HidService,
    private val pad: BluetoothDevice,
    private val handler: Handler,
) {
    private var stopped = false
    private var keptAwake = false
    private var serialPortAsked = false  // and not answered yet
    private var servicesFreeAt = 0L

    private val keepAwake = object : Runnable {
        override fun run() {
            handler.postDelayed(this, KEEP_AWAKE_EVERY_MS)
            val worked = hidService.askSomething(pad)
            if (worked != keptAwake) wakeAfter(if (worked) CHECK_EVERY_MS else 0)
            keptAwake = worked
        }
    }

    private val wake = object : Runnable {
        override fun run() {
            // Once awake it should stay so. The slow round is for when something else put it to sleep.
            handler.postDelayed(this, if (keptAwake) CHECK_EVERY_MS else WAKE_EVERY_MS)
            openAChannel()
        }
    }

    fun start() {
        wake.run()
        handler.postDelayed(keepAwake, FIRST_ASK_MS)
    }

    fun stop() {
        stopped = true
        handler.removeCallbacks(keepAwake)
        handler.removeCallbacks(wake)
    }

    private fun wakeAfter(ms: Long) {
        handler.removeCallbacks(wake)
        handler.postDelayed(wake, ms)
    }

    private fun openAChannel() {
        val now = SystemClock.uptimeMillis()
        if (!serialPortAsked) {
            askForSerialPort()
        } else if (now >= servicesFreeAt) {
            Log.i(TAG, "bluetooth: no answer from ${pad.name}, asking a second way")
            servicesFreeAt = now + GIVES_UP_AFTER_MS
            pad.fetchUuidsWithSdp()
        }
    }

    /** A controller has no serial port, and normally says so within 0.1 s. */
    private fun askForSerialPort() {
        val askedAt = SystemClock.uptimeMillis()
        serialPortAsked = true
        thread(name = "bluetooth-ask") {  // because connect() waits for the answer
            try {
                pad.createInsecureRfcommSocketToServiceRecord(SERIAL_PORT).use { it.connect() }
            } catch (_: IOException) {
                // As expected.
            }
            handler.post {
                serialPortAsked = false
                // If that took so long that the link fell asleep again, don't wait for the next turn.
                if (!stopped && !keptAwake && SystemClock.uptimeMillis() - askedAt >= WAKE_EVERY_MS) wakeAfter(0)
            }
        }
    }

    private companion object {
        /** Well within the seven seconds, so that one may get lost. */
        const val KEEP_AWAKE_EVERY_MS = 3000L

        /** Waking takes about 0.1 s; until then there is nothing to keep awake. */
        const val FIRST_ASK_MS = 500L
        const val CHECK_EVERY_MS = 30_000L

        /** When it can't be kept awake: just over the seven seconds, plus the 0.1 s that waking takes. */
        const val WAKE_EVERY_MS = 7300L

        /** Android's longest wait for a controller's half of a channel, and a bit. */
        const val GIVES_UP_AFTER_MS = 61_000L

        /** The standard Bluetooth serial port service. */
        val SERIAL_PORT: UUID = UUID.fromString("00001101-0000-1000-8000-00805f9b34fb")
    }
}
