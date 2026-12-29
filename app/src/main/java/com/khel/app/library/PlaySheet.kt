package com.khel.app.library

import android.app.Dialog
import android.content.Context
import android.os.Bundle
import android.view.KeyEvent
import android.view.View
import android.widget.TextView
import com.khel.app.R
import com.khel.app.data.Game
import com.khel.app.input.ControllerMapper
import java.io.File

/** The ways to start a game: go on where you stopped, start again, or with a friend at another TV. */
enum class Start { CONTINUE, TITLE_SCREEN, ONLINE }

/** Asks how to start a game, next to a picture of where you stopped. Only offers what [ways] has. */
class PlaySheet(
    context: Context,
    private val game: Game,
    private val facts: String,
    private val screenshot: File,
    private val pictures: PictureLoader,
    private val ways: Set<Start>,
    private val play: (Start) -> Unit,
) : Dialog(context, R.style.Theme_Khel_PlaySheet) {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.play_sheet)
        findViewById<TextView>(R.id.sheetTitle).text = game.title
        findViewById<TextView>(R.id.sheetFacts).text = facts
        findViewById<View>(R.id.sheetTwoPlayers).visibility = if (game.info.players >= 2) View.VISIBLE else View.GONE
        val buttons = mapOf(
            Start.CONTINUE to R.id.sheetContinue,
            Start.TITLE_SCREEN to R.id.sheetStartOver,
            Start.ONLINE to R.id.sheetOnline,
        )
        for ((way, id) in buttons) findViewById<View>(id).run {
            visibility = if (way in ways) View.VISIBLE else View.GONE
            setOnClickListener {
                dismiss()
                play(way)
            }
        }
        if (Start.CONTINUE !in ways) findViewById<TextView>(R.id.sheetStartOver).run {
            setText(R.string.play_game)
            setCompoundDrawablesRelativeWithIntrinsicBounds(R.drawable.ic_play, 0, 0, 0)
        }
        findViewById<View>(buttons.getValue(ways.min())).requestFocus()
        val picture = screenshot.takeIf { it.exists() } ?: game.coverPath?.let(::File)
        pictures.show(findViewById(R.id.sheetPicture), picture, SCREENSHOT_WIDTH_PX)
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        if (ControllerMapper.keyCodeOf(event) == KeyEvent.KEYCODE_BUTTON_START) {
            if (event.repeatCount == 0) currentFocus?.performClick()
            return true
        }
        return super.onKeyDown(keyCode, event)
    }

    private companion object {
        const val SCREENSHOT_WIDTH_PX = 256  // most consoles' pictures are this wide, so never shrink them
    }
}
