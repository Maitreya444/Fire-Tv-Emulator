package com.khel.app.input

import android.bluetooth.BluetoothDevice
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.os.Build
import android.os.IBinder
import android.os.Parcel
import android.os.RemoteException
import android.util.Log

private const val TAG = "khel"

/**
 * The part of Android that talks to classic-Bluetooth controllers. Any app may use this
 * service, but Android has no public class for it, so the calls are made by number.
 *
 * The numbers are the order of the calls in IBluetoothHidHost.aidl of Android 9 (Fire OS 7).
 * Other versions number them differently, so there this class does nothing. On Android 9 it
 * first checks, with calls whose answers are known, that the numbers really are these.
 */
class HidService(private val context: Context) {

    @Volatile private var service: IBinder? = null
    private var bound = false
    private var numbersAreRight: Boolean? = null  // null: not checked yet

    private val connection = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName, binder: IBinder) {
            service = binder
        }

        override fun onServiceDisconnected(name: ComponentName) {
            service = null  // Bluetooth was switched off; Android connects again by itself
        }
    }

    fun connect() {
        if (bound || Build.VERSION.SDK_INT != Build.VERSION_CODES.P) return
        val found = context.packageManager.resolveService(Intent(INTERFACE), 0)?.serviceInfo ?: return
        bound = context.bindService(
            Intent().setComponent(ComponentName(found.packageName, found.name)), connection, 0,
        )
    }

    fun disconnect() {
        if (bound) context.unbindService(connection)
        bound = false
        service = null
    }

    /**
     * Has Android send [pad] a tiny question over the channel they already share. The answer
     * doesn't matter. Returns false if that isn't possible.
     */
    fun askSomething(pad: BluetoothDevice): Boolean = check(pad) && call(GET_PROTOCOL_MODE, pad) == YES

    /** Whether [pad] is connected now, or null if this service can't tell. */
    fun isConnected(pad: BluetoothDevice): Boolean? =
        if (service == null) null else call(GET_CONNECTION_STATE, pad)?.let { it == STATE_CONNECTED }

    /**
     * The call after [GET_PROTOCOL_MODE] unpairs the controller, so a wrong number would do
     * harm. The two calls checked here only read, and no other call gives these answers.
     */
    private fun check(pad: BluetoothDevice): Boolean {
        numbersAreRight?.let { return it }
        if (call(GET_CONNECTION_STATE, pad) != STATE_CONNECTED) return false  // not connected (yet)
        val right = call(GET_PRIORITY, pad) in PRIORITIES
        Log.i(TAG, "bluetooth: ${if (right) "can keep controllers awake" else "unknown service, leaving it alone"}")
        numbersAreRight = right
        return right
    }

    /** Calls a function that takes a device and returns a number; null if it failed. */
    private fun call(number: Int, pad: BluetoothDevice): Int? {
        val binder = service ?: return null
        val request = Parcel.obtain()
        val reply = Parcel.obtain()
        return try {
            request.writeInterfaceToken(INTERFACE)
            request.writeInt(1)  // a device follows
            pad.writeToParcel(request, 0)
            if (!binder.transact(number, request, reply, 0)) return null
            reply.readException()
            reply.readInt()
        } catch (e: RemoteException) {
            null
        } catch (e: RuntimeException) {  // the service refused, for example for lack of a permission
            Log.w(TAG, "bluetooth: call $number failed: $e")
            null
        } finally {
            request.recycle()
            reply.recycle()
        }
    }

    private companion object {
        const val INTERFACE = "android.bluetooth.IBluetoothHidHost"
        const val GET_CONNECTION_STATE = IBinder.FIRST_CALL_TRANSACTION + 4
        const val GET_PRIORITY = IBinder.FIRST_CALL_TRANSACTION + 6
        const val GET_PROTOCOL_MODE = IBinder.FIRST_CALL_TRANSACTION + 7
        const val STATE_CONNECTED = 2
        const val YES = 1

        /** "On" and "connect automatically": what a controller in use has. */
        val PRIORITIES = setOf(100, 1000)
    }
}
