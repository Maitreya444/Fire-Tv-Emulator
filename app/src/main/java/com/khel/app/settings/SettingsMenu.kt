package com.khel.app.settings

import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import com.khel.app.R
import com.khel.app.data.Console
import com.khel.app.tools.ControllerTestActivity

/** The Settings menu of the library. [lookForGames]: the player asked to search for new games. */
class SettingsMenu(
    private val activity: Activity,
    private val settings: Settings,
    private val lookForGames: () -> Unit,
) {

    fun open() {
        val items = arrayOf(
            "Screen size, all games: ${settings.defaultScreenMode().label}",
            "Screen size per console…",
            "Sharpness: ${if (settings.crisp) "Crisp" else "Smooth"}",
            "Fit to TV: ${settings.fitPercent.toInt()}%",
            "Run-ahead: ${if (settings.runahead) "On" else "Off"}",
            "Controller test",
            "Look for new games",
        )
        dialog().setTitle("Settings").setItems(items) { _, which ->
            when (which) {
                0 -> pickMode("All games", settings.defaultScreenMode(), allowDefault = false) {
                    settings.setDefaultScreenMode(it)
                }
                1 -> pickConsole()
                2 -> settings.crisp = !settings.crisp
                3 -> settings.fitPercent = if (settings.fitPercent <= 90f) 100f else settings.fitPercent - 2f
                4 -> settings.runahead = !settings.runahead
                5 -> activity.startActivity(Intent(activity, ControllerTestActivity::class.java))
                6 -> lookForGames()
            }
            if (which in 2..4) open()  // show the new value
        }.show()
    }

    private fun pickConsole() {
        val consoles = Console.entries
        val labels = consoles.map { c ->
            "${c.label}: ${settings.consoleScreenMode(c)?.label ?: "Use default"}"
        }.toTypedArray()
        dialog().setTitle("Screen size per console").setItems(labels) { _, which ->
            val c = consoles[which]
            pickMode(c.label, settings.consoleScreenMode(c), allowDefault = true) { settings.setConsoleScreenMode(c, it) }
        }.show()
    }

    private fun pickMode(title: String, current: ScreenMode?, allowDefault: Boolean, done: (ScreenMode?) -> Unit) {
        val modes = ScreenMode.entries
        val labels = (if (allowDefault) listOf("Use default") else emptyList()) + modes.map { it.label }
        val offset = if (allowDefault) 1 else 0
        val checked = if (current == null) 0 else modes.indexOf(current) + offset
        dialog().setTitle(title).setSingleChoiceItems(labels.toTypedArray(), checked) { d, which ->
            done(if (allowDefault && which == 0) null else modes[which - offset])
            d.dismiss()
        }.show()
    }

    private fun dialog() = AlertDialog.Builder(activity, R.style.Theme_Khel_Dialog)
}
