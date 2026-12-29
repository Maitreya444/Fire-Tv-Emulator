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
    override val title: String,
    override val console: Console,
    val crc: String,
    val size: Long,
    val coverPath: String?,
    override val info: GameInfo = GameInfo(),
) : Card {
    override val picture: File? get() = coverPath?.let(::File)
}

/** Where games, saves and cores live, and how to find them. */
class GameRepository(private val context: Context) {

    /** /sdcard/Khel/Games — the folder from the spec (needs the storage permission). */
    val sharedGamesDir: File = File(Environment.getExternalStorageDirectory(), "Khel/Games")

    /** Android/data/com.khel.app/files/Games — always readable, no permission needed. */
    val appGamesDir: File? = context.getExternalFilesDir("Games")

    val saveDir: File = File(context.filesDir, "saves")
    val systemDir: File = File(context.filesDir, "system")
    val cacheDir: File = File(context.cacheDir, "games")

    /** All games on this TV. Slow the first time. */
    fun scan(): List<Game> = synchronized(ONE_AT_A_TIME) {  // the library and the store both ask
        sharedGamesDir.mkdirs()  // fails quietly without permission; that's fine
        read(listOfNotNull(sharedGamesDir, appGamesDir), File(context.filesDir, "scan-cache.tsv").absolutePath)
    }

    /** The game in [folder], or null if Khel can't play what is in there. */
    fun identify(folder: File): Game? = read(listOf(folder), cachePath = "").firstOrNull()

    fun gameInfoTable() = GameInfoTable(context.assets.open("game-info.tsv").reader())

    private fun read(folders: List<File>, cachePath: String): List<Game> {
        val known = gameInfoTable()
        return NativeEngine.scanGames(folders.map { it.absolutePath }.toTypedArray(), cachePath).lineSequence()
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

    /** Deletes a game and its picture. What was saved in it stays, for when it comes back. */
    fun delete(game: Game): Boolean {
        val file = File(game.path)
        if (!file.delete()) return false
        val sameName = file.parentFile?.listFiles { f -> f.nameWithoutExtension == file.nameWithoutExtension }.orEmpty()
        val picture = game.picture
        // Another version of the game may use the same picture.
        if (picture != null && sameName.all { it == picture }) picture.delete()
        return true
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

        private val ONE_AT_A_TIME = Any()
    }
}
