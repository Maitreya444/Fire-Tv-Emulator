package com.khel.app.input

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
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
 * Keeps controllers that use classic Bluetooth quick while a game runs.
 *
 * Fire OS puts such a controller's link into power saving seven seconds after it
 * last woke up, even while its buttons are being pressed. From then on the
 * controller may only send once every 112 ms, so presses arrive up to 112 ms late.
 * Awake, it sends every 5 ms.
 *
 * Android wakes the link whenever it opens a new channel to the device, so we make
 * it open one each time the link has just fallen asleep. Doing that earlier changes
 * nothing: the seven seconds keep running.
 *
 * Bluetooth LE controllers aren't put to sleep like this and are left alone.
 */
class BluetoothWaker(private val context: Context) {

    private var worker: HandlerThread? = null

    fun start() {
        // From Android 12 on this needs a permission the player would have to grant.
        if (worker != null || Build.VERSION.SDK_INT > Build.VERSION_CODES.R) return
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
    }

    /** Players switch controllers on and off during a game. */
    @SuppressLint("MissingPermission")  // BLUETOOTH is in the manifest for these versions
    private fun lookForPads(pads: MutableMap<String, PadWaker>, handler: Handler) {
        val connected = classicControllers().associateBy { it.address }
        if (connected.keys == pads.keys) return
        Log.i(TAG, "bluetooth: keeping awake: ${connected.values.map { it.name }}")
        for (gone in pads.keys - connected.keys) pads.remove(gone)?.stop()
        for (new in connected.keys - pads.keys) {
            pads[new] = PadWaker(context, connected.getValue(new), handler).also { it.run() }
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
        return paired.groupBy { it.name }
            // Two paired pads with one name but only one connected: leave them. Asking the
            // absent one makes the stick search for it, which slows every controller down.
            .filter { (name, same) -> same.size <= (connected[name] ?: 0) }
            .flatMap { it.value }
            .filter { it.type == BluetoothDevice.DEVICE_TYPE_CLASSIC }
    }

    private companion object {
        const val LOOK_EVERY_MS = 5000L
    }
}

/**
 * Wakes one controller again and again. Everything here runs on the [handler]'s thread.
 *
 * Any request that needs a new channel will do; the answer doesn't matter. But now and
 * then a controller forgets its half of opening the channel. Then Android waits up to a
 * minute for it, and until that is over the same kind of request does nothing. So there
 * are three kinds, and each can be stuck without holding up the others.
 */
@SuppressLint("MissingPermission")
private class PadWaker(
    private val context: Context,
    private val pad: BluetoothDevice,
    private val handler: Handler,
) : Runnable {

    private var stopped = false
    private var wokenAt = 0L
    private var serialPortAsked = false  // and not answered yet
    private var servicesFreeAt = 0L
    private var gattFreeAt = 0L

    override fun run() {
        handler.postDelayed(this, WAKE_EVERY_MS)
        val now = SystemClock.uptimeMillis()
        when {
            !serialPortAsked -> askForSerialPort()
            now >= servicesFreeAt -> {
                Log.i(TAG, "bluetooth: no answer from ${pad.name}, asking a second way")
                servicesFreeAt = now + GIVES_UP_AFTER_MS
                pad.fetchUuidsWithSdp()
            }
            now >= gattFreeAt -> {
                Log.i(TAG, "bluetooth: no answer from ${pad.name}, asking a third way")
                gattFreeAt = now + GIVES_UP_AFTER_MS
                pad.connectGatt(context, false, CloseGatt, BluetoothDevice.TRANSPORT_BREDR)
            }
            else -> return
        }
        wokenAt = now
    }

    fun stop() {
        stopped = true
        handler.removeCallbacks(this)
    }

    /** A controller has no serial port, and normally says so within 0.1 s. */
    private fun askForSerialPort() {
        serialPortAsked = true
        thread(name = "bluetooth-ask") {  // because connect() waits for the answer
            try {
                pad.createInsecureRfcommSocketToServiceRecord(SERIAL_PORT).use { it.connect() }
            } catch (_: IOException) {
                // As expected.
            }
            handler.post { serialPortAnswered() }
        }
    }

    private fun serialPortAnswered() {
        serialPortAsked = false
        // If that took so long that the link fell asleep again, don't wait for the next turn.
        if (stopped || SystemClock.uptimeMillis() - wokenAt < WAKE_EVERY_MS) return
        handler.removeCallbacks(this)
        run()
    }

    private object CloseGatt : BluetoothGattCallback() {
        override fun onConnectionStateChange(gatt: BluetoothGatt, status: Int, newState: Int) = gatt.close()
    }

    private companion object {
        /** Just over the seven seconds, plus the 0.1 s that waking takes. */
        const val WAKE_EVERY_MS = 7300L

        /** Android's longest wait for a controller's half of a channel, and a bit. */
        const val GIVES_UP_AFTER_MS = 61_000L

        /** The standard Bluetooth serial port service. */
        val SERIAL_PORT: UUID = UUID.fromString("00001101-0000-1000-8000-00805f9b34fb")
    }
}
