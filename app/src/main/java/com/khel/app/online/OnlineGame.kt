package com.khel.app.online

import android.content.Context
import android.net.wifi.WifiManager
import android.os.Build
import android.view.View
import android.widget.TextView
import com.khel.app.NativeEngine
import com.khel.app.R
import com.khel.app.online.OnlineStatus.End
import com.khel.app.online.OnlineStatus.Phase

/**
 * The online side of the game that is open: finds the friend, then watches how it goes.
 *
 *   host:   open a room → show its code → a friend comes → connect
 *   guest:  joined a room already → tell the host how to reach this TV → connect
 *
 * After that the engine does the work. UI thread only.
 */
class OnlineGame(
    private val context: Context,
    private val handle: Long,
    private val game: RoomGame,
    /** Shown over the game while it stands still. */
    private val notice: TextView,
    private val events: Events,
) {
    interface Events {
        /** Both see the same game now. */
        fun onConnected()

        /** The player doesn't want to wait any longer. */
        fun onGaveUp()

        /** The friend is gone. A host's game can go on. */
        fun onEnded(why: String)
    }

    var isGuest = false
        private set

    /** The player waits for a friend, so the game stands still behind a sheet. */
    val isConnecting: Boolean get() = sheet != null

    var isPlaying = false
        private set

    var status: OnlineStatus? = null
        private set

    private var rooms: Rooms? = null  // a new one for each attempt
    private var seat: Seat? = null
    private var sheet: OnlineSheet? = null
    private var stillFor = 0

    // On a sleeping Wi-Fi, packets wait up to a tenth of a second.
    private val wifi: WifiManager.WifiLock = run {
        @Suppress("DEPRECATION")
        val mode = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) WifiManager.WIFI_MODE_FULL_LOW_LATENCY
        else WifiManager.WIFI_MODE_FULL_HIGH_PERF
        val manager = context.applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager
        manager.createWifiLock(mode, "khel:online").apply { setReferenceCounted(false) }
    }

    /** Host: gets a code to tell a friend. */
    fun invite() = invite(context.getString(R.string.online_getting_code))

    private fun invite(text: String) {
        val wanted = game
        start(text).ask({ open(wanted) }) { room -> room.onSuccess(::findOwnAddress).onFailure(::fail) }
    }

    /** Guest: [seat] is in the room of a friend who is waiting. */
    fun join(seat: Seat) {
        isGuest = true
        start(context.getString(R.string.online_connecting))
        findOwnAddress(seat)
    }

    /** Ends it, whatever it is doing. The host's game goes on. */
    fun leave() {
        stop()
        closeSheet()
    }

    // ---- connecting ------------------------------------------------------------

    private fun start(text: String): Rooms {
        stop()
        val shown = sheet ?: OnlineSheet(context, game.title, tryAgain = ::invite, giveUp = ::giveUp).also {
            it.show()
            sheet = it
        }
        shown.showWaiting(text)
        wifi.acquire()
        return Rooms().also { rooms = it }
    }

    private fun giveUp() {
        leave()
        events.onGaveUp()
    }

    private fun findOwnAddress(seat: Seat) {
        this.seat = seat
        val servers = seat.servers
        val problem = NativeEngine.openOnline(
            handle, !isGuest, seat.key, servers.stunHost, servers.stunPort,
            servers.relayHost, servers.relayPort, servers.relayUser, servers.relayPassword, seat.hostDescription,
        )
        if (problem == null) describe(seat) else fail(context.getString(R.string.online_no_internet))
    }

    private fun describe(seat: Seat) {
        val description = NativeEngine.onlineDescription(handle)
        if (description.isEmpty()) {
            rooms?.later(LOOK_EVERY_MS) { describe(seat) }
            return
        }
        rooms?.ask({ describe(seat, description) }) { told ->
            told.onFailure(::fail).onSuccess {
                if (isGuest) {
                    watch()
                } else {
                    sheet?.showWaiting(context.getString(R.string.online_waiting_for_friend), seat.code)
                    waitForFriend(seat)
                }
            }
        }
    }

    private fun waitForFriend(seat: Seat) {
        rooms?.ask({ friend(seat) }) { friend ->
            val description = friend.getOrElse { problem ->
                // The friend changed their mind, or nobody came for a long time.
                if ((problem as? RoomRefused)?.status == 404) {
                    return@ask invite(context.getString(R.string.online_getting_new_code))
                }
                null  // a short trouble with the internet: ask again
            }
            when {
                description == null -> rooms?.later(ASK_EVERY_MS) { waitForFriend(seat) }
                NativeEngine.connectOnline(handle, description) -> {
                    sheet?.showWaiting(context.getString(R.string.online_friend_came))
                    watch()
                }
                else -> fail(context.getString(R.string.online_no_way))
            }
        }
    }

    private fun fail(problem: Throwable) = fail(context.explain(problem))

    private fun fail(text: String) {
        stop()
        if (!isGuest) {
            sheet?.showProblem(text)
        } else {
            closeSheet()
            events.onEnded(text)
        }
    }

    // ---- connected -------------------------------------------------------------

    private fun watch() {
        val now = OnlineStatus.parse(NativeEngine.onlineStatus(handle)) ?: return
        status = now
        when (now.phase) {
            Phase.CONNECTING, Phase.STARTING -> {}
            Phase.PLAYING -> {
                if (!isPlaying) connected()
                stillFor = if (now.waiting) stillFor + 1 else 0
                showNotice(now)
            }
            Phase.ENDED -> return ended(now.end)
        }
        rooms?.later(WATCH_EVERY_MS, ::watch)
    }

    private fun connected() {
        isPlaying = true
        val done = seat
        if (!isGuest && done != null) rooms?.ask({ close(done) }) {}  // nobody needs the code any more
        closeSheet()
        events.onConnected()
    }

    private fun showNotice(now: OnlineStatus) {
        val text = when {
            now.friendPaused -> R.string.online_friend_paused
            stillFor >= STILL_LOOKS -> R.string.online_friend_slow
            else -> null
        }
        if (text != null) notice.setText(text)
        notice.visibility = if (text == null) View.GONE else View.VISIBLE
    }

    private fun ended(end: End) {
        val why = context.getString(
            when (end) {
                End.FRIEND_LEFT -> R.string.online_friend_left
                End.DIFFERENT_GAME -> R.string.online_different_game
                End.DIFFERENT_VERSION -> R.string.online_different_version
                End.FAILED -> R.string.online_failed
                End.NONE, End.CONNECTION_LOST -> if (isPlaying) R.string.online_lost else R.string.online_no_way
            },
        )
        if (!isPlaying) return fail(why)
        stop()
        events.onEnded(why)
    }

    private fun closeSheet() {
        sheet?.dismiss()
        sheet = null
    }

    private fun stop() {
        val left = seat
        // Tells a friend who is still connecting, and frees the code.
        if (left != null && !isPlaying) rooms?.ask({ close(left) }) {}
        rooms?.close()
        rooms = null
        seat = null
        status = null
        isPlaying = false
        stillFor = 0
        notice.visibility = View.GONE
        NativeEngine.stopOnline(handle)
        if (wifi.isHeld) wifi.release()
    }

    private companion object {
        const val LOOK_EVERY_MS = 100L
        const val ASK_EVERY_MS = 1500L
        const val WATCH_EVERY_MS = 250L
        const val STILL_LOOKS = 2  // a shorter wait isn't worth a notice
    }
}
