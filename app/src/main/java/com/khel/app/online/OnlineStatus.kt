package com.khel.app.online

/** How an online game is going. The numbers are the ones in online_play.h. */
data class OnlineStatus(
    val phase: Phase,
    val end: End,
    /** To the friend's TV and back. */
    val roundTripMs: Int,
    /** So many frames after pressing it, a button counts. */
    val delayFrames: Int,
    /** The friend's buttons haven't arrived, so the game stands still. */
    val waiting: Boolean,
    val friendPaused: Boolean,
) {
    enum class Phase { CONNECTING, STARTING, PLAYING, ENDED }

    enum class End { NONE, FRIEND_LEFT, CONNECTION_LOST, DIFFERENT_GAME, DIFFERENT_VERSION, FAILED }

    companion object {
        /** Reads what NativeEngine.onlineStatus says; null when not online. */
        fun parse(line: String): OnlineStatus? {
            val f = line.split('\t').mapNotNull(String::toIntOrNull)
            if (f.size != 6) return null
            return OnlineStatus(Phase.entries[f[0]], End.entries[f[1]], f[2], f[3], f[4] == 1, f[5] == 1)
        }
    }
}
