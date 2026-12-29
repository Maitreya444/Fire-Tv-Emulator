package com.khel.app

import android.app.Activity
import android.app.Application
import android.os.Bundle
import com.khel.app.input.BluetoothWaker
import com.khel.app.store.Store

/**
 * Keeps controllers quick on every screen, for as long as one of the app's screens is showing, and
 * the store, whose downloads go on from one screen to the next.
 */
class KhelApp : Application(), Application.ActivityLifecycleCallbacks {

    /** Null if this app was built without one. For the UI thread. */
    val store: Store? by lazy { if (Store.exists) Store(this) else null }

    private val bluetoothWaker by lazy { BluetoothWaker(this) }
    private var showing = 0

    override fun onCreate() {
        super.onCreate()
        registerActivityLifecycleCallbacks(this)
    }

    // From one screen to the next, the new one starts before the old one stops.
    override fun onActivityStarted(activity: Activity) {
        if (showing++ == 0) bluetoothWaker.start()
    }

    override fun onActivityStopped(activity: Activity) {
        if (--showing == 0) bluetoothWaker.stop()
    }

    override fun onActivityCreated(activity: Activity, savedInstanceState: Bundle?) {}
    override fun onActivityResumed(activity: Activity) {}
    override fun onActivityPaused(activity: Activity) {}
    override fun onActivitySaveInstanceState(activity: Activity, outState: Bundle) {}
    override fun onActivityDestroyed(activity: Activity) {}
}
