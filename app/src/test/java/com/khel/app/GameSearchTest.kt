package com.khel.app

import com.khel.app.data.Console
import com.khel.app.data.Game
import com.khel.app.data.GameInfo
import com.khel.app.data.Genre
import com.khel.app.library.GameSearch
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class GameSearchTest {

    private fun game(title: String, console: Console, genre: Genre? = null, developer: String = "", year: Int = 0) =
        Game("/games/$title", title, console, "crc-$title", 1, null, GameInfo(genre, 1, year, developer))

    // In the order of the library: by title, without "The".
    private val games = listOf(
        game("Batman - The Video Game", Console.NES, Genre.PLATFORM, "Sunsoft", 1990),
        game("Contra III - The Alien Wars", Console.SNES, Genre.SHOOTER, "Konami", 1992),
        game("The Legend of Zelda", Console.NES, Genre.ADVENTURE, "Nintendo", 1986),
        game("Mega Man 2", Console.NES, Genre.PLATFORM, "Capcom", 1988),
        game("Pokémon Pinball", Console.GAME_BOY, Genre.PINBALL, "Jupiter", 1999),
        game("Sonic The Hedgehog", Console.MEGA_DRIVE, Genre.PLATFORM, "SEGA", 1991),
        game("Super Mario World", Console.SNES, Genre.PLATFORM, "Nintendo", 1990),
        game("Vectorman", Console.MEGA_DRIVE, Genre.PLATFORM, "BlueSky Software", 1995),
        game("Yoshi's Cookie", Console.NES, Genre.PUZZLE, "Bullet-Proof", 1992),
    )
    private val search = GameSearch(games)

    private fun find(typed: String) = search.find(typed).map { it.title }

    @Test
    fun titlesThatStartWithItComeFirst() {
        assertEquals("Mega Man 2", find("m").first())
        assertEquals(listOf("Sonic The Hedgehog", "Super Mario World"), find("s"))
        assertEquals("Super Mario World", find("mar").single())  // a later word
        assertTrue(find("man").containsAll(listOf("Mega Man 2", "Batman - The Video Game", "Vectorman")))
        assertEquals("Mega Man 2", find("man").first())  // the start of a word before the middle of one
    }

    @Test
    fun spellingDoesNotHaveToBeExact() {
        assertEquals("Mega Man 2", find("megaman").single())
        assertEquals("Pokémon Pinball", find("pokemon").single())
        assertEquals("Yoshi's Cookie", find("yoshis c").single())
        assertEquals("Contra III - The Alien Wars", find("contra 3").single())
        assertEquals("Contra III - The Alien Wars", find("contra iii").single())
        assertEquals("The Legend of Zelda", find("legend").single())
        assertEquals("The Legend of Zelda", find("the leg").first())
        assertEquals("Vectorman", find("v").first())  // V isn't 5 here
    }

    @Test
    fun alsoFindsConsolesGenresCompaniesAndYears() {
        assertEquals(listOf("Sonic The Hedgehog", "Vectorman"), find("genesis"))
        assertEquals(listOf("Contra III - The Alien Wars"), find("konami"))
        assertEquals(listOf("Super Mario World"), find("snes platform"))
        assertEquals(listOf("Contra III - The Alien Wars"), find("snes 1992"))
        assertEquals(listOf("Contra III - The Alien Wars", "Super Mario World"), find("snes"))
    }

    @Test
    fun knowsTheShortNamesPeopleUse() {
        assertEquals(listOf("Super Mario World"), find("smw"))
        val rpg = game("Shining Force", Console.MEGA_DRIVE, Genre.ROLE_PLAYING)
        assertEquals(listOf(rpg), GameSearch(games + rpg).find("rpg"))
    }

    @Test
    fun nothingTypedOrNothingFound() {
        assertEquals(emptyList<String>(), find(""))
        assertEquals(emptyList<String>(), find("  "))
        assertEquals(emptyList<String>(), find("qqq"))
        assertEquals(emptyList<String>(), GameSearch(emptyList()).suggestions("a"))
    }

    @Test
    fun suggestsWhatItCouldBecome() {
        assertEquals("Puzzle", search.suggestions("puz").single())
        assertEquals("Mega Drive", search.suggestions("m").first())
        assertEquals("Platform", search.suggestions("").first())
        assertEquals(listOf("Pinball", "Platform"), search.suggestions("p").take(2).sorted())
        // What is already typed in full is no suggestion.
        assertEquals(emptyList<String>(), search.suggestions("Puzzle"))
        // Choosing a suggestion finds something.
        for (letter in 'a'..'z') for (s in search.suggestions("$letter")) assertTrue(s, find(s).isNotEmpty())
    }

    @Test
    fun suggestsCompaniesWithAFewGames() {
        val made = listOf("Nintendo EAD", "Nintendo R&D1 / Intelligent Systems", "Nintendo R&D?")
            .mapIndexed { i, by -> game("Game $i", Console.NES, developer = by) }
        assertEquals(listOf("Nintendo"), GameSearch(made).suggestions("n").filter { it != "NES" })
        assertEquals(emptyList<String>(), GameSearch(made).suggestions("int"))

        val silicon = GameSearch((1..3).map { game("Game $it", Console.NES, developer = "Silicon & Synapse") })
        assertEquals(emptyList<String>(), silicon.suggestions("a"))
        assertEquals("Silicon & Synapse", silicon.suggestions("syn").single())
        assertEquals(3, silicon.find("Silicon & Synapse").size)
    }

    @Test
    fun likesTheGenresYouPlay() {
        val liked = search.youMayLike(mapOf("crc-Mega Man 2" to 1L), seed = 7)
        assertEquals(games.size - 1, liked.size)
        assertEquals(setOf(Genre.PLATFORM), liked.take(4).map { it.info.genre }.toSet())
        assertEquals(games.size, search.youMayLike(games.associate { it.crc to 1L }, seed = 7).size)  // all played
    }
}
