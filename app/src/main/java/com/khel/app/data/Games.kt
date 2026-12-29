package com.khel.app.data

import android.content.Context
import android.os.Environment
import com.khel.app.NativeEngine
import java.io.File

enum class Console(val key: String, val label: String, val core: String) {
    NES("nes", "NES", "fceumm"),
    SNES("snes", "SNES", "snes9x2010"),
    GAME_BOY("gb", "Game Boy", "gambatte"),
    MEGA_DRIVE("md", "Mega Drive", "genesis_plus_gx"),
    MASTER_SYSTEM("sms", "Master System", "genesis_plus_gx"),
    GAME_GEAR("gg", "Game Gear", "genesis_plus_gx");

    companion object {
        fun fromKey(key: String): Console? = entries.firstOrNull { it.key == key }
    }
}

data class Game(
    val path: String,
    val title: String,
    val console: Console,
    val crc: String,
    val size: Long,
    val coverPath: String?,
    val info: GameInfo = GameInfo(),
)

/** Where games, saves and cores live, and how to find them. */
class GameRepository(private val context: Context) {

    /** /sdcard/Khel/Games — the folder from the spec (needs the storage permission). */
    val sharedGamesDir: File = File(Environment.getExternalStorageDirectory(), "Khel/Games")

    /** Android/data/com.khel.app/files/Games — always readable, no permission needed. */
    val appGamesDir: File? = context.getExternalFilesDir("Games")

    val saveDir: File = File(context.filesDir, "saves")
    val systemDir: File = File(context.filesDir, "system")
    val cacheDir: File = File(context.cacheDir, "games")

    fun scan(): List<Game> {
        sharedGamesDir.mkdirs()  // fails quietly without permission; that's fine
        val roots = listOfNotNull(sharedGamesDir, appGamesDir).map { it.absolutePath }.toTypedArray()
        val cache = File(context.filesDir, "scan-cache.tsv").absolutePath
        val known = GameInfoTable(context.assets.open("game-info.tsv").reader())
        return NativeEngine.scanGames(roots, cache).lineSequence()
            .filter { it.isNotBlank() }
            .mapNotNull { line ->
                val f = line.split('\t')
                if (f.size < 6) return@mapNotNull null
                val console = Console.fromKey(f[2]) ?: return@mapNotNull null
                Game(
                    f[0], f[1].substringBefore(" ~ "), console, f[3], f[4].toLongOrNull() ?: 0,
                    f[5].ifBlank { null }, known.find(console, f[1]),
                )
            }
            .toList()
    }

    /** Cores are packaged in the APK as lib<core>_libretro.so (see scripts/build-cores). */
    fun corePath(console: Console): File =
        File(context.applicationInfo.nativeLibraryDir, "lib${console.core}_libretro.so")

    fun hasAutoSave(game: Game): Boolean = File(saveDir, game.crc + AUTO_SAVE).exists()

    /** When each game was last played, by [Game.crc]: the time of its auto save. */
    fun lastPlayed(): Map<String, Long> =
        saveDir.listFiles { f -> f.name.endsWith(AUTO_SAVE) }.orEmpty()
            .associate { it.name.removeSuffix(AUTO_SAVE) to it.lastModified() }

    /** The picture of a saved game. Slot 0: the auto save. */
    fun thumbnail(crc: String, slot: Int): File =
        File(saveDir, if (slot == 0) "$crc.auto.bmp" else "$crc.slot$slot.bmp")

    companion object {
        /** How the name of an auto save ends; see save_store.h. */
        const val AUTO_SAVE = ".auto.state"
    }
}
