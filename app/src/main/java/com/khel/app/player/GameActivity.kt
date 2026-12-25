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
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.widget.Toast
import com.khel.app.NativeEngine
import com.khel.app.data.Console
import com.khel.app.data.GameRepository
import com.khel.app.input.BluetoothWaker
import com.khel.app.input.ControllerMapper
import com.khel.app.input.PlayerSlots
import com.khel.app.input.RetroPad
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
class GameActivity : Activity(), InputManager.InputDeviceListener {

    private lateinit var repo: GameRepository
    private lateinit var settings: Settings
    private lateinit var mapper: ControllerMapper
    private val players = PlayerSlots()
    private lateinit var bluetoothWaker: BluetoothWaker
    private lateinit var glView: GLSurfaceView
    private lateinit var console: Console
    private lateinit var crc: String
    private var handle = 0L
    private var menu: AlertDialog? = null
    private val ui = Handler(Looper.getMainLooper())
    private var usualPriority = Process.THREAD_PRIORITY_DEFAULT
    private lateinit var renderer: Renderer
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
        bluetoothWaker = BluetoothWaker(this)

        val path = intent.getStringExtra(EXTRA_PATH) ?: return finish()
        console = Console.fromKey(intent.getStringExtra(EXTRA_CONSOLE) ?: "") ?: return finish()
        crc = intent.getStringExtra(EXTRA_CRC) ?: ""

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
        if (intent.getBooleanExtra(EXTRA_RESUME, false)) {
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
        hideSystemBars()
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
        bluetoothWaker.start()
        if (menu == null) NativeEngine.setPaused(handle, false)
    }

    override fun onPause() {
        if (handle != 0L) {
            bluetoothWaker.stop()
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
        menu?.dismiss()
        if (handle != 0L) {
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
                openMenu()
                return true
            }
            return super.dispatchKeyEvent(event)
        }

        val port = players.slotFor(device!!) ?: return true  // a third controller is ignored
        val keyCode = ControllerMapper.keyCodeOf(event)
        if (ControllerMapper.isMenuKey(keyCode)) {
            if (down && event.repeatCount == 0) openMenu()
            return true
        }
        if (event.repeatCount > 0) return true
        if (mapper.onKey(port, device, keyCode, down)) {
            val mask = mapper.mask(port)
            // START + SELECT together also opens the menu, for pads without a Home button.
            if (mask and (RetroPad.START or RetroPad.SELECT) == (RetroPad.START or RetroPad.SELECT)) {
                mapper.clear(port)
                NativeEngine.setButtons(handle, port, 0)
                openMenu()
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

    private fun openMenu() {
        if (menu != null || handle == 0L) return
        NativeEngine.setPaused(handle, true)
        val mode = settings.screenMode(console, crc)
        val items = arrayOf(
            "Resume",
            "Save game",
            "Load game",
            "Screen size: ${mode.label}",
            "Run-ahead: ${if (settings.runahead) "On" else "Off"}",
            "Swap players",
            "Restart game",
            "Quit",
        )
        menu = dialog()
            .setTitle(intent.getStringExtra(EXTRA_TITLE) ?: "Paused")
            .setItems(items) { _, which ->
                when (which) {
                    1 -> chooseSlot(save = true)
                    2 -> chooseSlot(save = false)
                    3 -> chooseScreenMode()
                    4 -> {
                        settings.runahead = !settings.runahead
                        NativeEngine.setRunahead(handle, settings.runahead)
                    }
                    5 -> {
                        players.swap()
                        mapper.swapPlayers()
                        toast("Players swapped")
                    }
                    6 -> NativeEngine.reset(handle)
                    7 -> finish()
                }
            }
            .setOnDismissListener {
                menu = null
                if (!isFinishing && handle != 0L && !submenuOpen) NativeEngine.setPaused(handle, false)
            }
            .create()
            .also { gamepadFriendly(it) }
        menu?.show()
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
                if (menu == null && !isFinishing) NativeEngine.setPaused(handle, false)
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
                if (menu == null && !isFinishing) NativeEngine.setPaused(handle, false)
            }
            .create().also { gamepadFriendly(it) }.show()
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

    private fun dialog() = AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)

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

    private fun showErrorAndClose(message: String) {
        dialog().setTitle("Can't play").setMessage(message)
            .setPositiveButton("OK") { _, _ -> finish() }
            .setOnCancelListener { finish() }
            .show()
    }

    private fun toast(text: String) = Toast.makeText(this, text, Toast.LENGTH_SHORT).show()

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

        const val EXTRA_PATH = "path"
        const val EXTRA_CONSOLE = "console"
        const val EXTRA_CRC = "crc"
        const val EXTRA_TITLE = "title"
        const val EXTRA_RESUME = "resume"

        fun intent(context: Context, path: String, console: Console, crc: String, title: String, resume: Boolean) =
            Intent(context, GameActivity::class.java)
                .putExtra(EXTRA_PATH, path)
                .putExtra(EXTRA_CONSOLE, console.key)
                .putExtra(EXTRA_CRC, crc)
                .putExtra(EXTRA_TITLE, title)
                .putExtra(EXTRA_RESUME, resume)
    }
}
