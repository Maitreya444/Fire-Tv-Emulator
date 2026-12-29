package com.khel.app

import com.khel.app.data.Console
import com.khel.app.data.Game
import com.khel.app.data.GameInfo
import com.khel.app.data.Genre
import com.khel.app.library.Library
import com.khel.app.library.Page
import org.junit.Assert.assertEquals
import org.junit.Test

class LibraryTest {

    private fun game(title: String, console: Console, genre: Genre?, players: Int = 1) =
        Game("/games/$title", title, console, "crc-$title", 1, null, GameInfo(genre, players))

    private val racer = game("Racer", Console.SNES, Genre.RACING, players = 2)
    private val knight = game("Knight", Console.NES, Genre.PLATFORM)
    private val moon = game("Moon", Console.NES, null)
    private val games = listOf(knight, moon, racer)

    private fun titles(library: Library, page: Page) =
        library.shelves(page).associate { s -> s.title to s.games.map { it.title } }

    @Test
    fun oneTabForEachConsoleWithGames() {
        assertEquals(listOf("Search", "Home", "My Games", "NES", "SNES", "Genres", "Settings"), Library(games, emptyMap()).pages.map { it.label })
        assertEquals(listOf(Page.Home, Page.Settings), Library(emptyList(), emptyMap()).pages)
    }

    @Test
    fun playingWithAFriendNeedsAServer() {
        val pages = Library(games, emptyMap(), online = true).pages
        assertEquals(listOf(Page.Search, Page.Online, Page.Home), pages.take(3))
        assertEquals(listOf(Page.Home, Page.Settings), Library(emptyList(), emptyMap(), online = true).pages)
    }

    @Test
    fun theStoreIsThereEvenWithoutGames() {
        val pages = Library(games, emptyMap(), store = true).pages
        assertEquals(listOf(Page.Search, Page.Home, Page.Store, Page.MyGames), pages.take(4))
        assertEquals(listOf(Page.Home, Page.Store, Page.Settings), Library(emptyList(), emptyMap(), store = true).pages)
    }

    @Test
    fun likesTheGenresYouPlay() {
        val another = game("Jumper", Console.SNES, Genre.PLATFORM)
        val all = games + another
        assertEquals(listOf(another), Library(all, mapOf(knight.crc to 1L)).youMayLike(seed = 7).take(1))
        assertEquals(all.toSet() - knight, Library(all, mapOf(knight.crc to 1L)).youMayLike(seed = 7).toSet())
        assertEquals(all.size, Library(all, all.associate { it.crc to 1L }).youMayLike(seed = 7).size)  // all played
    }

    @Test
    fun homeShowsConsolesThenGenres() = assertEquals(
        mapOf(
            "NES" to listOf("Knight", "Moon"),
            "SNES" to listOf("Racer"),
            "Games for two" to listOf("Racer"),
            "Platform" to listOf("Knight"),
            "Racing" to listOf("Racer"),
        ).toList(),
        titles(Library(games, emptyMap()), Page.Home).toList(),
    )

    @Test
    fun lastPlayedComesFirst() {
        val library = Library(games, mapOf(knight.crc to 100L, racer.crc to 200L, "deleted game" to 300L))
        assertEquals(listOf("Racer", "Knight"), titles(library, Page.Home)["Continue playing"])
        assertEquals(listOf("Knight"), titles(library, Page.OneConsole(Console.NES))["Continue playing"])
    }

    @Test
    fun aConsolePageOnlyHasItsOwnGames() = assertEquals(
        mapOf("All NES games" to listOf("Knight", "Moon"), "Platform" to listOf("Knight")),
        titles(Library(games, emptyMap()), Page.OneConsole(Console.NES)),
    )

    @Test
    fun gamesWithoutAGenreAreNotLost() =
        assertEquals(listOf("Moon"), titles(Library(games, emptyMap()), Page.Genres)["More games"])
}
