package com.khel.app.store

import android.content.Context
import com.khel.app.R
import com.khel.app.data.Console
import com.khel.app.data.Game
import com.khel.app.library.GameSheet
import com.khel.app.library.Library
import com.khel.app.library.Mark
import com.khel.app.library.PictureLoader
import com.khel.app.library.Shelf
import com.khel.app.library.Showcase
import com.khel.app.library.factsOf
import com.khel.app.library.sizeText
import com.khel.app.library.together
import java.io.File

/** Which of the store's games are on this TV. [crcOf]: see [Store.crcOf]. */
class GamesHere(games: List<Game>, private val crcOf: (StoreGame) -> String?) {

    private val byCrc = games.associateBy { it.crc }
    private val byName = games.groupBy { nameOf(it.path) }

    fun find(wanted: StoreGame): Game? = crcOf(wanted)?.let(byCrc::get)
        ?: byName[nameOf(wanted.fileName)]?.firstOrNull { wanted.console == null || wanted.console == it.console }

    private fun nameOf(path: String) = File(path).nameWithoutExtension.lowercase()
}

/** The store's shelves: the newest games, then like the library's. */
fun storeShelves(games: List<StoreGame>, newLabel: String, otherLabel: String): List<Shelf<StoreGame>> {
    // If everything was put in at once, "new" says nothing.
    val days = games.map { it.added / DAY_MS }.distinct().size
    val newest = games.filter { it.console != null && days > 1 }.sortedByDescending { it.added }.take(MOST_NEW)
    return (listOf(Shelf(newLabel, newest)) + Console.entries.map { c -> Shelf(c.label, games.filter { it.console == c }) } +
        Library.forTwo(games) + Library.byGenre(games) + Shelf(otherLabel, games.filter { it.console == null }))
        .filter { it.games.isNotEmpty() }
}

private const val DAY_MS = 24 * 60 * 60 * 1000L
private const val MOST_NEW = 20

/** The page of the store, and the sheet from which you download a game. */
class StorePage(
    private val context: Context,
    private val page: Showcase<StoreGame>,
    private val store: Store,
    private val pictures: PictureLoader,
    private val play: (Game) -> Unit,
) {
    private var here = GamesHere(emptyList(), store::crcOf)
    private var sheet: GameSheet? = null
    private var sheetGame: StoreGame? = null
    /** Downloaded, but the library hasn't found them yet. */
    private val justArrived = HashSet<String>()

    init {
        page.setUp(pictures, ::wordsFor, ::markFor, ::choose)
    }

    /** [keepPlaces]: only what is new changes. */
    fun show(keepPlaces: Boolean) {
        val problem = store.problem
        when {
            store.games.isNotEmpty() -> page.show(
                storeShelves(store.games, context.getString(R.string.store_new), context.getString(R.string.store_other)),
                keepPlaces,
            )
            store.isLooking ->
                page.showMessage(context.getString(R.string.store_looking), context.getString(R.string.store_looking_about))
            problem != null -> page.showMessage(context.getString(R.string.store_closed), explain(problem), tryAgain)
            else -> page.showMessage(
                context.getString(R.string.store_empty), context.getString(R.string.store_empty_about), tryAgain,
            )
        }
    }

    private val tryAgain = context.getString(R.string.try_again) to { store.look(again = true) }

    fun gamesChanged(here: GamesHere) {
        this.here = here
        justArrived.clear()
        refresh()
    }

    fun downloadChanged() = refresh()

    fun arrived(game: StoreGame) {
        justArrived += game.id
        refresh()
    }

    private fun refresh() {
        page.refresh()
        fillSheet()
    }

    fun close() {
        sheet?.dismiss()
    }

    /** For a card, here or in the search. */
    fun markFor(game: StoreGame): Mark? = when (val download = store.downloadOf(game)) {
        is Download.Arriving -> Mark.Arriving(download.percent)
        Download.Waiting -> Mark.Arriving(0)
        else -> Mark.OnThisTv.takeIf { game.id in justArrived || here.find(game) != null }
    }

    private fun wordsFor(game: StoreGame): Showcase.Words {
        val download = store.downloadOf(game)
        val hint = when {
            here.find(game) != null -> context.getString(R.string.store_on_tv)
            game.id in justArrived -> context.getString(R.string.store_preparing)
            download == null -> together(context.getString(R.string.store_press_a), context.sizeText(game.size))
            download is Download.Failed -> context.getString(R.string.store_failed)
            else -> describe(download)
        }
        return Showcase.Words(factsOf(game), hint)
    }

    private fun describe(download: Download) = when {
        download is Download.Arriving && download.percent > 0 ->
            context.getString(R.string.store_arriving, download.percent)
        download is Download.Arriving -> context.getString(R.string.store_connecting)
        else -> context.getString(R.string.store_waiting)
    }

    // ---- downloading -----------------------------------------------------------

    /** Plays a game that is here, or shows the sheet to download it. */
    fun choose(game: StoreGame) {
        here.find(game)?.let { return play(it) }
        sheetGame = game
        sheet = GameSheet(context, game, factsOf(game), pictures).apply {
            setOnDismissListener { if (sheet === this) sheet = null }
        }
        fillSheet()
        sheet?.show()
    }

    private fun fillSheet() {
        val sheet = sheet ?: return
        val game = sheetGame ?: return
        val onThisTv = here.find(game)
        val download = store.downloadOf(game)
        val get = { store.download(game) }
        when {
            onThisTv != null -> sheet.show(
                listOf(GameSheet.Button(R.string.play_game, R.drawable.ic_play) {
                    sheet.dismiss()
                    play(onThisTv)
                }),
                context.getString(R.string.store_ready),
            )
            game.id in justArrived -> sheet.show(emptyList(), context.getString(R.string.store_preparing), percent = 100)
            download == null -> sheet.show(
                listOf(GameSheet.Button(R.string.store_download, R.drawable.ic_download, get)),
                together(game.fileName, context.sizeText(game.size)), noteIsLast = true,
            )
            download is Download.Failed -> sheet.show(
                listOf(GameSheet.Button(R.string.try_again, R.drawable.ic_restart, get)), explain(download.problem),
            )
            else -> sheet.show(
                listOf(
                    GameSheet.Button(R.string.store_background, R.drawable.ic_check_button) { sheet.dismiss() },
                    GameSheet.Button(R.string.store_call_off, R.drawable.ic_delete) { store.callOff(game) },
                ),
                describe(download), percent = (download as? Download.Arriving)?.percent ?: 0,
            )
        }
    }

    /** What went wrong, for the player. */
    private fun explain(problem: Throwable): String = when (problem) {
        is StoreRefused -> when (problem.reason) {
            "wrong password" -> context.getString(R.string.store_wrong_password)
            "no folder" -> context.getString(R.string.store_no_folder)
            "several folders" -> context.getString(R.string.store_several_folders)
            else -> context.getString(R.string.store_problem, problem.reason)
        }
        is NotTheStore -> context.getString(R.string.store_other_answer)
        is NotAGame -> context.getString(R.string.store_not_a_game)
        is NoSpace -> context.getString(R.string.store_no_space)
        else -> context.getString(R.string.store_no_internet)
    }
}
