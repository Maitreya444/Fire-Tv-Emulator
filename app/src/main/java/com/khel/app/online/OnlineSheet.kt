package com.khel.app.online

import android.content.Context
import android.os.Bundle
import android.view.View
import android.widget.TextView
import com.khel.app.R
import com.khel.app.menu.Sheet

/** Covers the game until both players are connected: the code to tell a friend, or what we are waiting for. */
class OnlineSheet(
    context: Context,
    private val title: String,
    private val tryAgain: () -> Unit,
    private val giveUp: () -> Unit,
) : Sheet(context) {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.online_sheet)
        findViewById<TextView>(R.id.onlineTitle).text = title
        findViewById<View>(R.id.onlineTryAgain).setOnClickListener { tryAgain() }
        findViewById<View>(R.id.onlineCancel).setOnClickListener { cancel() }
        setOnCancelListener { giveUp() }
    }

    /** [code] for the host to tell the friend, or null when there is none to show. */
    fun showWaiting(text: String, code: String? = null) = show(text, code, failed = false)

    fun showProblem(text: String) = show(text, code = null, failed = true)

    private fun show(text: String, code: String?, failed: Boolean) {
        findViewById<TextView>(R.id.onlineState).text = text
        findViewById<TextView>(R.id.onlineCode).text = code
        for (id in listOf(R.id.onlineCode, R.id.onlineCodeHint)) {
            findViewById<View>(id).visibility = if (code == null) View.GONE else View.VISIBLE
        }
        val tryAgain = findViewById<View>(R.id.onlineTryAgain)
        tryAgain.visibility = if (failed) View.VISIBLE else View.GONE
        (if (failed) tryAgain else findViewById(R.id.onlineCancel)).requestFocus()
    }
}
