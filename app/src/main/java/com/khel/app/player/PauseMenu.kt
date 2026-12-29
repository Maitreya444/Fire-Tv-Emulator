package com.khel.app.player

import android.content.Context
import android.os.Bundle
import android.widget.TextView
import com.khel.app.R
import com.khel.app.library.PictureLoader
import com.khel.app.menu.MenuLine
import com.khel.app.menu.MenuView
import com.khel.app.menu.Sheet

/** Over the game while it stands still. What is in it comes from GameActivity. */
class PauseMenu(
    context: Context,
    private val title: String,
    private val facts: () -> String,
    private val lines: () -> List<MenuLine>,
) : Sheet(context, R.style.Theme_Khel_PauseMenu) {

    private val pictures = PictureLoader()
    private lateinit var menu: MenuView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.pause_menu)
        findViewById<TextView>(R.id.pauseTitle).text = title
        menu = findViewById(R.id.pauseMenu)
        menu.setUp(pictures, lines)
        refresh()
        menu.focusLines()
    }

    /** Something changed that the player didn't choose here. */
    fun refresh() {
        findViewById<TextView>(R.id.pauseFacts).text = facts()
        menu.refresh()
    }

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        if (!menu.goBack()) @Suppress("DEPRECATION") super.onBackPressed()
    }

    override fun onStop() {
        pictures.close()
        super.onStop()
    }
}
