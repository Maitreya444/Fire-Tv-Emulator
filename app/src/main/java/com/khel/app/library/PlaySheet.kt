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

/** Asks whether to continue a game that was played before, next to a picture of where you stopped. */
class PlaySheet(
    context: Context,
    private val game: Game,
    private val facts: String,
    private val screenshot: File,
    private val pictures: PictureLoader,
    private val play: (resume: Boolean) -> Unit,
) : Dialog(context, R.style.Theme_Khel_PlaySheet) {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.play_sheet)
        findViewById<TextView>(R.id.sheetTitle).text = game.title
        findViewById<TextView>(R.id.sheetFacts).text = facts
        findViewById<View>(R.id.sheetTwoPlayers).visibility = if (game.info.players >= 2) View.VISIBLE else View.GONE
        findViewById<View>(R.id.sheetContinue).run {
            setOnClickListener { choose(resume = true) }
            requestFocus()
        }
        findViewById<View>(R.id.sheetStartOver).setOnClickListener { choose(resume = false) }
        val picture = screenshot.takeIf { it.exists() } ?: game.coverPath?.let(::File)
        pictures.show(findViewById(R.id.sheetPicture), picture, SCREENSHOT_WIDTH_PX)
    }

    private fun choose(resume: Boolean) {
        dismiss()
        play(resume)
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
