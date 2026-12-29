package com.khel.app.menu

import android.app.Dialog
import android.content.Context
import android.view.KeyEvent
import com.khel.app.R
import com.khel.app.input.ControllerMapper

/** Covers the whole screen, with what was there before dimmed behind it. START chooses, like A. */
abstract class Sheet(context: Context, theme: Int = R.style.Theme_Khel_Sheet) : Dialog(context, theme) {

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        if (ControllerMapper.keyCodeOf(event) == KeyEvent.KEYCODE_BUTTON_START) {
            if (event.repeatCount == 0) currentFocus?.performClick()
            return true
        }
        return super.onKeyDown(keyCode, event)
    }
}
