package com.khel.app.library

import com.khel.app.data.Console
import com.khel.app.data.Game
import com.khel.app.data.Genre

/** One row of the library: a heading and its games, side by side. */
data class Shelf(val title: String, val games: List<Game>)

/** A tab in the bar at the top. */
sealed interface Page {
    val label: String

    /** Has no shelves, but a screen of its own: [SearchScreen]. */
    data object Search : Page {
        override val label = "Search"
    }

    /** Has a screen of its own too: [com.khel.app.online.OnlineScreen]. */
    data object Online : Page {
        override val label = "Play with a friend"
    }

    data object Home : Page {
        override val label = "Home"
    }

    data class OneConsole(val console: Console) : Page {
        override val label get() = console.label
    }

    data object Genres : Page {
        override val label = "Genres"
    }

    /** Has a screen of its own too: [com.khel.app.settings.SettingsMenu]. */
    data object Settings : Page {
        override val label = "Settings"
    }
}

/**
 * Sorts the games into pages and shelves. Empty shelves, and pages of consoles
 * without games, are left out.
 *
 * [lastPlayed]: when each game was last played, by [Game.crc]; games never played aren't in it.
 * [online]: there is a server to play with a friend.
 */
class Library(
    private val games: List<Game>,
    private val lastPlayed: Map<String, Long>,
    private val online: Boolean = false,
) {

    private val consoles = Console.entries.filter { c -> games.any { it.console == c } }

    val pages: List<Page> =
        if (games.isEmpty()) listOf(Page.Home, Page.Settings)
        else listOfNotNull(Page.Search, Page.Online.takeIf { online }, Page.Home) + consoles.map(Page::OneConsole) +
            Page.Genres + Page.Settings

    fun shelves(page: Page): List<Shelf> = when (page) {
        Page.Search, Page.Online, Page.Settings -> emptyList()
        Page.Home -> listOf(continuePlaying(games)) + consoles.map { c -> Shelf(c.label, on(c)) } +
            forTwo(games) + byGenre(games)
        is Page.OneConsole -> on(page.console).let { its ->
            listOf(continuePlaying(its), Shelf("All ${page.label} games", its), forTwo(its)) + byGenre(its)
        }
        Page.Genres -> byGenre(games) + Shelf("More games", games.filter { it.info.genre == null })
    }.filter { it.games.isNotEmpty() }

    private fun on(console: Console) = games.filter { it.console == console }

    private fun continuePlaying(from: List<Game>) = Shelf(
        "Continue playing",
        from.filter { it.crc in lastPlayed }.sortedByDescending { lastPlayed[it.crc] }.take(MOST_RECENT),
    )

    private fun forTwo(from: List<Game>) = Shelf("Games for two", from.filter { it.info.players >= 2 })

    private fun byGenre(from: List<Game>) = Genre.entries.map { g -> Shelf(g.label, from.filter { it.info.genre == g }) }

    private companion object {
        const val MOST_RECENT = 20
    }
}
