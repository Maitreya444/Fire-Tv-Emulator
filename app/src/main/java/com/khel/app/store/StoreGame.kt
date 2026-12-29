package com.khel.app.store

import com.khel.app.data.Card
import com.khel.app.data.Console
import com.khel.app.data.GameInfo
import com.khel.app.data.GameInfoTable
import org.json.JSONObject
import java.io.File

/** A game in the store. */
data class StoreGame(
    val id: String,
    /** The name its file gets on this TV. */
    val fileName: String,
    override val title: String,
    override val console: Console?,
    override val info: GameInfo,
    val size: Long,
    /** When it was put into the store. */
    val added: Long,
    override val picture: File?,
    /** Its title screen, on the internet: the addresses to try. */
    val pictureUrls: List<String>,
    /** The picture that came with it in the store. */
    val pictureId: String?,
) : Card

/**
 * Reads the store's list, and leaves out what Khel can't play.
 *
 * [titleOf] makes a title from a file's name. Pictures will be in [pictureDir].
 */
class StoreList(
    private val known: GameInfoTable,
    private val pictures: TitlePictures,
    private val pictureDir: File,
    private val titleOf: (String) -> String,
) {

    /** By title. Throws a JSONException if [json] isn't a list. */
    fun read(json: String): List<StoreGame> {
        val games = JSONObject(json).getJSONArray("games")
        return (0 until games.length()).mapNotNull { read(games.getJSONObject(it)) }
            .sortedWith(compareBy({ sortKey(it.title) }, { it.fileName }))
    }

    private fun read(game: JSONObject): StoreGame? {
        val id = game.getString("id").takeIf(ID::matches) ?: return null
        val name = game.getString("name").replace(NOT_IN_FILE_NAME, "_")
        val folders = game.getJSONArray("folders").let { all -> (0 until all.length()).map(all::getString) }
        val size = game.getLong("size")
        val place = placeOf(folders)
        if (size > LARGEST || place == Place.Unplayable) return null
        val title = titleOf(name)
        // The file says more than the folder, and the folder more than the title.
        val console = EXTENSIONS[name.substringAfterLast('.').lowercase()] ?: (place as? Place.Of)?.console
            ?: Console.entries.filter { known.has(it, title) }.singleOrNull()
        val pictureUrls = console?.let { pictures.find(it, title) }.orEmpty()
        val pictureId = game.optString("picture").takeIf(ID::matches)
        return StoreGame(
            id, name, title, console, console?.let { known.find(it, title) } ?: GameInfo(), size, game.getLong("added"),
            File(pictureDir, "$id.png").takeIf { pictureUrls.isNotEmpty() || pictureId != null }, pictureUrls, pictureId,
        )
    }

    private sealed interface Place {
        data class Of(val console: Console) : Place
        data object Unplayable : Place
    }

    private companion object {
        val ID = Regex("[A-Za-z0-9_-]+")
        val NOT_IN_FILE_NAME = Regex("""[\\/:*?"<>|\x00-\x1f]""")
        val NOT_IN_KEY = Regex("[^a-z0-9]")
        val ARTICLE = Regex("^(the|an|a) ")

        /** No game for these consoles comes near it. Bigger ones are for a PlayStation or the like. */
        const val LARGEST = 32L * 1024 * 1024

        // Zip and bin files can be for any console.
        val EXTENSIONS = mapOf(
            "nes" to Console.NES, "unf" to Console.NES, "sfc" to Console.SNES, "smc" to Console.SNES,
            "gb" to Console.GAME_BOY, "gbc" to Console.GAME_BOY, "md" to Console.MEGA_DRIVE, "gen" to Console.MEGA_DRIVE,
            "sms" to Console.MASTER_SYSTEM, "gg" to Console.GAME_GEAR,
        )

        /** What people call the folder with the games of a console. */
        val FOLDERS = mapOf(
            Console.NES to listOf("nes", "famicom", "nintendoentertainmentsystem"),
            Console.SNES to listOf("snes", "supernes", "supernintendo", "superfamicom", "supernintendoentertainmentsystem"),
            Console.GAME_BOY to listOf("gb", "gbc", "gameboy", "gameboycolor", "gameboycolour"),
            Console.MEGA_DRIVE to listOf("md", "megadrive", "genesis", "megadrivegenesis", "genesismegadrive"),
            Console.MASTER_SYSTEM to listOf("sms", "mastersystem", "mastersystemmarkiii"),
            Console.GAME_GEAR to listOf("gg", "gamegear"),
        ).flatMap { (console, names) -> names.map { it to console } }.toMap()

        /** Machines Khel doesn't have. Their games are in zip files too. */
        val OTHER_MACHINES = Regex(
            "arcade|mame.*|fba|fbneo|cps[123]|neogeo.*|naomi|atomiswave|n64|64|nintendo64|gba|gameboyadvance|virtualboy|" +
                "n?ds|3ds|gamecube|gc|wiiu?|switch|ps[x1-5p]?|psvita|playstation.*|ppsspp|xbox.*|fds|famicomdisksystem|" +
                "satellaview|32x|cd|segacd|megacd|saturn|dreamcast|sg1000|msx.*|atari.*|jaguar|lynx|pcengine.*|pce|" +
                "turbografx.*|tg16|wonderswan.*|ngpc?|colecovision|intellivision|vectrex|c64|amiga|dos|scummvm|" +
                "zxspectrum|bios|system|saves?|cheats",
        )

        /** The innermost folder that is called like a console. */
        fun placeOf(folders: List<String>): Place? = folders.asReversed().firstNotNullOfOrNull { folder ->
            val key = folder.lowercase().replace(NOT_IN_KEY, "").replace(Regex("(roms?|games?)$"), "")
            for (name in listOf(key, key.removePrefix("nintendo"), key.removePrefix("sega"))) {
                FOLDERS[name]?.let { return@firstNotNullOfOrNull Place.Of(it) }
                if (OTHER_MACHINES.matches(name)) return@firstNotNullOfOrNull Place.Unplayable
            }
            null
        }

        /** Like the engine sorts the games on this TV. */
        fun sortKey(title: String) = title.lowercase().replaceFirst(ARTICLE, "")
    }
}
