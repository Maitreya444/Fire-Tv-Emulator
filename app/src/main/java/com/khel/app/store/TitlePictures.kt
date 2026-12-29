package com.khel.app.store

import com.khel.app.data.Console
import com.khel.app.data.GameInfoTable.Companion.titleKey
import java.io.Reader
import java.net.URLEncoder

/**
 * Where the title screens of known games are on the internet: assets/title-pictures.tsv has their
 * names, which scripts/make-game-info.py makes from libretro's collection.
 */
class TitlePictures(reader: Reader) {

    private val names = HashMap<String, String>()

    init {
        reader.useLines { all ->
            for (line in all) {
                val end = line.lastIndexOf('\t')
                if (!line.startsWith("#") && end > 0) names[line.substring(0, end)] = line.substring(end + 1)
            }
        }
    }

    /** The addresses to try, one after the other. Empty: there is no title screen for this game. */
    fun find(console: Console, title: String): List<String> {
        for ((key, folder) in SYSTEMS.getValue(console)) {
            val name = names["$key\t${titleKey(title)}"] ?: continue
            val picture = "Named_Titles/${encode(name)}.png"
            return listOf("$SERVER/${encode(folder)}/$picture", "$SOURCE/${folder.replace(' ', '_')}/master/$picture")
        }
        return emptyList()
    }

    private companion object {
        const val SERVER = "https://thumbnails.libretro.com"

        /** Where the server gets them from. It has all, but isn't made for many visitors. */
        const val SOURCE = "https://raw.githubusercontent.com/libretro-thumbnails"

        /** Key in the list, and folder on the server. */
        val SYSTEMS = mapOf(
            Console.NES to listOf("nes" to "Nintendo - Nintendo Entertainment System"),
            Console.SNES to listOf("snes" to "Nintendo - Super Nintendo Entertainment System"),
            Console.GAME_BOY to listOf("gbc" to "Nintendo - Game Boy Color", "gb" to "Nintendo - Game Boy"),
            Console.MEGA_DRIVE to listOf("md" to "Sega - Mega Drive - Genesis"),
            Console.MASTER_SYSTEM to listOf("sms" to "Sega - Master System - Mark III"),
            Console.GAME_GEAR to listOf("gg" to "Sega - Game Gear"),
        )

        fun encode(name: String): String = URLEncoder.encode(name, "UTF-8").replace("+", "%20")
    }
}
