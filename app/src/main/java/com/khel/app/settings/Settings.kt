package com.khel.app.settings

import android.content.Context
import com.khel.app.R
import com.khel.app.data.Console

/** Matches khel::ScreenMode in engine/include/khel/viewport.h. */
enum class ScreenMode(val id: Int, val label: Int, val about: Int) {
    ORIGINAL(0, R.string.mode_original, R.string.mode_original_about),
    STRETCH(1, R.string.mode_stretch, R.string.mode_stretch_about),
    WIDE(2, R.string.mode_wide, R.string.mode_wide_about),
    ZOOM(3, R.string.mode_zoom, R.string.mode_zoom_about);

    companion object {
        fun fromId(id: Int): ScreenMode? = entries.firstOrNull { it.id == id }
    }
}

/**
 * App settings. Screen size is chosen at three levels and the most specific
 * one wins: game -> console -> all games.
 */
class Settings(context: Context) {
    private val prefs = context.getSharedPreferences("settings", Context.MODE_PRIVATE)

    fun screenMode(console: Console, crc: String): ScreenMode =
        gameScreenMode(crc) ?: usualScreenMode(console)

    /** For the games of this console that have no choice of their own. */
    fun usualScreenMode(console: Console): ScreenMode = consoleScreenMode(console) ?: defaultScreenMode(console)

    fun defaultScreenMode(console: Console? = null): ScreenMode {
        val stored = ScreenMode.fromId(prefs.getInt("screen.default", -1))
        if (stored != null) return stored
        // Built-in choice: Stretch, but the handhelds' nearly square screens look better Wide.
        return when (console) {
            Console.GAME_BOY, Console.GAME_GEAR -> ScreenMode.WIDE
            else -> ScreenMode.STRETCH
        }
    }

    fun consoleScreenMode(console: Console): ScreenMode? =
        ScreenMode.fromId(prefs.getInt("screen.console.${console.key}", -1))

    fun gameScreenMode(crc: String): ScreenMode? = ScreenMode.fromId(prefs.getInt("screen.game.$crc", -1))

    /** Pass null to go back to "Use default". */
    fun setDefaultScreenMode(mode: ScreenMode?) = putMode("screen.default", mode)
    fun setConsoleScreenMode(console: Console, mode: ScreenMode?) = putMode("screen.console.${console.key}", mode)
    fun setGameScreenMode(crc: String, mode: ScreenMode?) = putMode("screen.game.$crc", mode)

    var crisp: Boolean
        get() = prefs.getBoolean("screen.crisp", true)
        set(v) = prefs.edit().putBoolean("screen.crisp", v).apply()

    /** 90..100: shrinks the picture for TVs that cut off the edges. */
    var fitPercent: Float
        get() = prefs.getFloat("screen.fit", 100f)
        set(v) = prefs.edit().putFloat("screen.fit", v.coerceIn(90f, 100f)).apply()

    var zoomShift: Float
        get() = prefs.getFloat("screen.zoomShift", 0f)
        set(v) = prefs.edit().putFloat("screen.zoomShift", v.coerceIn(-1f, 1f)).apply()

    /**
     * Off by default: on an HD Fire TV Stick the extra work on each button press makes
     * that picture miss its refresh, which costs the frame that run-ahead gains.
     */
    var runahead: Boolean
        get() = prefs.getBoolean("runahead", false)
        set(v) = prefs.edit().putBoolean("runahead", v).apply()

    private fun putMode(key: String, mode: ScreenMode?) {
        val e = prefs.edit()
        if (mode == null) e.remove(key) else e.putInt(key, mode.id)
        e.apply()
    }
}
