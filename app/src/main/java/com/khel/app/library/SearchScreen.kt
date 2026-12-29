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
import com.khel.app.data.Game

/**
 * Search: letters on the left, the games they find on the right, new with every letter.
 * What fits is decided by [GameSearch].
 */
class SearchScreen(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs) {

    private var search = GameSearch(emptyList())
    private var youMayLike: List<Game> = emptyList()
    private var facts: (Game) -> String = { "" }
    private var typed = ""

    private val typedText: TextView
    private val typedHint: View
    private val suggestions: LinearLayout
    private val heading: TextView
    private val details: TextView
    private val results: VerticalGridView
    private lateinit var cards: CardAdapter

    /** The key you were on: you come back to it from the games and the tabs. */
    private lateinit var lastKey: View
    private lateinit var firstKey: View  // "a"

    init {
        orientation = VERTICAL
        LayoutInflater.from(context).inflate(R.layout.search, this)
        typedText = findViewById(R.id.typed)
        typedHint = findViewById(R.id.typedHint)
        suggestions = findViewById(R.id.suggestions)
        heading = findViewById(R.id.resultsHeading)
        details = findViewById(R.id.resultsDetails)
        results = findViewById(R.id.results)
        makeKeys(findViewById(R.id.keys))
        for (i in 0 until suggestions.childCount) {
            (suggestions.getChildAt(i) as TextView).setOnClickListener { line ->
                type((line as TextView).text.toString())
                results.requestFocus()
            }
        }
    }

    /** Once, before anything is shown. [facts]: the line about a game below its title. */
    fun setUp(pictures: PictureLoader, facts: (Game) -> String, onChosen: (Game) -> Unit) {
        this.facts = facts
        cards = CardAdapter(pictures, onFocused = { game, _ -> showGame(game) }, onChosen)
        results.adapter = cards
    }

    /** Starts again with nothing typed. */
    fun open(search: GameSearch, youMayLike: List<Game>) {
        this.search = search
        this.youMayLike = youMayLike
        lastKey = firstKey
        type("")
    }

    fun focusKeys() {
        lastKey.requestFocus()
    }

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

    private fun makeKeys(keys: LinearLayout) {
        val inflater = LayoutInflater.from(context)
        fun row() = LinearLayout(context).also(keys::addView)
        fun addKey(row: LinearLayout, label: String, onClick: () -> Unit): View {
            val key = inflater.inflate(R.layout.search_key, row, false) as TextView
            key.text = label
            key.setOnClickListener { onClick() }
            key.setOnFocusChangeListener { view, focused -> if (focused) lastKey = view }
            row.addView(key)
            return key
        }
        row().let {
            addKey(it, context.getString(R.string.key_space)) { add(' ') }
            addKey(it, context.getString(R.string.key_delete)) { delete() }
            addKey(it, context.getString(R.string.key_clear)) { type("") }
        }
        for (letters in LETTERS.chunked(KEYS_IN_A_ROW)) {
            val row = row()
            for (letter in letters) addKey(row, letter.toString()) { add(letter) }
        }
        firstKey = (keys.getChildAt(1) as LinearLayout).getChildAt(0)
        lastKey = firstKey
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

    private fun showGame(game: Game) {
        heading.text = game.title
        details.text = facts(game)
    }

    // ---- moving around ---------------------------------------------------------

    /** Coming down from the tabs you land on the key you were on, not on whichever is nearest. */
    override fun addFocusables(views: ArrayList<View>, direction: Int, focusableMode: Int) {
        if (!hasFocus() && direction == FOCUS_DOWN) lastKey.addFocusables(views, direction, focusableMode)
        else super.addFocusables(views, direction, focusableMode)
    }

    /** The same when you go left out of the games. */
    override fun focusSearch(focused: View?, direction: Int): View? =
        if (direction == FOCUS_LEFT && results.hasFocus()) lastKey else super.focusSearch(focused, direction)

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
        const val KEYS_IN_A_ROW = 6
        const val LONGEST = 30
    }
}
