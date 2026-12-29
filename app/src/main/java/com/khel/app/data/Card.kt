package com.khel.app.data

import java.io.File

/** A game as the library shows it: one on this TV ([Game]), or one in the store. */
interface Card {
    val title: String

    /** Null: only its file can tell, and that isn't here. */
    val console: Console?
    val info: GameInfo

    /** Null: it has none. A picture from the internet is not in its file yet, see PictureLoader. */
    val picture: File?
}
