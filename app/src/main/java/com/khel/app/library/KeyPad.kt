package com.khel.app.library

import android.content.Context
import android.util.AttributeSet
import android.view.LayoutInflater
import android.view.View
import android.widget.LinearLayout
import android.widget.TextView
import com.khel.app.R

/** Keys to type with on a TV: a row of wide ones, and rows of letters below it. */
class KeyPad(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs) {

    /** The key you were on: you come back to it from elsewhere. */
    lateinit var lastKey: View
        private set
    private lateinit var firstKey: View  // the first letter

    init {
        orientation = VERTICAL
    }

    /** Once, before it is shown. [wide]: a name and what the key does. */
    fun setUp(wide: List<Pair<Int, () -> Unit>>, letters: String, onLetter: (Char) -> Unit) {
        addRow().let { row -> for ((name, action) in wide) addKey(row, context.getString(name), action) }
        for (some in letters.chunked(KEYS_IN_A_ROW)) {
            val row = addRow()
            for (letter in some) addKey(row, letter.toString()) { onLetter(letter) }
            // The keys of a shorter last row are as wide as the others.
            repeat(KEYS_IN_A_ROW - some.length) { addKey(row, "") {}.visibility = INVISIBLE }
        }
        firstKey = (getChildAt(1) as LinearLayout).getChildAt(0)
        startAgain()
    }

    /** Forgets which key you were on. */
    fun startAgain() {
        lastKey = firstKey
    }

    private fun addRow() = LinearLayout(context).also(::addView)

    private fun addKey(row: LinearLayout, label: String, onClick: () -> Unit): View {
        val key = LayoutInflater.from(context).inflate(R.layout.search_key, row, false) as TextView
        key.text = label
        key.setOnClickListener { onClick() }
        key.setOnFocusChangeListener { view, focused -> if (focused) lastKey = view }
        row.addView(key)
        return key
    }

    /** Coming down from the tabs you land on the key you were on, not on whichever is nearest. */
    override fun addFocusables(views: ArrayList<View>, direction: Int, focusableMode: Int) {
        if (!hasFocus() && direction == FOCUS_DOWN) lastKey.addFocusables(views, direction, focusableMode)
        else super.addFocusables(views, direction, focusableMode)
    }

    private companion object {
        const val KEYS_IN_A_ROW = 6
    }
}
