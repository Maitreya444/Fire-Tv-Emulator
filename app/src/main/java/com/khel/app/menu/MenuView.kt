package com.khel.app.menu

import android.content.Context
import android.graphics.Rect
import android.util.AttributeSet
import android.view.FocusFinder
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import com.khel.app.R
import com.khel.app.library.PictureLoader
import java.io.File

/** One line of a menu. A line with [choices] opens them; any other one does [act]. */
class MenuLine(
    val label: String,
    val icon: Int,
    /** What is chosen now. */
    val value: String? = null,
    /** Explains it, next to the menu. */
    val about: String? = null,
    /** A heading above this line. */
    val section: String? = null,
    /** Asked for each time the player comes to this line. */
    val choices: (() -> List<Choice>)? = null,
    val act: () -> Unit = {},
)

class Choice(
    val label: String,
    val detail: String? = null,
    val isChosen: Boolean = false,
    /** Null: a choice without a picture. A file that doesn't exist leaves an empty frame. */
    val picture: File? = null,
    val choose: () -> Unit,
)

/**
 * A menu: its lines on the left, and on the right what belongs to the line you are on. A or right
 * goes to the choices there, Back or left returns. Settings and the pause menu are made of this.
 */
class MenuView(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs) {

    private var makeLines: () -> List<MenuLine> = { emptyList() }
    private lateinit var pictures: PictureLoader
    private var lines: List<MenuLine> = emptyList()
    private var current = 0

    private val lineViews: ViewGroup
    private val details: ScrollView
    private val heading: TextView
    private val about: TextView
    private val choiceViews: ViewGroup

    init {
        orientation = HORIZONTAL
        LayoutInflater.from(context).inflate(R.layout.menu_view, this)
        lineViews = findViewById(R.id.menuLines)
        details = findViewById(R.id.menuDetails)
        heading = findViewById(R.id.menuHeading)
        about = findViewById(R.id.menuAbout)
        choiceViews = findViewById(R.id.menuChoices)
    }

    /** Once. [makeLines] is asked again after everything the player chooses, as values change. */
    fun setUp(pictures: PictureLoader, makeLines: () -> List<MenuLine>) {
        this.pictures = pictures
        this.makeLines = makeLines
    }

    /** Starts at the first line. */
    fun open() {
        current = 0
        refresh()
    }

    /** Shows what is true now. You stay where you are. */
    fun refresh() {
        val hadFocus = hasFocus()
        lines = makeLines()
        lineViews.haveChildren(lines.size, R.layout.menu_line)
        lines.forEachIndexed { i, line -> showLine(i, line) }
        show(current.coerceAtMost(lines.size - 1))
        if (hadFocus && !hasFocus()) focusLines()  // that line or choice is gone
    }

    fun focusLines(): Boolean = row(current)?.requestFocus() ?: false

    /** From the choices to their line. False if you are not in the choices. */
    fun goBack(): Boolean {
        if (!choiceViews.hasFocus()) return false
        focusLines()
        return true
    }

    // ---- what it shows ---------------------------------------------------------

    private fun showLine(index: Int, line: MenuLine) {
        val view = lineViews.getChildAt(index)
        view.findViewById<TextView>(R.id.lineSection).showIfAny(line.section)
        view.findViewById<ImageView>(R.id.lineIcon).setImageResource(line.icon)
        view.findViewById<TextView>(R.id.lineLabel).text = line.label
        view.findViewById<TextView>(R.id.lineValue).showIfAny(line.value)
        view.findViewById<View>(R.id.lineRow).run {
            setOnFocusChangeListener { _, focused -> if (focused && index != current) show(index) }
            setOnClickListener {
                if (line.choices != null) firstChoice()?.requestFocus()
                else change(line.act)
            }
        }
    }

    /** Line [index] is the one you are on. */
    private fun show(index: Int) {
        if (index != current) details.scrollTo(0, 0)
        current = index
        for (i in lines.indices) row(i)?.isSelected = i == index
        val line = lines[index]
        val choices = line.choices?.invoke().orEmpty()
        heading.showIfAny(line.label.takeIf { line.about != null || choices.isNotEmpty() })
        about.showIfAny(line.about)
        choiceViews.haveChildren(choices.size, R.layout.menu_choice)
        val anyChosen = choices.any { it.isChosen }
        choices.forEachIndexed { i, choice -> showChoice(choiceViews.getChildAt(i), choice, anyChosen) }
    }

    private fun showChoice(view: View, choice: Choice, anyChosen: Boolean) {
        view.tag = choice
        view.findViewById<View>(R.id.choiceCheck).visibility = when {
            choice.isChosen -> View.VISIBLE
            anyChosen -> View.INVISIBLE  // so the texts line up
            else -> View.GONE
        }
        view.findViewById<ImageView>(R.id.choicePicture).run {
            visibility = if (choice.picture == null) View.GONE else View.VISIBLE
            pictures.show(this, choice.picture?.takeIf { it.exists() }, PICTURE_WIDTH_PX)
        }
        view.findViewById<TextView>(R.id.choiceLabel).text = choice.label
        view.findViewById<TextView>(R.id.choiceDetail).showIfAny(choice.detail)
        view.setOnClickListener { change(choice.choose) }
    }

    private fun change(act: () -> Unit) {
        act()
        if (isAttachedToWindow) refresh()  // or it closed the menu
    }

    private fun TextView.showIfAny(text: String?) {
        this.text = text
        visibility = if (text == null) View.GONE else View.VISIBLE
    }

    /** Keeps the views that are there, or the one you are on would lose the focus. */
    private fun ViewGroup.haveChildren(count: Int, layout: Int) {
        while (childCount > count) removeViewAt(childCount - 1)
        while (childCount < count) LayoutInflater.from(context).inflate(layout, this, true)
    }

    // ---- moving around ---------------------------------------------------------

    private fun row(index: Int): View? = lineViews.getChildAt(index)?.findViewById(R.id.lineRow)

    /** Where you land in the choices: on the one that is chosen. */
    private fun firstChoice(): View? {
        val views = (0 until choiceViews.childCount).map(choiceViews::getChildAt)
        return views.firstOrNull { (it.tag as Choice).isChosen } ?: views.firstOrNull()
    }

    /** Up and down stay in the lines or in the choices; only up from the first line leaves the menu. */
    override fun focusSearch(focused: View?, direction: Int): View? {
        val inChoices = choiceViews.hasFocus()
        return when (direction) {
            FOCUS_RIGHT -> if (inChoices) focused else firstChoice() ?: focused
            FOCUS_LEFT -> if (inChoices) row(current) else focused
            else -> {
                val list = if (inChoices) choiceViews else lineViews
                FocusFinder.getInstance().findNextFocus(list, focused, direction)
                    ?: if (inChoices || direction != FOCUS_UP) focused else super.focusSearch(this, direction)
            }
        }
    }

    /** Coming from outside you land on the line you were on, not on whatever is nearest. */
    override fun addFocusables(views: ArrayList<View>, direction: Int, focusableMode: Int) {
        val row = row(current)
        if (hasFocus() || row == null) super.addFocusables(views, direction, focusableMode)
        else row.addFocusables(views, direction, focusableMode)
    }

    override fun onRequestFocusInDescendants(direction: Int, previouslyFocusedRect: Rect?): Boolean =
        row(current)?.requestFocus() ?: false

    private companion object {
        const val PICTURE_WIDTH_PX = 256  // most consoles' pictures are this wide
    }
}
