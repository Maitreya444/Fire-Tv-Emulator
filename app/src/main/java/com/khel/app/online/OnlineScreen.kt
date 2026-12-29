package com.khel.app.online

import android.content.Context
import android.util.AttributeSet
import android.view.KeyEvent
import android.view.LayoutInflater
import android.view.View
import android.widget.LinearLayout
import android.widget.TextView
import com.khel.app.R
import com.khel.app.data.Game
import com.khel.app.library.KeyPad

/** The page where you type the code of a friend who is waiting. The fourth letter joins them. */
class OnlineScreen(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs) {

    private var games: List<Game> = emptyList()
    private var start: (Game, Seat) -> Unit = { _, _ -> }
    private var code = ""
    private var rooms: Rooms? = null  // while it looks for a room

    private val keys: KeyPad
    private val boxes: LinearLayout
    private val state: TextView

    init {
        orientation = HORIZONTAL
        LayoutInflater.from(context).inflate(R.layout.online_screen, this)
        keys = findViewById(R.id.codeKeys)
        boxes = findViewById(R.id.codeBoxes)
        state = findViewById(R.id.codeState)
        keys.setUp(listOf(R.string.key_delete to ::delete, R.string.key_clear to ::clear), LETTERS, ::add)
        clear()
    }

    /** Once, before it is shown. [start] is called with a game both players have. */
    fun setUp(start: (Game, Seat) -> Unit) {
        this.start = start
    }

    /** Starts again with nothing typed. */
    fun open(games: List<Game>) {
        this.games = games
        keys.startAgain()
        clear()
    }

    /** There are other games on this TV now. What you typed stays. */
    fun update(games: List<Game>) {
        this.games = games
    }

    /** The player went somewhere else: no game should start any more. */
    fun close() {
        rooms?.close()
        rooms = null
    }

    fun focusKeys(): Boolean = keys.lastKey.requestFocus()

    // ---- typing ----------------------------------------------------------------

    /** On a controller X deletes, and a real keyboard just types. */
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (event.action != KeyEvent.ACTION_DOWN) return super.dispatchKeyEvent(event)
        val letter = event.unicodeChar.toChar().uppercaseChar()
        when {
            event.keyCode == KeyEvent.KEYCODE_BUTTON_X || event.keyCode == KeyEvent.KEYCODE_DEL -> delete()
            letter in LETTERS -> add(letter)
            else -> return super.dispatchKeyEvent(event)
        }
        return true
    }

    private fun add(letter: Char) {
        if (rooms != null) return  // busy with the last one
        type(if (code.length == CODE_LENGTH) letter.toString() else code + letter)
        if (code.length == CODE_LENGTH) join()
    }

    private fun delete() {
        close()
        type(code.dropLast(1))
    }

    private fun clear() {
        close()
        type("")
    }

    private fun type(text: String) {
        code = text
        state.text = ""
        for (i in 0 until CODE_LENGTH) (boxes.getChildAt(i) as TextView).run {
            this.text = code.getOrNull(i)?.toString()
            isSelected = i == code.length
        }
    }

    // ---- joining ---------------------------------------------------------------

    private fun join() {
        val typed = code
        val mine = games
        state.setText(R.string.online_looking)
        val attempt = Rooms()
        rooms = attempt
        attempt.ask({
            val wanted = look(typed)
            // Before joining: a room that someone joined is closed to everyone else.
            val game = mine.firstOrNull { it.crc.equals(wanted.crc, ignoreCase = true) } ?: throw NotHere(wanted)
            game to join(typed)
        }) { found ->
            close()
            found.onFailure { problem ->
                state.text = if (problem is NotHere) missing(problem.wanted) else context.explain(problem)
            }
            found.onSuccess { (game, seat) ->
                clear()  // for when you come back
                start(game, seat)
            }
        }
    }

    private class NotHere(val wanted: RoomGame) : Exception()

    private fun missing(wanted: RoomGame): String {
        val another = games.any { it.title == wanted.title && it.console.key == wanted.console }
        return context.getString(if (another) R.string.online_other_file else R.string.online_not_here, wanted.title)
    }

    private companion object {
        /** All of them, also the few the server never puts into a code: a keypad with gaps looks broken. */
        const val LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ1234567890"
        const val CODE_LENGTH = 4
    }
}
