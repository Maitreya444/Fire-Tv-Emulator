package com.khel.app

import android.Manifest
import android.app.Activity
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.os.FileObserver
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.text.format.DateUtils
import android.view.KeyEvent
import android.view.View
import android.widget.ImageView
import android.widget.TextView
import androidx.leanback.widget.VerticalGridView
import com.khel.app.data.Game
import com.khel.app.data.GameRepository
import com.khel.app.input.ControllerMapper
import com.khel.app.input.PlayerSlots
import com.khel.app.library.GameSearch
import com.khel.app.library.Library
import com.khel.app.library.Page
import com.khel.app.library.PictureLoader
import com.khel.app.library.PlaySheet
import com.khel.app.library.SearchScreen
import com.khel.app.library.ShelfAdapter
import com.khel.app.library.Start
import com.khel.app.library.TabBar
import com.khel.app.library.alignAtStart
import com.khel.app.menu.MenuView
import com.khel.app.online.OnlineScreen
import com.khel.app.online.Rooms
import com.khel.app.player.GameActivity
import com.khel.app.settings.Settings
import com.khel.app.settings.SettingsMenu
import java.io.File

/**
 * The library: a tab for search, playing with a friend, each console and genres, the game you are
 * on in large, and below it the shelves. Which games go where is decided by [Library].
 */
class MainActivity : Activity() {

    private lateinit var repo: GameRepository
    private lateinit var tabs: TabBar
    private lateinit var shelves: VerticalGridView
    private lateinit var shelfAdapter: ShelfAdapter
    private lateinit var picture: ImageView
    private lateinit var searchScreen: SearchScreen
    private lateinit var onlineScreen: OnlineScreen
    private lateinit var settingsScreen: MenuView
    private val pictures = PictureLoader()
    private val ui = Handler(Looper.getMainLooper())

    private var games: List<Game> = emptyList()
    private var isLooking = false
    private var search = GameSearch(emptyList())
    private var lastPlayed: Map<String, Long> = emptyMap()
    private var library = library()  // needs the ones above
    private var openPage: Page? = null
    private var shown: Game? = null
    private var savesWatcher: FileObserver? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)
        repo = GameRepository(this)
        tabs = findViewById(R.id.tabs)
        picture = findViewById(R.id.picture)
        shelves = findViewById(R.id.shelves)
        shelfAdapter = ShelfAdapter(pictures, ::showGame, ::play)
        shelves.alignAtStart(0)
        shelves.adapter = shelfAdapter
        searchScreen = findViewById(R.id.search)
        searchScreen.setUp(pictures, ::facts, ::play)
        onlineScreen = findViewById(R.id.online)
        onlineScreen.setUp { game, seat -> startActivity(GameActivity.joinIntent(this, game, seat)) }
        settingsScreen = findViewById(R.id.settings)
        val settings = SettingsMenu(this, Settings(this), gameCount = { games.size.takeUnless { isLooking } }, ::lookForGames)
        settingsScreen.setUp(pictures, settings::lines)

        if (Build.VERSION.SDK_INT <= Build.VERSION_CODES.P &&
            checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) != PackageManager.PERMISSION_GRANTED
        ) {
            requestPermissions(
                arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE), 1,
            )
        } else {
            lookForGames()
        }
    }

    override fun onResume() {
        super.onResume()
        refresh()
        // A game just left is still being saved. Its save is renamed into place when it's complete.
        savesWatcher = object : FileObserver(repo.saveDir.path, MOVED_TO) {
            override fun onEvent(event: Int, path: String?) {
                if (path?.endsWith(GameRepository.AUTO_SAVE) == true) ui.post(::refresh)
            }
        }.also { it.startWatching() }
    }

    override fun onPause() {
        savesWatcher?.stopWatching()
        savesWatcher = null
        super.onPause()
    }

    override fun onDestroy() {
        onlineScreen.close()
        ui.removeCallbacksAndMessages(null)
        pictures.close()
        super.onDestroy()
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, results: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, results)
        lookForGames()
    }

    // ---- games and pages -------------------------------------------------------

    private fun lookForGames() {
        if (isLooking) return
        isLooking = true
        if (games.isEmpty()) showText(getString(R.string.looking), "", "")
        Thread {
            // Slow, so not on the UI thread.
            val found = repo.scan()
            val search = GameSearch(found)
            runOnUiThread { if (!isDestroyed) setGames(found, search) }
        }.start()
    }

    private fun library() = Library(games, lastPlayed, Rooms.exist)

    private fun setGames(found: List<Game>, search: GameSearch) {
        isLooking = false
        games = found
        this.search = search
        lastPlayed = repo.lastPlayed()
        library = library()
        shelves.visibility = if (found.isEmpty()) View.INVISIBLE else View.VISIBLE  // so you can't get lost in it
        if (found.isEmpty()) {
            shown = null
            picture.setImageBitmap(null)
            showText(getString(R.string.no_games), getString(R.string.no_games_hint, repo.sharedGamesDir), "")
        }
        if (openPage == Page.Settings) {
            // Whoever asked for this stays here, and sees how many there are.
            val wasInTabs = tabs.hasFocus()
            makeTabs()
            if (wasInTabs) tabs.requestFocus()
            settingsScreen.refresh()
            return
        }
        openPage = null
        makeTabs()
        open(Page.Home)
        if (found.isEmpty()) tabs.requestFocus() else shelves.requestFocus()
    }

    private fun makeTabs() {
        tabs.removeAllViews()
        for (page in library.pages) {
            addTab(page.label) { open(page); focusContents() }.apply {
                tag = page
                isSelected = page == openPage
                if (page == Page.Search) showAsIcon(R.drawable.ic_search)
                if (page == Page.Online) showAsIcon(R.drawable.ic_friends)
                // Moving onto a tab opens it, but not every tab you pass on the way.
                setOnFocusChangeListener { _, focused ->
                    ui.removeCallbacksAndMessages(OPEN_PAGE)
                    if (focused) ui.postAtTime({ open(page) }, OPEN_PAGE, SystemClock.uptimeMillis() + SETTLE_MS)
                }
            }
        }
    }

    private fun TextView.showAsIcon(icon: Int) {
        contentDescription = text
        text = ""
        setCompoundDrawablesRelativeWithIntrinsicBounds(icon, 0, 0, 0)
        setPaddingRelative(paddingStart, 0, paddingStart, 0)
    }

    private fun addTab(label: String, onClick: () -> Unit): TextView {
        val tab = layoutInflater.inflate(R.layout.tab, tabs, false) as TextView
        tab.text = label
        tab.setOnClickListener { onClick() }
        tabs.addView(tab)
        return tab
    }

    private fun open(page: Page) {
        if (page == openPage) return
        openPage = page
        for (i in 0 until tabs.childCount) tabs.getChildAt(i).run { isSelected = tag == page }
        showPage(page)
        onlineScreen.close()
        if (page == Page.Search) {
            val today = System.currentTimeMillis() / DateUtils.DAY_IN_MILLIS
            return searchScreen.open(search, search.youMayLike(lastPlayed, seed = today))
        }
        if (page == Page.Online) return onlineScreen.open(games)
        if (page == Page.Settings) return settingsScreen.open()
        val contents = library.shelves(page)
        shelfAdapter.show(contents, keepPlaces = false)
        shelves.selectedPosition = 0
        contents.firstOrNull()?.games?.firstOrNull()?.let(::showGame)
    }

    /** Some pages have a screen that takes the place of the shelves and of the game above them. */
    private fun showPage(page: Page) {
        val views = mapOf(R.id.search to Page.Search, R.id.online to Page.Online, R.id.settings to Page.Settings)
        for ((id, its) in views) findViewById<View>(id).visibility = if (page == its) View.VISIBLE else View.GONE
        for (id in listOf(R.id.pictureArea, R.id.shelvesArea)) {
            findViewById<View>(id).visibility = if (page in views.values) View.GONE else View.VISIBLE
        }
    }

    private fun focusContents() {
        when (openPage) {
            Page.Search -> searchScreen.focusKeys()
            Page.Online -> onlineScreen.focusKeys()
            Page.Settings -> settingsScreen.focusLines()
            else -> shelves.requestFocus()
        }
    }

    /** Playing a game changes which ones were played last. */
    private fun refresh() {
        val page = openPage ?: return
        val now = repo.lastPlayed()
        if (now == lastPlayed) return
        lastPlayed = now
        library = library()
        if (page == Page.Search || page == Page.Online || page == Page.Settings) return  // no shelves; what you typed stays
        val shelf = shelfAdapter.shelves.getOrNull(shelves.selectedPosition)?.title
        val contents = library.shelves(page)
        shelfAdapter.show(contents, keepPlaces = true)
        shelves.selectedPosition = contents.indexOfFirst { it.title == shelf }.coerceAtLeast(0)
        shown?.let(::showGame)
    }

    // ---- the game you are on ---------------------------------------------------

    private fun showGame(game: Game) {
        val played = lastPlayed[game.crc]
        val hint = if (played == null) getString(R.string.press_a) else getString(R.string.press_a_continue, ago(played))
        showText(game.title, facts(game), hint)
        if (game == shown) return
        shown = game
        // Not for every game you pass on the way.
        ui.removeCallbacksAndMessages(SHOW_PICTURE)
        picture.animate().cancel()
        picture.alpha = 0f
        ui.postAtTime({
            pictures.show(picture, game.coverPath?.let(::File), picture.width) {
                picture.animate().alpha(1f).setDuration(FADE_MS)
            }
        }, SHOW_PICTURE, SystemClock.uptimeMillis() + SETTLE_MS)
    }

    private fun showText(title: String, facts: String, hint: String) {
        findViewById<TextView>(R.id.title).text = title
        findViewById<TextView>(R.id.facts).text = facts
        findViewById<TextView>(R.id.hint).text = hint
    }

    private fun facts(game: Game): String {
        val info = game.info
        val players = when (info.players) {
            0 -> null
            1 -> "1 player"
            else -> "1–${info.players} players"
        }
        val year = info.year.takeIf { it > 0 }?.toString()
        return listOfNotNull(game.console.label, year, info.genre?.label, players, info.developer.ifEmpty { null })
            .joinToString("  ·  ")
    }

    private fun ago(time: Long): CharSequence {
        val now = System.currentTimeMillis()
        if (now - time < DateUtils.MINUTE_IN_MILLIS) return "just now"
        return DateUtils.getRelativeTimeSpanString(time, now, DateUtils.MINUTE_IN_MILLIS).toString().replaceFirstChar(Char::lowercase)
    }

    private fun play(game: Game) {
        val ways = buildSet {
            if (repo.hasAutoSave(game)) add(Start.CONTINUE)
            add(Start.TITLE_SCREEN)
            if (Rooms.canPlay(game)) add(Start.ONLINE)
        }
        val start = { way: Start -> startActivity(GameActivity.intent(this, game, way)) }
        // Nothing to choose: play.
        if (ways.size == 1) return start(ways.first())
        PlaySheet(this, game, facts(game), repo.thumbnail(game.crc, 0), pictures, ways, start).show()
    }

    // ---- keys ------------------------------------------------------------------

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        if (PlayerSlots.isGameController(event.device) &&
            ControllerMapper.keyCodeOf(event) == KeyEvent.KEYCODE_BUTTON_START
        ) {
            // START chooses what you are on, like A. Not at once: Android may never give the keys to
            // a window that is opened while it still handles a key.
            if (event.repeatCount == 0) currentFocus?.let { it.post { it.performClick() } }
            return true
        }
        if (keyCode == KeyEvent.KEYCODE_MENU) {
            if (event.repeatCount == 0 && openPage != null) {
                open(Page.Settings)
                focusContents()
            }
            return true
        }
        return super.onKeyDown(keyCode, event)
    }

    /** Back goes up to the tabs, then to Home, and only then leaves the app. */
    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        when {
            searchScreen.hasFocus() -> if (!searchScreen.goBack()) tabs.requestFocus()
            onlineScreen.hasFocus() -> tabs.requestFocus()
            settingsScreen.hasFocus() -> if (!settingsScreen.goBack()) tabs.requestFocus()
            shelves.hasFocus() -> {
                shelves.selectedPosition = 0
                tabs.requestFocus()
            }
            openPage != null && openPage != Page.Home -> {
                open(Page.Home)
                tabs.requestFocus()
            }
            else -> @Suppress("DEPRECATION") super.onBackPressed()
        }
    }

    private companion object {
        /** How long you stay on something before the slower things for it start. */
        const val SETTLE_MS = 150L
        const val FADE_MS = 200L

        // Names for waiting work, so it can be called off.
        val OPEN_PAGE = Any()
        val SHOW_PICTURE = Any()
    }
}
