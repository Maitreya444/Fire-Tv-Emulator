package com.khel.app.settings

import android.app.Activity
import android.content.Context
import android.content.Intent
import com.khel.app.R
import com.khel.app.data.Console
import com.khel.app.menu.Choice
import com.khel.app.menu.MenuLine
import com.khel.app.tools.ControllerTestActivity

/** What is on the Settings page of the library. */
class SettingsMenu(
    private val activity: Activity,
    private val settings: Settings,
    /** How many games there are, or null while it is looking for them. */
    private val gameCount: () -> Int?,
    private val lookForGames: () -> Unit,
) {

    fun lines(): List<MenuLine> = listOf(
        MenuLine(
            text(R.string.screen_size), R.drawable.ic_screen, text(settings.defaultScreenMode().label),
            text(R.string.screen_size_about), text(R.string.section_picture),
            choices = {
                activity.screenModeChoices(settings.defaultScreenMode()) { settings.setDefaultScreenMode(it) }
            },
        ),
        MenuLine(
            text(R.string.sharpness), R.drawable.ic_sharpness, text(if (settings.crisp) R.string.crisp else R.string.smooth),
            text(R.string.sharpness_about),
            choices = {
                listOf(
                    Choice(text(R.string.crisp), text(R.string.crisp_about), settings.crisp) { settings.crisp = true },
                    Choice(text(R.string.smooth), text(R.string.smooth_about), !settings.crisp) { settings.crisp = false },
                )
            },
        ),
        MenuLine(
            text(R.string.fit), R.drawable.ic_fit, percent(settings.fitPercent.toInt()), text(R.string.fit_about),
            choices = {
                (100 downTo 90 step 2).map { size ->
                    Choice(percent(size), isChosen = size == settings.fitPercent.toInt()) { settings.fitPercent = size.toFloat() }
                }
            },
        ),
        MenuLine(
            text(R.string.controller_test), R.drawable.ic_controller, about = text(R.string.controller_test_about),
            section = text(R.string.section_controllers),
        ) { activity.startActivity(Intent(activity, ControllerTestActivity::class.java)) },
        activity.runaheadLine(settings) { settings.runahead = it },
        MenuLine(
            text(R.string.look_for_games), R.drawable.ic_load,
            gameCount()?.let { activity.resources.getQuantityString(R.plurals.games, it, it) } ?: text(R.string.looking),
            text(R.string.look_for_games_about), text(R.string.section_games),
        ) { lookForGames() },
    ) + Console.entries.map { console ->
        val own = settings.consoleScreenMode(console)
        MenuLine(
            console.label, R.drawable.ic_screen, text((own ?: settings.defaultScreenMode(console)).label),
            activity.getString(R.string.screen_size_console_about, console.label),
            text(R.string.section_consoles).takeIf { console == Console.entries.first() },
            choices = {
                activity.screenModeChoices(own, settings.defaultScreenMode(console)) { settings.setConsoleScreenMode(console, it) }
            },
        )
    }

    private fun text(id: Int) = activity.getString(id)
    private fun percent(size: Int) = activity.getString(R.string.percent, size)
}

/** The screen sizes. [default]: the one it gets without a choice of its own, where that is possible. */
fun Context.screenModeChoices(chosen: ScreenMode?, default: ScreenMode? = null, choose: (ScreenMode?) -> Unit): List<Choice> =
    listOfNotNull(default?.let { Choice(getString(R.string.mode_default), getString(it.label), chosen == null) { choose(null) } }) +
        ScreenMode.entries.map { mode ->
            Choice(getString(mode.label), getString(mode.about), mode == chosen) { choose(mode) }
        }

/** In Settings and in the pause menu. */
fun Context.runaheadLine(settings: Settings, set: (Boolean) -> Unit): MenuLine {
    val name = { on: Boolean -> getString(if (on) R.string.on else R.string.off) }
    return MenuLine(
        getString(R.string.runahead), R.drawable.ic_fast, name(settings.runahead), getString(R.string.runahead_about),
        choices = { listOf(true, false).map { on -> Choice(name(on), isChosen = on == settings.runahead) { set(on) } } },
    )
}
