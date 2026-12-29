package com.khel.app.library

import android.content.Context
import android.view.View
import android.view.ViewGroup
import android.widget.ProgressBar
import android.widget.TextView
import com.khel.app.R
import com.khel.app.data.Card
import com.khel.app.menu.Sheet
import java.io.File

/** A game in large, and what you can do with it. */
class GameSheet(context: Context, game: Card, facts: String, pictures: PictureLoader, picture: File? = game.picture) :
    Sheet(context) {

    class Button(val label: Int, val icon: Int, val press: () -> Unit)

    private var shown: List<Int> = emptyList()

    init {
        setContentView(R.layout.game_sheet)
        findViewById<TextView>(R.id.sheetTitle).text = game.title
        findViewById<TextView>(R.id.sheetFacts).text = facts
        pictures.show(findViewById(R.id.sheetPicture), picture, SCREENSHOT_WIDTH_PX)
    }

    /**
     * The first of [buttons] gets the focus, unless they are the same as before. [note] is a line
     * above them or, if [noteIsLast], below. [percent]: how full the bar is; null means no bar.
     */
    fun show(buttons: List<Button>, note: String? = null, noteIsLast: Boolean = false, percent: Int? = null) {
        showText(R.id.sheetNote, note.takeUnless { noteIsLast })
        showText(R.id.sheetHint, note.takeIf { noteIsLast })
        findViewById<ProgressBar>(R.id.sheetProgress).run {
            visibility = if (percent == null) View.GONE else View.VISIBLE
            progress = percent ?: 0
        }
        val list = findViewById<ViewGroup>(R.id.sheetButtons)
        if (buttons.map { it.label } != shown) {
            shown = buttons.map { it.label }
            list.removeAllViews()
            for (button in buttons) {
                val view = layoutInflater.inflate(R.layout.sheet_button, list, false) as TextView
                view.setText(button.label)
                view.setCompoundDrawablesRelativeWithIntrinsicBounds(button.icon, 0, 0, 0)
                list.addView(view)
            }
            list.getChildAt(0)?.requestFocus()
        }
        for ((i, button) in buttons.withIndex()) list.getChildAt(i).setOnClickListener { button.press() }
    }

    private fun showText(id: Int, text: String?) = findViewById<TextView>(id).run {
        this.text = text
        visibility = if (text == null) View.GONE else View.VISIBLE
    }

    private companion object {
        const val SCREENSHOT_WIDTH_PX = 256  // most consoles' pictures are this wide, so never shrink them
    }
}
