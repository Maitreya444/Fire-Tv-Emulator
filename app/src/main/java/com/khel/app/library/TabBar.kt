package com.khel.app.library

import android.content.Context
import android.util.AttributeSet
import android.view.View
import android.widget.LinearLayout

/** The names of the pages, side by side. The open page's tab is the selected one. */
class TabBar(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs) {

    val openTab: View? get() = (0 until childCount).map(::getChildAt).firstOrNull { it.isSelected }

    /** Coming up from the games you land on the open page's tab, not on whichever is nearest. */
    override fun addFocusables(views: ArrayList<View>, direction: Int, focusableMode: Int) {
        val open = openTab
        if (hasFocus() || open == null) super.addFocusables(views, direction, focusableMode)
        else open.addFocusables(views, direction, focusableMode)
    }
}
