package com.khel.app

import com.khel.app.data.Console
import com.khel.app.data.GameInfo
import com.khel.app.data.GameInfoTable
import com.khel.app.data.GameInfoTable.Companion.titleKey
import com.khel.app.data.Genre
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class GameInfoTest {

    /** The real file, so these tests also notice if the script that makes it changes. */
    private val table = GameInfoTable(File("src/main/assets/game-info.tsv").reader())

    @Test
    fun differentSpellingsHaveOneKey() {
        val key = "legendofzeldaalinktothepast"
        assertEquals(key, titleKey("The Legend of Zelda - A Link to the Past"))
        assertEquals(key, titleKey("Legend of Zelda, The - A Link to the Past (USA) [!]"))
        assertEquals("chipndalerescuerangers", titleKey("Chip 'n Dale - Rescue Rangers"))
        assertEquals("pokemonpinball", titleKey("Pokémon Pinball"))
        assertEquals("dungeonsanddragons", titleKey("Dungeons & Dragons"))
        assertEquals("anotherworld", titleKey("Another World"))  // no article, though it starts like one
    }

    @Test
    fun findsGamesOfEveryConsole() {
        assertEquals(GameInfo(Genre.SHOOTER, 2, 1988, "Konami"), table.find(Console.NES, "Contra"))
        assertEquals(Genre.RACING, table.find(Console.SNES, "Super Mario Kart").genre)
        assertEquals(Genre.PUZZLE, table.find(Console.GAME_BOY, "Tetris DX").genre)
        assertEquals(Genre.BEAT_EM_UP, table.find(Console.MEGA_DRIVE, "Streets of Rage 2").genre)
        assertEquals(Genre.PLATFORM, table.find(Console.MASTER_SYSTEM, "Sonic Chaos").genre)
        assertEquals(Genre.PLATFORM, table.find(Console.GAME_GEAR, "Sonic Chaos").genre)
    }

    @Test
    fun findsAGameByEitherOfItsNames() {
        val info = table.find(Console.MEGA_DRIVE, "Nobody Knows This ~ Sonic 3D Blast")
        assertEquals(Genre.PLATFORM, info.genre)
    }

    @Test
    fun unknownGamesHaveNoInfo() = assertEquals(GameInfo(), table.find(Console.NES, "Moon Courier"))

    @Test
    fun theFileOnlyUsesGenresTheAppKnows() {
        val used = File("src/main/assets/game-info.tsv").readLines().filter { !it.startsWith("#") }
            .map { it.split('\t')[2] }.filter { it.isNotEmpty() }.toSet()
        assertTrue("${used - Genre.entries.map { it.key }.toSet()}", used.all { Genre.fromKey(it) != null })
    }
}
