package com.khel.app.data

import java.io.Reader
import java.text.Normalizer

/** The genre sections of the library, in the order they are shown. Keys are those in game-info.tsv. */
enum class Genre(val key: String, val label: String) {
    PLATFORM("platform", "Platform"),
    ACTION("action", "Action"),
    ADVENTURE("adventure", "Adventure"),
    SHOOTER("shooter", "Shooter"),
    BEAT_EM_UP("beatemup", "Beat 'em up"),
    FIGHTING("fighting", "Fighting"),
    RACING("racing", "Racing"),
    SPORTS("sports", "Sports"),
    ROLE_PLAYING("rpg", "Role-playing"),
    PUZZLE("puzzle", "Puzzle"),
    STRATEGY("strategy", "Strategy"),
    SIMULATION("simulation", "Simulation"),
    PINBALL("pinball", "Pinball"),
    TABLETOP("tabletop", "Board, card and quiz"),
    MUSIC("music", "Music"),
    LEARNING("learning", "Learning");

    companion object {
        fun fromKey(key: String): Genre? = entries.firstOrNull { it.key == key }
    }
}

/** What is known about a game besides its file. 0 and "" mean unknown. */
data class GameInfo(
    val genre: Genre? = null,
    val players: Int = 0,
    val year: Int = 0,
    val developer: String = "",
)

/**
 * Looks games up by console and title in assets/game-info.tsv, which
 * scripts/make-game-info.py makes from libretro's database.
 */
class GameInfoTable(reader: Reader) {

    private val lines = HashMap<String, String>()

    init {
        reader.useLines { all ->
            for (line in all) {
                if (line.startsWith("#")) continue
                val title = line.indexOf('\t') + 1
                val end = line.indexOf('\t', title)
                if (title > 0 && end > 0) lines[line.substring(0, end)] = line.substring(end + 1)
            }
        }
    }

    fun find(console: Console, title: String): GameInfo = lineOf(console, title)?.let(::parse) ?: GameInfo()

    fun has(console: Console, title: String): Boolean = lineOf(console, title) != null

    // One game can have two names: "Sonic 3D Blast ~ Sonic 3D Flickies' Island".
    private fun lineOf(console: Console, title: String): String? =
        title.split(" ~ ").firstNotNullOfOrNull { lines["${console.key}\t${titleKey(it)}"] }

    private fun parse(line: String): GameInfo {
        val (genre, players, year, developer) = line.split('\t', limit = 4)
        return GameInfo(Genre.fromKey(genre), players.toIntOrNull() ?: 0, year.toIntOrNull() ?: 0, developer)
    }

    companion object {
        private val TAGS = Regex("""\([^()]*\)|\[[^\[\]]*]""")
        private val ACCENTS = Regex("""\p{M}""")
        private val MOVED_ARTICLE = Regex(""", (the|an|a)(?= - |\s*$)""")
        private val ARTICLE = Regex("^(the|an|a) ")
        private val NOT_IN_KEY = Regex("[^a-z0-9]")

        /**
         * What remains of a title when all that people write differently is gone:
         * "The Legend of Zelda" and "Legend of Zelda, The (USA)" are both "legendofzelda".
         * title_key in make-game-info.py must do the same.
         */
        fun titleKey(title: String): String =
            Normalizer.normalize(title.replace(TAGS, " ").replace("&", "and"), Normalizer.Form.NFKD)
                .replace(ACCENTS, "").lowercase().trim()
                .replaceFirst(MOVED_ARTICLE, "")
                .replaceFirst(ARTICLE, "")
                .replace(NOT_IN_KEY, "")
    }
}
