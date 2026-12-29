package com.khel.app.menu

import android.content.Context
import android.os.Bundle
import android.view.View
import android.widget.TextView
import com.khel.app.R

/** Tells the player something. [onRead] runs once they press OK or Back. */
class MessageSheet(
    context: Context,
    private val title: String,
    private val message: String,
    private val onRead: () -> Unit,
) : Sheet(context) {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.message_sheet)
        findViewById<TextView>(R.id.messageTitle).text = title
        findViewById<TextView>(R.id.messageText).text = message
        findViewById<View>(R.id.messageOk).run {
            setOnClickListener { cancel() }
            requestFocus()
        }
        setOnCancelListener { onRead() }
    }
}
