package com.khel.app.library

import android.content.Context
import android.util.AttributeSet
import android.view.KeyEvent
import android.view.LayoutInflater
import android.view.View
import android.view.ViewTreeObserver
import android.widget.LinearLayout
import android.widget.TextView
import androidx.leanback.widget.VerticalGridView
import com.khel.app.R
import com.khel.app.data.Card

/**
 * Search: letters on the left, the games they find on the right, new with every letter. Those in
 * the store are found too.
 * What fits is decided by [GameSearch].
 */
class SearchScreen(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs) {

    private var search = GameSearch<Card>(emptyList())
    private var youMayLike: List<Card> = emptyList()
    private var facts: (Card) -> String = { "" }
    private var typed = ""

    private val typedText: TextView
    private val typedHint: View
    private val keys: KeyPad
    private val suggestions: LinearLayout
    private val heading: TextView
    private val details: TextView
    private val results: VerticalGridView
    private lateinit var cards: CardAdapter<Card>

    init {
        orientation = VERTICAL
        LayoutInflater.from(context).inflate(R.layout.search, this)
        typedText = findViewById(R.id.typed)
        typedHint = findViewById(R.id.typedHint)
        suggestions = findViewById(R.id.suggestions)
        heading = findViewById(R.id.resultsHeading)
        details = findViewById(R.id.resultsDetails)
        results = findViewById(R.id.results)
        keys = findViewById(R.id.keys)
        keys.setUp(
            listOf(
                R.string.key_space to { add(' ') },
                R.string.key_delete to ::delete,
                R.string.key_clear to { type("") },
            ),
            LETTERS, ::add,
        )
        for (i in 0 until suggestions.childCount) {
            (suggestions.getChildAt(i) as TextView).setOnClickListener { line ->
                type((line as TextView).text.toString())
                results.requestFocus()
            }
        }
    }

    /** Once, before anything is shown. [facts]: the line about a game below its title. */
    fun setUp(pictures: PictureLoader, facts: (Card) -> String, mark: (Card) -> Mark?, onChosen: (Card) -> Unit) {
        this.facts = facts
        cards = CardAdapter(pictures, mark, onFocused = { game, _ -> showGame(game) }, onChosen)
        results.adapter = cards
    }

    /** Starts again with nothing typed. */
    fun open(search: GameSearch<Card>, youMayLike: List<Card>) {
        this.search = search
        this.youMayLike = youMayLike
        keys.startAgain()
        type("")
    }

    /** There are other games now. What you typed stays. */
    fun update(search: GameSearch<Card>) {
        this.search = search
        if (typed.isNotBlank()) cards.show(search.find(typed))
        refreshMarks()
    }

    fun refreshMarks() = cards.refreshMarks(results)

    fun focusKeys(): Boolean = keys.lastKey.requestFocus()

    /** Back goes from the games to the letters. Returns false if you are there already. */
    fun goBack(): Boolean {
        if (!results.hasFocus()) return false
        focusKeys()
        return true
    }

    // ---- typing ----------------------------------------------------------------

    /** Shortcuts: on a controller X deletes and Y is a space, and a real keyboard just types. */
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (event.action != KeyEvent.ACTION_DOWN) return super.dispatchKeyEvent(event)
        val letter = event.unicodeChar.toChar().lowercaseChar()
        val change: () -> Unit = when {
            event.keyCode == KeyEvent.KEYCODE_BUTTON_X || event.keyCode == KeyEvent.KEYCODE_DEL -> ::delete
            event.keyCode == KeyEvent.KEYCODE_BUTTON_Y -> { -> add(' ') }
            letter.isLetterOrDigit() || letter == ' ' -> { -> add(letter) }
            else -> return super.dispatchKeyEvent(event)
        }
        focusKeys()  // first, because the game or suggestion you are on may go away
        change()
        return true
    }

    private fun delete() = type(typed.dropLast(1))

    private fun add(letter: Char) {
        // A space first, or two in a row, change nothing.
        if (letter == ' ' && (typed.isEmpty() || typed.endsWith(' '))) return
        if (typed.length < LONGEST) type(typed + letter)
    }

    private fun type(text: String) {
        typed = text
        typedText.text = text
        typedHint.visibility = if (text.isEmpty()) VISIBLE else GONE
        val found = if (text.isBlank()) youMayLike else search.find(text)
        cards.show(found)
        results.scrollToPosition(0)
        results.selectedPosition = 0
        results.visibility = if (found.isEmpty()) INVISIBLE else VISIBLE  // so you can't get lost in it
        showResults(found.size)
        val ideas = search.suggestions(text)
        for (i in 0 until suggestions.childCount) (suggestions.getChildAt(i) as TextView).run {
            this.text = ideas.getOrNull(i)
            visibility = if (i < ideas.size) VISIBLE else INVISIBLE
        }
    }

    private fun showResults(count: Int) {
        heading.text = when {
            typed.isBlank() -> context.getString(R.string.you_may_like)
            count == 0 -> context.getString(R.string.nothing_found, typed.trim())
            else -> resources.getQuantityString(R.plurals.games_found, count, count)
        }
        details.text = if (count == 0) context.getString(R.string.nothing_found_hint) else ""
    }

    private fun showGame(game: Card) {
        heading.text = game.title
        details.text = facts(game)
    }

    // ---- moving around ---------------------------------------------------------

    /** Coming down from the tabs you land on the keys, not on the games. */
    override fun addFocusables(views: ArrayList<View>, direction: Int, focusableMode: Int) {
        if (!hasFocus() && direction == FOCUS_DOWN) keys.addFocusables(views, direction, focusableMode)
        else super.addFocusables(views, direction, focusableMode)
    }

    /** Left out of the games you land on the key you were on. */
    override fun focusSearch(focused: View?, direction: Int): View? =
        if (direction == FOCUS_LEFT && results.hasFocus()) keys.lastKey else super.focusSearch(focused, direction)

    private val showResultsAgain = ViewTreeObserver.OnGlobalFocusChangeListener { _, _ ->
        if (isShown && !results.hasFocus()) showResults(cards.itemCount)
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        viewTreeObserver.addOnGlobalFocusChangeListener(showResultsAgain)
    }

    override fun onDetachedFromWindow() {
        viewTreeObserver.removeOnGlobalFocusChangeListener(showResultsAgain)
        super.onDetachedFromWindow()
    }

    private companion object {
        const val LETTERS = "abcdefghijklmnopqrstuvwxyz1234567890"
        const val LONGEST = 30
    }
}
