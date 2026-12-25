package com.khel.app

import android.Manifest
import android.app.Activity
import android.app.AlertDialog
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.view.KeyEvent
import android.widget.ListView
import android.widget.TextView
import com.khel.app.data.Console
import com.khel.app.data.Game
import com.khel.app.data.GameRepository
import com.khel.app.input.ControllerMapper
import com.khel.app.input.PlayerSlots
import com.khel.app.player.GameActivity
import com.khel.app.settings.ScreenMode
import com.khel.app.settings.Settings
import com.khel.app.tools.ControllerTestActivity

/**
 * A plain game list for testing the backend. The Look 3 arcade-grid library
 * replaces this screen in the next milestone; everything it calls stays.
 */
class MainActivity : Activity() {

    private lateinit var repo: GameRepository
    private lateinit var settings: Settings
    private lateinit var list: ListView
    private lateinit var status: TextView
    private var games: List<Game> = emptyList()
    private var adapter: GameListAdapter? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)
        repo = GameRepository(this)
        settings = Settings(this)
        list = findViewById(R.id.games)
        status = findViewById(R.id.status)
        findViewById<TextView>(R.id.engineVersion).text = "Engine ${NativeEngine.engineVersion()}"
        list.setOnItemClickListener { _, _, position, _ -> onRow(position) }

        if (Build.VERSION.SDK_INT <= Build.VERSION_CODES.P &&
            checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) != PackageManager.PERMISSION_GRANTED
        ) {
            requestPermissions(
                arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE), 1,
            )
        } else {
            rescan()
        }
    }

    override fun onResume() {
        super.onResume()
        adapter?.notifyDataSetChanged()  // a game just played may have a new screenshot
    }

    override fun onDestroy() {
        adapter?.close()
        super.onDestroy()
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, results: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, results)
        rescan()
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        if (PlayerSlots.isGameController(event.device) &&
            ControllerMapper.keyCodeOf(event) == KeyEvent.KEYCODE_BUTTON_START
        ) {
            // START opens the highlighted row, like A.
            if (event.repeatCount == 0 && list.selectedItemPosition >= 0) onRow(list.selectedItemPosition)
            return true
        }
        if (keyCode == KeyEvent.KEYCODE_MENU) {
            openSettings()
            return true
        }
        return super.onKeyDown(keyCode, event)
    }

    private fun rescan() {
        status.text = "Looking for games…"
        Thread {
            val found = repo.scan()  // reads files: keep it off the UI thread
            runOnUiThread { show(found) }
        }.start()
    }

    private fun show(found: List<Game>) {
        games = found
        adapter?.close()
        adapter = GameListAdapter(repo, listOf("Settings", "Controller test", "Rescan"), found)
        list.adapter = adapter
        list.requestFocus()
        status.text = if (found.isEmpty()) {
            "No games yet. Put them in ${repo.sharedGamesDir}\nor ${repo.appGamesDir}"
        } else {
            "${found.size} games"
        }
    }

    private fun onRow(position: Int) {
        when (position) {
            0 -> openSettings()
            1 -> startActivity(android.content.Intent(this, ControllerTestActivity::class.java))
            2 -> rescan()
            else -> play(games[position - 3])
        }
    }

    private fun play(game: Game) {
        if (!repo.hasAutoSave(game)) {
            launch(game, resume = false)
            return
        }
        dialog().setTitle(game.title)
            .setItems(arrayOf("Continue", "Start over")) { _, which -> launch(game, resume = which == 0) }
            .show()
    }

    private fun launch(game: Game, resume: Boolean) {
        startActivity(GameActivity.intent(this, game.path, game.console, game.crc, game.title, resume))
    }

    private fun openSettings() {
        val items = arrayOf(
            "Screen size, all games: ${settings.defaultScreenMode().label}",
            "Screen size per console…",
            "Sharpness: ${if (settings.crisp) "Crisp" else "Smooth"}",
            "Fit to TV: ${settings.fitPercent.toInt()}%",
            "Run-ahead: ${if (settings.runahead) "On" else "Off"}",
        )
        dialog().setTitle("Settings").setItems(items) { _, which ->
            when (which) {
                0 -> pickMode("All games", settings.defaultScreenMode(), allowDefault = false) {
                    settings.setDefaultScreenMode(it)
                }
                1 -> pickConsole()
                2 -> settings.crisp = !settings.crisp
                3 -> settings.fitPercent = if (settings.fitPercent <= 90f) 100f else settings.fitPercent - 2f
                4 -> settings.runahead = !settings.runahead
            }
            if (which >= 2) openSettings()  // show the new value
        }.show()
    }

    private fun pickConsole() {
        val consoles = Console.entries
        val labels = consoles.map { c ->
            "${c.label}: ${settings.consoleScreenMode(c)?.label ?: "Use default"}"
        }.toTypedArray()
        dialog().setTitle("Screen size per console").setItems(labels) { _, which ->
            val c = consoles[which]
            pickMode(c.label, settings.consoleScreenMode(c), allowDefault = true) { settings.setConsoleScreenMode(c, it) }
        }.show()
    }

    private fun pickMode(title: String, current: ScreenMode?, allowDefault: Boolean, done: (ScreenMode?) -> Unit) {
        val modes = ScreenMode.entries
        val labels = (if (allowDefault) listOf("Use default") else emptyList()) + modes.map { it.label }
        val offset = if (allowDefault) 1 else 0
        val checked = if (current == null) 0 else modes.indexOf(current) + offset
        dialog().setTitle(title).setSingleChoiceItems(labels.toTypedArray(), checked) { d, which ->
            done(if (allowDefault && which == 0) null else modes[which - offset])
            d.dismiss()
        }.show()
    }

    private fun dialog() = AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
}
