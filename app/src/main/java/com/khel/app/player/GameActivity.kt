package com.khel.app.player

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.hardware.input.InputManager
import android.opengl.GLSurfaceView
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.Process
import android.view.Choreographer
import android.view.Gravity
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.TextView
import android.widget.Toast
import com.khel.app.NativeEngine
import com.khel.app.R
import com.khel.app.data.Console
import com.khel.app.data.Game
import com.khel.app.data.GameRepository
import com.khel.app.input.ControllerMapper
import com.khel.app.input.PlayerSlots
import com.khel.app.input.RetroPad
import com.khel.app.library.Start
import com.khel.app.online.OnlineGame
import com.khel.app.online.RoomGame
import com.khel.app.online.Rooms
import com.khel.app.online.Seat
import com.khel.app.settings.ScreenMode
import com.khel.app.settings.Settings
import java.text.DateFormat
import java.util.Date
import java.util.concurrent.atomic.AtomicBoolean
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

/**
 * Plays one game. The GLSurfaceView's thread is the game thread: once per TV
 * refresh it calls NativeEngine.drawFrame, which emulates and draws.
 *
 * The refresh comes from [vsync], not from the GL thread drawing as fast as it
 * can: that kept two finished frames waiting in line, so every button press
 * showed up two frames later. Android also hands over D-pad and stick movement
 * just before it calls [vsync], so each frame starts with the newest input.
 */
class GameActivity : Activity(), InputManager.InputDeviceListener, OnlineGame.Events {

    private lateinit var repo: GameRepository
    private lateinit var settings: Settings
    private lateinit var mapper: ControllerMapper
    private val players = PlayerSlots()
    private lateinit var glView: GLSurfaceView
    private lateinit var console: Console
    private lateinit var crc: String
    private var handle = 0L
    private var menu: AlertDialog? = null
    private val ui = Handler(Looper.getMainLooper())
    private var usualPriority = Process.THREAD_PRIORITY_DEFAULT
    private lateinit var renderer: Renderer
    private lateinit var online: OnlineGame
    private val vsync = object : Choreographer.FrameCallback {
        override fun doFrame(frameTimeNanos: Long) {
            Choreographer.getInstance().postFrameCallback(this)
            if (renderer.takeSkip()) {
                // The game and its sound go on; only this picture is left out.
                glView.queueEvent { NativeEngine.runUnseen(handle, frameTimeNanos) }
                return
            }
            renderer.frameTimeNanos = frameTimeNanos
            glView.requestRender()
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        repo = GameRepository(this)
        settings = Settings(this)
        mapper = ControllerMapper(this)

        val path = intent.getStringExtra(EXTRA_PATH) ?: return finish()
        console = Console.fromKey(intent.getStringExtra(EXTRA_CONSOLE) ?: "") ?: return finish()
        crc = intent.getStringExtra(EXTRA_CRC) ?: ""
        val start = Start.entries[intent.getIntExtra(EXTRA_START, Start.TITLE_SCREEN.ordinal)]
        @Suppress("DEPRECATION")
        val seat = intent.getSerializableExtra(EXTRA_SEAT) as Seat?

        val core = repo.corePath(console)
        if (!core.exists()) {
            showErrorAndClose(
                "The ${console.label} emulator core isn't installed.\n\n" +
                    "Build it with scripts/build-cores, then reinstall the app.",
            )
            return
        }

        @Suppress("DEPRECATION")
        val refresh = windowManager.defaultDisplay.refreshRate
        handle = NativeEngine.open(
            core.absolutePath, path, repo.systemDir.absolutePath, repo.saveDir.absolutePath,
            repo.cacheDir.absolutePath, coreOptions(console), refresh, settings.runahead,
        )
        if (handle == 0L) {
            showErrorAndClose("This game couldn't be started.\n\n${NativeEngine.lastError()}")
            return
        }
        applyScreenSettings()
        if (start == Start.CONTINUE) {
            val result = NativeEngine.loadSlot(handle, 0)
            if (result.startsWith("OK:")) toast(result.removePrefix("OK:"))
        }

        renderer = Renderer(handle)
        glView = GLSurfaceView(this).apply {
            setEGLContextClientVersion(2)
            setEGLConfigChooser(8, 8, 8, 0, 0, 0)  // no depth buffer: a flat picture needs none
            preserveEGLContextOnPause = true
            // The TV hardware enlarges this to full size for free. Filling 1080p itself
            // takes the stick's GPU so long that every picture arrives a refresh later.
            holder.setFixedSize(PICTURE_WIDTH, PICTURE_HEIGHT)
            setRenderer(renderer)
            renderMode = GLSurfaceView.RENDERMODE_WHEN_DIRTY  // when vsync asks
        }
        setContentView(glView)
        val notice = layoutInflater.inflate(R.layout.notice, null) as TextView
        addContentView(
            notice,
            FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.CENTER,
            ),
        )
        hideSystemBars()
        online = OnlineGame(this, handle, RoomGame(crc, console.key, title()), notice, this)
        if (seat != null) online.join(seat) else if (start == Start.ONLINE) online.invite()
        (getSystemService(Context.INPUT_SERVICE) as InputManager).registerInputDeviceListener(this, ui)
    }

    override fun onResume() {
        super.onResume()
        if (handle == 0L) return
        glView.onResume()
        // This thread starts every frame; at its usual priority it waited up to 5 ms for others.
        usualPriority = Process.getThreadPriority(Process.myTid())
        Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO)
        Choreographer.getInstance().postFrameCallback(vsync)
        NativeEngine.startAudio(handle)
        goOn()
    }

    /** Lets the game run, unless something is still open on top of it. */
    private fun goOn() =
        NativeEngine.setPaused(handle, menu != null || submenuOpen || online.isConnecting || isFinishing)

    override fun onPause() {
        if (handle != 0L) {
            Choreographer.getInstance().removeFrameCallback(vsync)
            NativeEngine.setPaused(handle, true)  // also writes an auto save
            NativeEngine.stopAudio(handle)
            glView.onPause()  // returns once the GL thread has stopped drawing
            Process.setThreadPriority(usualPriority)
        }
        super.onPause()
    }

    override fun onDestroy() {
        (getSystemService(Context.INPUT_SERVICE) as InputManager).unregisterInputDeviceListener(this)
        ui.removeCallbacksAndMessages(null)
        menu?.dismiss()
        if (handle != 0L) {
            online.leave()
            NativeEngine.close(handle)  // saves, then unloads the core
            handle = 0L
        }
        super.onDestroy()
    }

    // ---- input -----------------------------------------------------------------

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (handle == 0L) return super.dispatchKeyEvent(event)
        val device = event.device
        val down = event.action == KeyEvent.ACTION_DOWN

        if (!PlayerSlots.isGameController(device)) {
            // Fire TV remote: Back or Menu opens the pause menu.
            if (down && event.repeatCount == 0 && ControllerMapper.isMenuKey(event.keyCode)) {
                openMenuAfterKey()
                return true
            }
            return super.dispatchKeyEvent(event)
        }

        val port = players.slotFor(device!!) ?: return true  // a third controller is ignored
        val keyCode = ControllerMapper.keyCodeOf(event)
        if (ControllerMapper.isMenuKey(keyCode)) {
            if (down && event.repeatCount == 0) openMenuAfterKey()
            return true
        }
        if (event.repeatCount > 0) return true
        if (mapper.onKey(port, device, keyCode, down)) {
            val mask = mapper.mask(port)
            // START + SELECT together also opens the menu, for pads without a Home button.
            if (mask and (RetroPad.START or RetroPad.SELECT) == (RetroPad.START or RetroPad.SELECT)) {
                mapper.clear(port)
                NativeEngine.setButtons(handle, port, 0)
                openMenuAfterKey()
            } else {
                NativeEngine.setButtons(handle, port, mask)
            }
        }
        return true
    }

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        val device = event.device
        if (handle == 0L || !PlayerSlots.isGameController(device)) return super.dispatchGenericMotionEvent(event)
        val port = players.slotFor(device!!) ?: return true
        mapper.onMotion(port, event)
        NativeEngine.setButtons(handle, port, mapper.mask(port))
        return true
    }

    override fun onInputDeviceAdded(deviceId: Int) {}
    override fun onInputDeviceChanged(deviceId: Int) {}

    override fun onInputDeviceRemoved(deviceId: Int) {
        val port = players.slotOfDeviceId(deviceId) ?: return
        players.deviceDisconnected(deviceId)
        mapper.clear(port)
        if (handle != 0L) NativeEngine.setButtons(handle, port, 0)
        toast("Player ${port + 1}'s controller disconnected")
        openMenu()  // pauses for everyone, and auto-saves
    }

    // ---- pause menu ---------------------------------------------------------------

    /** Android may never give the keys to a window that is opened while it still handles a key. */
    private fun openMenuAfterKey() {
        ui.post(::openMenu)
    }

    private fun openMenu() {
        if (menu != null || handle == 0L || online.isConnecting) return
        NativeEngine.setPaused(handle, true)
        val lines = menuLines()
        val ping = online.status?.roundTripMs?.let { " — online, $it ms" } ?: ""
        menu = dialog()
            .setTitle(title() + ping)
            .setItems(lines.map { it.first }.toTypedArray()) { _, which -> lines[which].second() }
            .setOnDismissListener {
                menu = null
                if (handle != 0L) goOn()
            }
            .create()
            .also { gamepadFriendly(it) }
        menu?.show()
    }

    /** What the pause menu offers, and what each line does. The game of a guest is the host's. */
    private fun menuLines(): List<Pair<String, () -> Unit>> = buildList {
        val together = online.isPlaying
        add("Resume" to {})
        if (!online.isGuest) {
            add("Save game" to { chooseSlot(save = true) })
            add("Load game" to { chooseSlot(save = false) })
        }
        add("Screen size: ${settings.screenMode(console, crc).label}" to ::chooseScreenMode)
        if (!together) {
            if (intent.getBooleanExtra(EXTRA_CAN_BE_ONLINE, false)) {
                add(getString(R.string.play_online) to { online.invite() })
            }
            add("Run-ahead: ${if (settings.runahead) "On" else "Off"}" to {
                settings.runahead = !settings.runahead
                NativeEngine.setRunahead(handle, settings.runahead)
            })
            add("Swap players" to {
                players.swap()
                mapper.swapPlayers()
                toast("Players swapped")
            })
        }
        if (!online.isGuest) {
            add("Restart game" to { NativeEngine.reset(handle) })
            if (together) add("Play on alone" to { online.leave() })
        }
        add("Quit" to ::finish)
    }

    private var submenuOpen = false

    private fun chooseSlot(save: Boolean) {
        val info = NativeEngine.slotInfo(handle).lineSequence().filter { it.isNotBlank() }.map { it.split('\t') }
            .associate { it[0].toInt() to (if (it[1] == "1") it[2].toLong() else 0L) }
        val slots = if (save) (1..4).toList() else (0..4).toList()
        val labels = slots.map { slot ->
            val name = if (slot == 0) "Auto save" else "Slot $slot"
            val at = info[slot] ?: 0L
            if (at > 0) "$name — ${DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT).format(Date(at))}"
            else "$name — empty"
        }.toTypedArray()
        submenuOpen = true
        dialog()
            .setTitle(if (save) "Save to" else "Load from")
            .setItems(labels) { _, which -> if (save) saveTo(slots[which]) else loadFrom(slots[which]) }
            .setOnDismissListener {
                submenuOpen = false
                goOn()
            }
            .create().also { gamepadFriendly(it) }.show()
    }

    private fun saveTo(slot: Int) {
        val h = handle
        Thread {
            val error = NativeEngine.saveSlot(h, slot)
            runOnUiThread { toast(error ?: "Saved to slot $slot") }
        }.start()
    }

    private fun loadFrom(slot: Int) {
        val result = NativeEngine.loadSlot(handle, slot)
        when {
            result == "OK" -> toast("Loaded")
            result.startsWith("OK:") -> toast(result.removePrefix("OK:"))
            else -> toast(result.removePrefix("ERR:"))
        }
    }

    private fun chooseScreenMode() {
        val modes = ScreenMode.entries
        val labels = (listOf("Use default") + modes.map { it.label }).toTypedArray()
        val current = settings.gameScreenMode(crc)
        val checked = if (current == null) 0 else modes.indexOf(current) + 1
        submenuOpen = true
        dialog()
            .setTitle("Screen size for this game")
            .setSingleChoiceItems(labels, checked) { d, which ->
                settings.setGameScreenMode(crc, if (which == 0) null else modes[which - 1])
                applyScreenSettings()  // changes live behind the menu
                d.dismiss()
            }
            .setOnDismissListener {
                submenuOpen = false
                goOn()
            }
            .create().also { gamepadFriendly(it) }.show()
    }

    // ---- online play ----------------------------------------------------------------

    override fun onConnected() {
        toast(getString(if (online.isGuest) R.string.online_player_2 else R.string.online_player_1))
        goOn()
    }

    override fun onGaveUp() {
        if (online.isGuest) finish() else goOn()
    }

    override fun onEnded(why: String) {
        if (online.isGuest) return showErrorAndClose(why, title())
        toast(getString(R.string.online_play_on, why))
        if (!submenuOpen) openMenu()  // so the game doesn't go on without anybody
    }

    // ---- helpers --------------------------------------------------------------------

    private fun applyScreenSettings() {
        NativeEngine.setScreen(
            handle, settings.screenMode(console, crc).id, settings.crisp, settings.fitPercent, settings.zoomShift,
        )
    }

    /**
     * Per-console core settings, as "key=value". Empty means each core's own
     * defaults. Add entries here once tested on the stick; the keys are listed
     * in each core's source (look for RETRO_ENVIRONMENT_SET_VARIABLES).
     */
    @Suppress("UNUSED_PARAMETER")
    private fun coreOptions(console: Console): Array<String> = emptyArray()

    private fun dialog() = AlertDialog.Builder(this, R.style.Theme_Khel_Dialog)

    /** Lets a controller's A (confirm) and B (back) buttons work in dialogs. */
    private fun gamepadFriendly(d: AlertDialog) {
        d.setOnKeyListener { _, keyCode, event ->
            if (event.action != KeyEvent.ACTION_UP) return@setOnKeyListener keyCode == KeyEvent.KEYCODE_BUTTON_A ||
                keyCode == KeyEvent.KEYCODE_BUTTON_B
            when (keyCode) {
                KeyEvent.KEYCODE_BUTTON_A -> {
                    val list = d.listView
                    val pos = list?.selectedItemPosition ?: -1
                    if (list != null && pos >= 0) list.performItemClick(list.selectedView, pos, list.getItemIdAtPosition(pos))
                    true
                }
                KeyEvent.KEYCODE_BUTTON_B -> {
                    d.cancel()
                    true
                }
                else -> false
            }
        }
    }

    private fun title() = intent.getStringExtra(EXTRA_TITLE) ?: "Paused"

    private fun showErrorAndClose(message: String, title: String = "Can't play") {
        dialog().setTitle(title).setMessage(message)
            .setPositiveButton("OK") { _, _ -> finish() }
            .setOnCancelListener { finish() }
            .show()
            .getButton(AlertDialog.BUTTON_POSITIVE).requestFocus()  // or the first press only does this
    }

    private fun toast(text: String) =
        Toast.makeText(this, text, if (text.length > 30) Toast.LENGTH_LONG else Toast.LENGTH_SHORT).show()

    @Suppress("DEPRECATION")
    private fun hideSystemBars() {
        window.decorView.systemUiVisibility = View.SYSTEM_UI_FLAG_FULLSCREEN or
            View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
    }

    /** Runs on the GL thread. */
    private class Renderer(private val handle: Long) : GLSurfaceView.Renderer {
        /** The vsync being drawn; set by the UI thread. */
        @Volatile var frameTimeNanos = System.nanoTime()

        private val skip = AtomicBoolean(false)

        /** True once when the engine asked to leave out one picture. */
        fun takeSkip(): Boolean = skip.getAndSet(false)

        override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
            // This thread makes the sound as well as the picture. At display priority it sometimes
            // waited 4-7 ms for other apps' threads, and then the picture came a refresh late.
            Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO)
            NativeEngine.surfaceCreated(handle)
        }

        override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) =
            NativeEngine.surfaceChanged(handle, width, height)
        override fun onDrawFrame(gl: GL10?) {
            if (NativeEngine.drawFrame(handle, frameTimeNanos)) skip.set(true)
        }
    }

    companion object {
        private const val PICTURE_WIDTH = 1280
        private const val PICTURE_HEIGHT = 720

        private const val EXTRA_PATH = "path"
        private const val EXTRA_CONSOLE = "console"
        private const val EXTRA_CRC = "crc"
        private const val EXTRA_TITLE = "title"
        private const val EXTRA_START = "start"
        private const val EXTRA_CAN_BE_ONLINE = "canBeOnline"
        private const val EXTRA_SEAT = "seat"

        fun intent(context: Context, game: Game, start: Start): Intent =
            Intent(context, GameActivity::class.java)
                .putExtra(EXTRA_PATH, game.path)
                .putExtra(EXTRA_CONSOLE, game.console.key)
                .putExtra(EXTRA_CRC, game.crc)
                .putExtra(EXTRA_TITLE, game.title)
                .putExtra(EXTRA_START, start.ordinal)
                .putExtra(EXTRA_CAN_BE_ONLINE, Rooms.canPlay(game))

        /** For the friend who typed the code. */
        fun joinIntent(context: Context, game: Game, seat: Seat): Intent =
            intent(context, game, Start.TITLE_SCREEN).putExtra(EXTRA_SEAT, seat)
    }
}
