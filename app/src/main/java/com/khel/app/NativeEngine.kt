package com.khel.app

/**
 * The only Kotlin file that talks to C++. Every call lands in
 * app/src/main/cpp/jni_bridge.cpp.
 *
 * A running game is a `Long` handle. Rules:
 *  - surfaceCreated / surfaceChanged / drawFrame / runUnseen: GL thread only.
 *  - the ones for online play: UI thread only.
 *  - everything else: any thread.
 *  - close(): exactly once, after the GL thread has stopped drawing.
 */
object NativeEngine {
    init {
        System.loadLibrary("khel")
    }

    external fun engineVersion(): String
    external fun lastError(): String

    /** One line per game: path \t title \t console \t crc \t size \t cover */
    external fun scanGames(roots: Array<String>, cachePath: String): String

    /** The title [scanGames] would give a file with this name. */
    external fun titleOf(fileName: String): String

    /** Returns 0 on failure; see [lastError]. Options are "key=value". */
    external fun open(
        corePath: String, gamePath: String, systemDir: String, saveDir: String, cacheDir: String,
        options: Array<String>, displayFps: Float, runahead: Boolean,
    ): Long

    external fun close(handle: Long)

    external fun surfaceCreated(handle: Long)
    external fun surfaceChanged(handle: Long, width: Int, height: Int)
    /** [frameTimeNanos]: the vsync this frame belongs to, from Choreographer.
     * Returns true if the next vsync should get no picture, to shorten the line of finished ones:
     * call [runUnseen] for that one instead. */
    external fun drawFrame(handle: Long, frameTimeNanos: Long): Boolean
    /** Runs the game for one vsync without drawing. */
    external fun runUnseen(handle: Long, frameTimeNanos: Long)

    /** [mask] uses libretro bit order; see [com.khel.app.input.RetroPad]. */
    external fun setButtons(handle: Long, port: Int, mask: Int)
    external fun setScreen(handle: Long, mode: Int, crisp: Boolean, fitPercent: Float, zoomShift: Float)
    external fun startAudio(handle: Long): Boolean
    external fun stopAudio(handle: Long)
    external fun setPaused(handle: Long, paused: Boolean)
    external fun reset(handle: Long)
    external fun setRunahead(handle: Long, on: Boolean)
    external fun setDisplayFps(handle: Long, fps: Float)
    external fun requestAutoSave(handle: Long)

    /** null = saved; otherwise the reason it failed. Slots 1..4. */
    external fun saveSlot(handle: Long, slot: Int): String?

    /** "OK", "OK:<warning>" or "ERR:<reason>". Slot 0 = auto save. */
    external fun loadSlot(handle: Long, slot: Int): String

    /** One line per slot 0..4: slot \t exists(0/1) \t savedAtMillis */
    external fun slotInfo(handle: Long): String

    /**
     * Online play, step 1: finds out how this TV can be reached. [theirDescription] is empty for
     * the host; a guest has the host's and connects at once. Returns null, or why it failed.
     * Used only through [com.khel.app.online.OnlineGame].
     */
    external fun openOnline(
        handle: Long, host: Boolean, key: Long, stunHost: String, stunPort: Int,
        relayHost: String, relayPort: Int, relayUser: String, relayPassword: String, theirDescription: String,
    ): String?

    /** Step 2: what the other TV needs to know to reach this one. Empty until it is complete. */
    external fun onlineDescription(handle: Long): String

    /** Step 3, host only: a friend has come. False if their description can't be read. */
    external fun connectOnline(handle: Long, theirDescription: String): Boolean

    /** For [com.khel.app.online.OnlineStatus]; empty when not online. */
    external fun onlineStatus(handle: Long): String

    /** The host's game goes on alone; a guest's stands still. */
    external fun stopOnline(handle: Long)

    /** console \t crc \t aspect \t fps \t coreName \t coreVersion */
    external fun gameInfo(handle: Long): String

    external fun stats(handle: Long): String
}
