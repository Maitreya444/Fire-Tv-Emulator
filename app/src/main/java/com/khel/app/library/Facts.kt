package com.khel.app.library

import android.content.Context
import android.text.format.Formatter
import com.khel.app.data.Card

/** The line about a game below its title: "NES  ·  1988  ·  Shooter  ·  1–2 players  ·  Konami". */
fun factsOf(game: Card): String {
    val info = game.info
    val players = when (info.players) {
        0 -> null
        1 -> "1 player"
        else -> "1–${info.players} players"
    }
    val year = info.year.takeIf { it > 0 }?.toString()
    return together(game.console?.label, year, info.genre?.label, players, info.developer.ifEmpty { null })
}

fun together(vararg facts: String?): String = facts.filterNotNull().filter { it.isNotEmpty() }.joinToString("  ·  ")

/** "128 kB", "4.2 MB". */
fun Context.sizeText(bytes: Long): String = Formatter.formatShortFileSize(this, bytes)
