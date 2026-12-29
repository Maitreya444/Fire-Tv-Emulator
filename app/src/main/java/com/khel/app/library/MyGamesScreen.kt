package com.khel.app.library

import android.content.Context
import android.graphics.Rect
import android.util.AttributeSet
import android.view.FocusFinder
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.view.ViewTreeObserver
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.TextView
import androidx.leanback.widget.VerticalGridView
import com.khel.app.R
import com.khel.app.data.Console
import com.khel.app.data.Game
import java.io.File

/**
 * Everything on this TV and how much space it takes. On the left you choose a console, on the right
 * are its games.
 */
class MyGamesScreen(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs) {

    private var games: List<Game> = emptyList()
    private var consoles: List<Console?> = listOf(null)
    /** Whose games are shown. Null: all. */
    private var console: Console? = null
    private lateinit var disk: File
    private lateinit var cards: CardAdapter<Game>

    private val lines: ViewGroup
    private val heading: TextView
    private val details: TextView
    private val grid: VerticalGridView

    init {
        orientation = HORIZONTAL
        LayoutInflater.from(context).inflate(R.layout.my_games, this)
        lines = findViewById(R.id.myGamesLines)
        heading = findViewById(R.id.myGamesHeading)
        details = findViewById(R.id.myGamesDetails)
        grid = findViewById(R.id.myGamesCards)
    }

    /** Once, before anything is shown. [disk]: a folder on the disk with the games. */
    fun setUp(pictures: PictureLoader, disk: File, onChosen: (Game) -> Unit) {
        this.disk = disk
        cards = CardAdapter(pictures, { null }, onFocused = { game, _ -> showGame(game) }, onChosen)
        grid.adapter = cards
    }

    /** [keepPlace]: you stay where you are, as far as that is still there. */
    fun show(games: List<Game>, keepPlace: Boolean) {
        val wasInGames = grid.hasFocus()
        this.games = games
        consoles = listOf(null) + Console.entries.filter { c -> games.any { it.console == c } }
        if (!keepPlace || console !in consoles) console = null
        while (lines.childCount > consoles.size) lines.removeViewAt(lines.childCount - 1)
        while (lines.childCount < consoles.size) LayoutInflater.from(context).inflate(R.layout.my_games_line, lines, true)
        consoles.forEachIndexed(::showLine)
        showSpace()
        showGamesOf(console, keepPlace)
        if (wasInGames && !grid.hasFocus()) focusLines()  // that was the last one
    }

    fun focusLines(): Boolean = line?.requestFocus() ?: false

    /** Back goes from the games to the consoles. Returns false if you are there already. */
    fun goBack(): Boolean = grid.hasFocus() && focusLines()

    // ---- what it shows ---------------------------------------------------------

    private val line: View? get() = lines.getChildAt(consoles.indexOf(console))

    private fun of(console: Console?) = if (console == null) games else games.filter { it.console == console }

    private fun showLine(index: Int, its: Console?) = lines.getChildAt(index).run {
        findViewById<TextView>(R.id.lineLabel).text = its?.label ?: context.getString(R.string.my_games_all)
        findViewById<TextView>(R.id.lineValue).text = of(its).size.toString()
        setOnFocusChangeListener { _, focused -> if (focused && its != console) showGamesOf(its, keepPlace = false) }
        setOnClickListener { grid.requestFocus() }
    }

    private fun showGamesOf(console: Console?, keepPlace: Boolean) {
        this.console = console
        for (i in 0 until lines.childCount) lines.getChildAt(i).isSelected = consoles[i] == console
        cards.show(of(console))
        if (!keepPlace) {
            grid.scrollToPosition(0)
            grid.selectedPosition = 0
        }
        if (!grid.hasFocus()) showCount()
    }

    private fun showSpace() {
        val total = disk.totalSpace.coerceAtLeast(1)
        findViewById<ProgressBar>(R.id.myGamesSpace).progress = ((total - disk.usableSpace) * 100 / total).toInt()
        findViewById<TextView>(R.id.myGamesSpaceText).text = context.getString(
            R.string.my_games_space, context.sizeText(games.sumOf { it.size }), context.sizeText(disk.usableSpace),
        )
    }

    private fun showCount() {
        val count = cards.itemCount
        heading.text = resources.getQuantityString(R.plurals.games, count, count)
        details.text = context.getString(R.string.my_games_hint)
    }

    private fun showGame(game: Game) {
        heading.text = game.title
        details.text = together(context.sizeText(game.size), factsOf(game))
    }

    // ---- moving around ---------------------------------------------------------

    /** Left out of the games you land on the console they are for. Up and down stay in the consoles. */
    override fun focusSearch(focused: View?, direction: Int): View? = when {
        grid.hasFocus() -> if (direction == FOCUS_LEFT) line else super.focusSearch(focused, direction)
        direction == FOCUS_RIGHT -> grid
        direction == FOCUS_DOWN -> FocusFinder.getInstance().findNextFocus(lines, focused, direction) ?: focused
        else -> super.focusSearch(focused, direction)
    }

    /** Coming from outside you land on the console you were on. */
    override fun addFocusables(views: ArrayList<View>, direction: Int, focusableMode: Int) {
        val line = line
        if (hasFocus() || line == null) super.addFocusables(views, direction, focusableMode)
        else line.addFocusables(views, direction, focusableMode)
    }

    override fun onRequestFocusInDescendants(direction: Int, previouslyFocusedRect: Rect?): Boolean = focusLines()

    private val showCountAgain = ViewTreeObserver.OnGlobalFocusChangeListener { _, _ ->
        if (isShown && !grid.hasFocus()) showCount()
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        viewTreeObserver.addOnGlobalFocusChangeListener(showCountAgain)
    }

    override fun onDetachedFromWindow() {
        viewTreeObserver.removeOnGlobalFocusChangeListener(showCountAgain)
        super.onDetachedFromWindow()
    }
}
