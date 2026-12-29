package com.khel.app.library

import com.khel.app.data.Console
import com.khel.app.data.Game
import com.khel.app.data.Genre
import java.text.Normalizer
import kotlin.random.Random

/**
 * Finds games by what the player has typed so far. Besides titles it knows consoles,
 * genres, companies and years, so "konami", "rpg" and "mega 1992" work too.
 *
 * Runs again for every letter, so the slow part (taking names apart) is done once, here.
 */
class GameSearch(private val games: List<Game>) {

    private val entries = games.map(::Entry)
    private val topics = topicsOf(games)

    /** The games that fit [typed], best first: titles that start with it, then everything else. */
    fun find(typed: String): List<Game> {
        val words = wordsOf(typed)
        return if (words.isEmpty()) emptyList() else ranked(words).map { it.second.game }
    }

    /**
     * What [typed] could become: genres, consoles and companies first, because they say more
     * than one title, then titles. The most common genres when nothing is typed.
     */
    fun suggestions(typed: String): List<String> {
        val words = wordsOf(typed)
        if (words.isEmpty()) return topics.filter { it.isGenre }.take(MOST_SUGGESTIONS).map { it.label }
        val all = words.joinToString("")
        val fitting = topics.filter { it.name.hasWord(all) }.map { it.label to it.name.key }
        val titles = ranked(words).filter { it.first <= WORD_OF_TITLE }.map { (_, e) -> e.game.title to e.title.key }
        return (fitting + titles).filter { it.second != all }.distinctBy { it.second }
            .take(MOST_SUGGESTIONS).map { it.first }
    }

    /** Games not played yet, those of a genre played before first. [seed] mixes them. */
    fun youMayLike(lastPlayed: Map<String, Long>, seed: Long): List<Game> {
        val genres = games.filter { it.crc in lastPlayed }.mapNotNull { it.info.genre }.toSet()
        return games.filter { it.crc !in lastPlayed }.ifEmpty { games }
            .shuffled(Random(seed)).sortedByDescending { it.info.genre in genres }.take(MOST_LIKED)
    }

    private fun ranked(typed: List<String>): List<Pair<Int, Entry>> {
        val all = typed.joinToString("")  // so "megaman" finds "Mega Man"
        return entries.mapNotNull { e -> e.rank(typed, all)?.let { it to e } }.sortedBy { it.first }
    }

    /** A name taken apart. */
    private class Name(val words: List<String>) {
        /** The name from each of its words on, without spaces: "megaman2", "man2", "2". */
        private val fromEachWord = words.indices.map { words.drop(it).joinToString("") }
        private val initials = words.joinToString("") { it.take(1) }

        /** The whole name without spaces. */
        val key = fromEachWord.firstOrNull().orEmpty()

        fun starts(typed: String) =
            key.startsWith(typed) || (words.size > 1 && words[0] in ARTICLES && fromEachWord[1].startsWith(typed))

        fun hasWord(typed: String) = fromEachWord.any { it.startsWith(typed) }
        fun startsWithInitials(typed: String) = initials.startsWith(typed)
    }

    private class Entry(val game: Game) {
        val title = Name(wordsOf(game.title))
        // "Contra III" is also found with "contra 3".
        private val titles = listOf(title, Name(title.words.map { ROMAN[it] ?: it })).distinctBy { it.key }
        private val about = CONSOLE_WORDS[game.console].orEmpty() + GENRE_WORDS[game.info.genre].orEmpty() +
            wordsOf(game.info.genre?.label.orEmpty()) + wordsOf(game.info.developer) + game.info.year.toString()

        /** How well this game fits, 0 is best. Null: it doesn't. [all]: the words without spaces. */
        fun rank(typed: List<String>, all: String): Int? {
            val enough = all.length >= ENOUGH_LETTERS
            return when {
                titles.any { it.starts(all) } -> START_OF_TITLE
                titles.any { it.hasWord(all) } -> WORD_OF_TITLE
                typed.all { word -> titles.any { it.hasWord(word) } || isAbout(word) } -> ALL_WORDS
                enough && title.startsWithInitials(all) -> ALL_WORDS  // "tmnt"
                enough && title.key.contains(all) -> INSIDE_A_WORD
                else -> null
            }
        }

        // Not from the first letter on: "s" would bring every SNES and Sega game.
        private fun isAbout(word: String) =
            word in about || (word.length >= ENOUGH_LETTERS && about.any { it.startsWith(word) })
    }

    /** A genre, console or company. */
    private class Topic(val label: String, val isGenre: Boolean) {
        // Without "and", or "a" would suggest "Silicon & Synapse".
        val name = Name(wordsOf(label) - "and")
    }

    private companion object {
        const val START_OF_TITLE = 0
        const val WORD_OF_TITLE = 1
        const val ALL_WORDS = 2
        const val INSIDE_A_WORD = 3

        const val MOST_SUGGESTIONS = 4
        const val MOST_LIKED = 20
        const val ENOUGH_LETTERS = 3
        const val ENOUGH_GAMES = 3  // for a company to be suggested

        val ACCENTS = Regex("""\p{M}""")
        val APOSTROPHES = Regex("['’]")
        val BETWEEN_WORDS = Regex("[^a-z0-9]+")
        val ARTICLES = setOf("the", "a", "an")
        // "Nintendo R&D1" and "Nintendo EAD" are both "Nintendo".
        val PART_OF_COMPANY = Regex(""",? (R&D|EAD|Dept|Co\.|Inc|Ltd).*""")

        // Not I, V and X: those are letters more often than numbers.
        val ROMAN = mapOf("ii" to "2", "iii" to "3", "iv" to "4", "vi" to "6", "vii" to "7", "viii" to "8", "ix" to "9")

        /** What people call a console. */
        val CONSOLE_WORDS = mapOf(
            Console.NES to listOf("nes", "nintendo"),
            Console.SNES to listOf("snes", "super", "nintendo"),
            Console.GAME_BOY to listOf("game", "boy", "gameboy", "gb", "gbc", "color", "nintendo"),
            Console.MEGA_DRIVE to listOf("mega", "drive", "megadrive", "md", "genesis", "sega"),
            Console.MASTER_SYSTEM to listOf("master", "system", "mastersystem", "sms", "sega"),
            Console.GAME_GEAR to listOf("game", "gear", "gamegear", "gg", "sega"),
        )

        /** What people call a genre, besides its label. */
        val GENRE_WORDS = mapOf(
            Genre.ROLE_PLAYING to listOf("rpg"),
            Genre.RACING to listOf("race", "car", "cars", "driving"),
            Genre.SHOOTER to listOf("shoot", "gun"),
            Genre.PLATFORM to listOf("jump"),
        )

        /** Small letters without accents: "Pokémon" is "pokemon", "Yoshi's" is "yoshis". */
        fun wordsOf(text: String): List<String> =
            Normalizer.normalize(text.replace("&", " and "), Normalizer.Form.NFKD)
                .replace(ACCENTS, "").replace(APOSTROPHES, "").lowercase()
                .split(BETWEEN_WORDS).filter { it.isNotEmpty() }

        /** The genres, consoles and companies of [games], those with the most games first. */
        fun topicsOf(games: List<Game>): List<Topic> {
            fun count(labels: List<String>, isGenre: Boolean = false) =
                labels.map { Topic(it, isGenre) }.filter { it.name.key.isNotEmpty() }
                    .groupBy { it.name.key }.values.map { same -> same.size to same.first() }
            val companies = games.flatMap { it.info.developer.split(" / ") }.map { it.replace(PART_OF_COMPANY, "") }
            return (count(games.mapNotNull { it.info.genre?.label }, isGenre = true) +
                count(games.map { it.console.label }) +
                count(companies).filter { it.first >= ENOUGH_GAMES })
                .sortedByDescending { it.first }.map { it.second }
        }
    }
}
