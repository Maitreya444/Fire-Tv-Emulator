package com.khel.app.library

import com.khel.app.data.Card
import com.khel.app.data.Console
import com.khel.app.data.Game
import com.khel.app.data.Genre
import kotlin.random.Random

/** One row of the library: a heading and its games, side by side. */
data class Shelf<out T : Card>(val title: String, val games: List<T>)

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

    /** Looks like the pages with shelves, but [com.khel.app.store.StorePage] fills it. */
    data object Store : Page {
        override val label = "Store"
    }

    /** Has a screen of its own too: [MyGamesScreen]. */
    data object MyGames : Page {
        override val label = "My Games"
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
 * [online]: there is a server to play with a friend. [store]: there is a store.
 */
class Library(
    private val games: List<Game>,
    private val lastPlayed: Map<String, Long>,
    private val online: Boolean = false,
    private val store: Boolean = false,
) {

    private val consoles = Console.entries.filter { c -> games.any { it.console == c } }

    val pages: List<Page> =
        if (games.isEmpty()) listOfNotNull(Page.Home, Page.Store.takeIf { store }, Page.Settings)
        else listOfNotNull(
            Page.Search, Page.Online.takeIf { online }, Page.Home, Page.Store.takeIf { store }, Page.MyGames,
        ) + consoles.map(Page::OneConsole) + Page.Genres + Page.Settings

    fun shelves(page: Page): List<Shelf<Game>> = when (page) {
        Page.Search, Page.Online, Page.Store, Page.MyGames, Page.Settings -> emptyList()
        Page.Home -> listOf(continuePlaying(games)) + consoles.map { c -> Shelf(c.label, on(c)) } +
            forTwo(games) + byGenre(games)
        is Page.OneConsole -> on(page.console).let { its ->
            listOf(continuePlaying(its), Shelf("All ${page.label} games", its), forTwo(its)) + byGenre(its)
        }
        Page.Genres -> byGenre(games) + Shelf("More games", games.filter { it.info.genre == null })
    }.filter { it.games.isNotEmpty() }

    /** Games not played yet, those of a genre played before first. [seed] mixes them. */
    fun youMayLike(seed: Long): List<Game> {
        val genres = games.filter { it.crc in lastPlayed }.mapNotNull { it.info.genre }.toSet()
        return games.filter { it.crc !in lastPlayed }.ifEmpty { games }
            .shuffled(Random(seed)).sortedByDescending { it.info.genre in genres }.take(MOST_LIKED)
    }

    private fun on(console: Console) = games.filter { it.console == console }

    private fun continuePlaying(from: List<Game>) = Shelf(
        "Continue playing",
        from.filter { it.crc in lastPlayed }.sortedByDescending { lastPlayed[it.crc] }.take(MOST_RECENT),
    )

    companion object {
        private const val MOST_RECENT = 20
        private const val MOST_LIKED = 20

        // The store has these shelves too.
        fun <T : Card> forTwo(from: List<T>) = Shelf("Games for two", from.filter { it.info.players >= 2 })

        fun <T : Card> byGenre(from: List<T>) =
            Genre.entries.map { g -> Shelf(g.label, from.filter { it.info.genre == g }) }
    }
}
