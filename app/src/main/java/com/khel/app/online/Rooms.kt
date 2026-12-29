package com.khel.app.online

import android.content.Context
import android.os.Handler
import android.os.Looper
import com.khel.app.BuildConfig
import com.khel.app.R
import com.khel.app.data.Console
import com.khel.app.data.Game
import java.util.concurrent.Executors

/**
 * Asks the [RoomServer] in the background, one question after the other, and answers on the UI
 * thread. After [close] no answer comes any more, but questions already asked still reach the server.
 */
class Rooms(private val server: RoomServer = RoomServer(BuildConfig.ROOM_SERVER)) {

    private val worker = Executors.newSingleThreadExecutor()
    private val ui = Handler(Looper.getMainLooper())
    private var closed = false

    fun <T> ask(question: RoomServer.() -> T, answer: (Result<T>) -> Unit) {
        if (closed) return
        worker.execute {
            val result = runCatching { server.question() }
            ui.post { if (!closed) answer(result) }
        }
    }

    fun later(milliseconds: Long, action: () -> Unit) {
        ui.postDelayed({ if (!closed) action() }, milliseconds)
    }

    fun close() {
        closed = true
        worker.shutdown()
    }

    companion object {
        /** Whoever builds the app puts in the address of their server; see the README. */
        val exist: Boolean get() = BuildConfig.ROOM_SERVER.isNotEmpty()

        /** Only tried with NES games so far. For some games it isn't known how many can play. */
        fun canPlay(game: Game): Boolean = exist && game.console == Console.NES && game.info.players != 1
    }
}

/** What went wrong with a room, for the player. */
fun Context.explain(problem: Throwable): String = getString(
    when ((problem as? RoomRefused)?.status) {
        null -> R.string.online_no_internet
        404 -> R.string.online_no_such_code
        409 -> R.string.online_code_used
        429 -> R.string.online_too_many_tries
        else -> R.string.online_server_problem
    },
)
