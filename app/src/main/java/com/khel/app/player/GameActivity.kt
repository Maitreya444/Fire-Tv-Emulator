package com.khel.app.player

import android.app.Activity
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
import com.khel.app.menu.Choice
import com.khel.app.menu.MenuLine
import com.khel.app.menu.MessageSheet
import com.khel.app.online.OnlineGame
import com.khel.app.online.RoomGame
import com.khel.app.online.Rooms
import com.khel.app.online.Seat
import com.khel.app.settings.Settings
import com.khel.app.settings.runaheadLine
import com.khel.app.settings.screenModeChoices
import java.text.DateFormat
import java.util.Date
import java.util.concurrent.atomic.AtomicBoolean
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

/** The ways to start a game: go on where you stopped, start again, or with a friend at another TV. */
enum class Start { CONTINUE, TITLE_SCREEN, ONLINE }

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
    private var menu: PauseMenu? = null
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
        NativeEngine.setPaused(handle, menu != null || online.isConnecting || isFinishing)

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
        menu = PauseMenu(this, title(), ::menuFacts, ::menuLines).apply {
            setOnDismissListener {
                menu = null
                if (handle != 0L) goOn()
            }
            show()
        }
    }

    private fun menuFacts(): String {
        val ping = online.status?.roundTripMs?.let { getString(R.string.pause_online, it) }
        return listOfNotNull(console.label, ping ?: getString(R.string.pause_paused)).joinToString("  ·  ")
    }

    /** What the pause menu offers. The game of a guest is the host's. */
    private fun menuLines(): List<MenuLine> = buildList {
        val together = online.isPlaying
        add(MenuLine(getString(R.string.pause_resume), R.drawable.ic_play, act = closing {}))
        if (!online.isGuest) {
            add(MenuLine(getString(R.string.pause_save), R.drawable.ic_save, choices = { slots(SAVE_SLOTS, ::saveTo) }))
            val saved = savedAt().keys
            add(
                MenuLine(
                    getString(R.string.pause_load), R.drawable.ic_load,
                    about = if (saved.isEmpty()) getString(R.string.pause_nothing_saved) else null,
                    choices = { slots(saved, ::loadFrom) },
                ),
            )
        }
        add(
            MenuLine(
                getString(R.string.screen_size), R.drawable.ic_screen, getString(settings.screenMode(console, crc).label),
                getString(R.string.pause_screen_about), choices = ::screenModes,
            ),
        )
        if (!together) {
            if (intent.getBooleanExtra(EXTRA_CAN_BE_ONLINE, false)) {
                add(
                    MenuLine(
                        getString(R.string.play_online), R.drawable.ic_friends_button,
                        about = getString(R.string.pause_online_about), act = closing { online.invite() },
                    ),
                )
            }
            add(
                runaheadLine(settings) {
                    settings.runahead = it
                    NativeEngine.setRunahead(handle, it)
                },
            )
            add(
                MenuLine(
                    getString(R.string.pause_swap), R.drawable.ic_swap, about = getString(R.string.pause_swap_about),
                    act = closing {
                        players.swap()
                        mapper.swapPlayers()
                        toast(getString(R.string.pause_swapped))
                    },
                ),
            )
        }
        if (!online.isGuest) {
            add(MenuLine(getString(R.string.pause_restart), R.drawable.ic_restart, act = closing { NativeEngine.reset(handle) }))
            if (together) add(MenuLine(getString(R.string.pause_alone), R.drawable.ic_alone, act = closing { online.leave() }))
        }
        add(MenuLine(getString(R.string.pause_quit), R.drawable.ic_quit, act = closing(::finish)))
    }

    /** Does something and goes back to the game. In this order: some of it keeps the game paused. */
    private fun closing(act: () -> Unit): () -> Unit = {
        act()
        menu?.dismiss()
    }

    /** When each slot was saved. Those without a saved game aren't in it. */
    private fun savedAt(): Map<Int, Long> =
        NativeEngine.slotInfo(handle).lineSequence().filter { it.isNotBlank() }.map { it.split('\t') }
            .filter { it[1] == "1" }.associate { it[0].toInt() to it[2].toLong() }

    private fun slots(which: Iterable<Int>, choose: (Int) -> Unit): List<Choice> {
        val savedAt = savedAt()
        return which.map { slot ->
            Choice(
                if (slot == 0) getString(R.string.slot_auto) else getString(R.string.slot, slot),
                savedAt[slot]?.let { DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(it)) }
                    ?: getString(R.string.slot_empty),
                picture = repo.thumbnail(crc, slot),
                choose = closing { choose(slot) },
            )
        }
    }

    private fun saveTo(slot: Int) {
        val h = handle
        Thread {
            val error = NativeEngine.saveSlot(h, slot)
            runOnUiThread { toast(error ?: getString(R.string.pause_saved, slot)) }
        }.start()
    }

    private fun loadFrom(slot: Int) {
        val result = NativeEngine.loadSlot(handle, slot)
        when {
            result == "OK" -> toast(getString(R.string.pause_loaded))
            result.startsWith("OK:") -> toast(result.removePrefix("OK:"))
            else -> toast(result.removePrefix("ERR:"))
        }
    }

    /** The menu stays open, and the game behind it changes at once. */
    private fun screenModes(): List<Choice> =
        screenModeChoices(settings.gameScreenMode(crc), settings.usualScreenMode(console)) {
            settings.setGameScreenMode(crc, it)
            applyScreenSettings()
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
        // So the game doesn't go on without anybody. A menu that is open now offers other things.
        menu?.refresh() ?: openMenu()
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

    private fun title() = intent.getStringExtra(EXTRA_TITLE) ?: "Paused"

    private fun showErrorAndClose(message: String, title: String = getString(R.string.cant_play)) =
        MessageSheet(this, title, message, ::finish).show()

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
        private val SAVE_SLOTS = 1..4  // 0 is the auto save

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
