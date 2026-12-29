package com.khel.app.library

import android.content.Context
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.util.AttributeSet
import android.view.LayoutInflater
import android.view.View
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.TextView
import androidx.leanback.widget.VerticalGridView
import com.khel.app.R
import com.khel.app.data.Card

/**
 * The game you are on in large, and below it the shelves. The library and the store look like this.
 */
class Showcase<T : Card>(context: Context, attrs: AttributeSet?) : FrameLayout(context, attrs) {

    /** What it says about a game: [facts] in grey, and in [hint] what you can do. */
    class Words(val facts: String, val hint: String)

    private lateinit var pictures: PictureLoader
    private lateinit var adapter: ShelfAdapter<T>
    private var wordsFor: (T) -> Words = { Words("", "") }
    private var shown: T? = null
    private val ui = Handler(Looper.getMainLooper())

    private val picture: ImageView
    private val title: TextView
    private val facts: TextView
    private val hint: TextView
    private val button: TextView
    private val shelves: VerticalGridView

    init {
        LayoutInflater.from(context).inflate(R.layout.showcase, this)
        picture = findViewById(R.id.picture)
        title = findViewById(R.id.title)
        facts = findViewById(R.id.facts)
        hint = findViewById(R.id.hint)
        button = findViewById(R.id.showcaseButton)
        shelves = findViewById(R.id.shelves)
    }

    /** Once, before anything is shown. */
    fun setUp(pictures: PictureLoader, words: (T) -> Words, mark: (T) -> Mark? = { null }, onChosen: (T) -> Unit) {
        this.pictures = pictures
        wordsFor = words
        adapter = ShelfAdapter(pictures, mark, ::showGame, onChosen)
        shelves.alignAtStart(0)
        shelves.adapter = adapter
    }

    /** [keepPlaces]: you stay where you are, as far as that is still there. */
    fun show(contents: List<Shelf<T>>, keepPlaces: Boolean) {
        button.visibility = View.GONE
        shelves.visibility = View.VISIBLE
        val shelf = adapter.shelves.getOrNull(shelves.selectedPosition)?.title
        adapter.show(contents, keepPlaces)
        shelves.selectedPosition = if (keepPlaces) contents.indexOfFirst { it.title == shelf }.coerceAtLeast(0) else 0
        val stillThere = shown?.takeIf { game -> keepPlaces && contents.any { game in it.games } }
        (stillThere ?: contents.firstOrNull()?.games?.firstOrNull())?.let(::showGame)
    }

    /** When there are no games to show. [button]: its text, and what it does. */
    fun showMessage(title: String, text: String, button: Pair<String, () -> Unit>? = null) {
        shown = null
        picture.setImageBitmap(null)
        this.title.text = title
        facts.text = text
        hint.text = ""
        shelves.visibility = View.INVISIBLE  // so you can't get lost in it
        this.button.visibility = if (button == null) View.GONE else View.VISIBLE
        this.button.text = button?.first
        this.button.setOnClickListener { button?.second?.invoke() }
    }

    /** What it says about the game you are on, and the marks on the cards. */
    fun refresh() {
        shown?.let(::showWords)
        adapter.refreshMarks(shelves)
    }

    fun focusContents(): Boolean = (if (button.visibility == View.VISIBLE) button else shelves).requestFocus()

    fun goToTop() {
        shelves.selectedPosition = 0
    }

    private fun showWords(game: T) {
        val words = wordsFor(game)
        title.text = game.title
        facts.text = words.facts
        hint.text = words.hint
    }

    private fun showGame(game: T) {
        showWords(game)
        if (game == shown) return
        shown = game
        // Not for every game you pass on the way.
        ui.removeCallbacksAndMessages(SHOW_PICTURE)
        picture.animate().cancel()
        picture.alpha = 0f
        ui.postAtTime({
            pictures.show(picture, game.picture, picture.width) {
                picture.animate().alpha(1f).setDuration(FADE_MS)
            }
        }, SHOW_PICTURE, SystemClock.uptimeMillis() + SETTLE_MS)
    }

    override fun onDetachedFromWindow() {
        ui.removeCallbacksAndMessages(null)
        super.onDetachedFromWindow()
    }

    companion object {
        /** How long you stay on something before the slower things for it start. */
        const val SETTLE_MS = 150L
        private const val FADE_MS = 200L

        /** Name for waiting work, so it can be called off. */
        private val SHOW_PICTURE = Any()
    }
}
