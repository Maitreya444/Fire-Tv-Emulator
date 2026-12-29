package com.khel.app

import com.khel.app.data.Console
import com.khel.app.data.Game
import com.khel.app.data.GameInfoTable
import com.khel.app.data.Genre
import com.khel.app.store.GamesHere
import com.khel.app.store.StoreGame
import com.khel.app.store.StoreList
import com.khel.app.store.TitlePictures
import com.khel.app.store.storeShelves
import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Test
import java.io.File

class StoreTest {

    private val known = GameInfoTable(
        "nes\tknight\tplatform\t1\t1988\tPals\nnes\tmoon\tshooter\t2\t1990\tPals\nsnes\tmoon\tshooter\t2\t1994\tPals\n".reader(),
    )
    private val titles = TitlePictures("# a list\nnes\tknight\tKnight & Co (USA)\ngb\tpocket\tPocket (World)\n".reader())
    private val list = StoreList(known, titles, File("/pictures")) { it.substringBeforeLast('.').substringBefore(" (") }

    private fun entry(name: String, vararg folders: String, size: Long = 1000, id: String = "id-1", picture: String? = null) =
        JSONObject().put("id", id).put("name", name).put("folders", JSONArray(folders)).put("size", size)
            .put("added", 1L).put("picture", picture)

    private fun read(vararg entries: JSONObject) =
        list.read(JSONObject().put("games", JSONArray(entries)).toString())

    private fun consoleOf(name: String, vararg folders: String) = read(entry(name, *folders)).single().console

    @Test
    fun aGameWithEverythingThatIsKnownAboutIt() {
        val game = read(entry("Knight (USA).zip", "Games", "NES", picture = "id-2")).single()
        assertEquals("Knight", game.title)
        assertEquals("Knight (USA).zip", game.fileName)
        assertEquals(Genre.PLATFORM, game.info.genre)
        assertEquals(File("/pictures/id-1.png"), game.picture)
        assertEquals("id-2", game.pictureId)
        assertEquals(
            listOf(
                "https://thumbnails.libretro.com/Nintendo%20-%20Nintendo%20Entertainment%20System/Named_Titles/" +
                    "Knight%20%26%20Co%20%28USA%29.png",
                "https://raw.githubusercontent.com/libretro-thumbnails/Nintendo_-_Nintendo_Entertainment_System/" +
                    "master/Named_Titles/Knight%20%26%20Co%20%28USA%29.png",
            ),
            game.pictureUrls,
        )
    }

    @Test
    fun theFileOrItsFolderTellsTheConsole() {
        assertEquals(Console.SNES, consoleOf("Moon.sfc", "nes"))
        assertEquals(Console.MEGA_DRIVE, consoleOf("Moon.zip", "Sega Mega Drive - Genesis", "A-M"))
        assertEquals(Console.GAME_BOY, consoleOf("Moon.zip", "Nintendo Game Boy Color Roms"))
        assertEquals(Console.SNES, consoleOf("Moon.zip", "nes", "snes"))  // the innermost one
        assertEquals(Console.MEGA_DRIVE, consoleOf("Moon.bin", "genesis"))
    }

    @Test
    fun otherwiseTheTitleTellsIfOnlyOneConsoleHasIt() {
        assertEquals(Console.NES, consoleOf("Knight.zip"))
        assertNull(consoleOf("Moon.zip"))
        assertNull(consoleOf("Never heard of it.zip", "my stuff"))
    }

    @Test
    fun leavesOutWhatKhelCannotPlay() {
        assertEquals(emptyList<StoreGame>(), read(
            entry("Moon.zip", "n64"), entry("Moon.zip", "arcade"), entry("scph1001.bin", "bios"),
            entry("Moon.zip", "Sony PlayStation".removePrefix("Sony ")), entry("Moon.zip", "nes", size = 400_000_000),
        ))
    }

    @Test
    fun namesCanNotLeaveTheirFolder() {
        assertEquals(".._.._saves_x.nes", read(entry("../../saves/x.nes")).single().fileName)
        assertEquals("Who_ (USA).nes", read(entry("Who? (USA).nes")).single().fileName)
        assertEquals(emptyList<StoreGame>(), read(entry("x.nes", id = "../x")))
        assertNull(read(entry("x.nes", picture = "../x")).single().pictureId)
    }

    @Test
    fun sortedLikeTheLibrary() = assertEquals(
        listOf("alpha", "The Beta", "Gamma"),
        read(entry("Gamma.nes"), entry("The Beta.nes"), entry("alpha.nes")).map { it.title },
    )

    @Test
    fun anythingElseIsNoList() {
        assertThrows(JSONException::class.java) { list.read("<html>") }
        assertThrows(JSONException::class.java) { list.read("{}") }
    }

    // ---- which games are here already --------------------------------------------

    private fun here(path: String, console: Console, crc: String) = Game(path, "x", console, crc, 1, null)

    @Test
    fun findsGamesThatAreOnThisTv() {
        val copied = here("/sdcard/Khel/Games/nes/KNIGHT (USA).nes", Console.NES, "1")
        val renamed = here("/games/something else.sfc", Console.SNES, "2")
        val games = GamesHere(listOf(copied, renamed)) { if (it.id == "id-2") "2" else null }
        assertEquals(copied, games.find(read(entry("Knight (USA).zip", "nes")).single()))
        assertEquals(renamed, games.find(read(entry("Moon.sfc", id = "id-2")).single()))
        assertNull(games.find(read(entry("Knight (USA).zip", "snes")).single()))
        assertNull(games.find(read(entry("Knight (Europe).zip", "nes")).single()))
        // Downloaded once, but deleted since.
        assertNull(GamesHere(emptyList()) { "2" }.find(read(entry("Moon.sfc", id = "id-2")).single()))
    }

    // ---- shelves -----------------------------------------------------------------

    @Test
    fun shelvesLikeInTheLibrary() {
        val games = read(entry("Knight.nes"), entry("Moon.sfc"), entry("What.zip"))
        fun shelves(of: List<StoreGame>) = storeShelves(of, "New", "Other").map { s -> s.title to s.games.map { it.title } }
        val usual = listOf(
            "NES" to listOf("Knight"), "SNES" to listOf("Moon"), "Games for two" to listOf("Moon"),
            "Platform" to listOf("Knight"), "Shooter" to listOf("Moon"), "Other" to listOf("What"),
        )
        assertEquals(usual, shelves(games))
        val later = games.map { if (it.title == "Moon") it.copy(added = 1_000_000_000) else it }
        assertEquals(listOf("New" to listOf("Moon", "Knight")) + usual, shelves(later))
    }
}
