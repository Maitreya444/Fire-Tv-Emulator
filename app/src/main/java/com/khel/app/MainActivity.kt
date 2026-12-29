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
import android.widget.TextView
import com.khel.app.data.Card
import com.khel.app.data.Game
import com.khel.app.data.GameRepository
import com.khel.app.input.ControllerMapper
import com.khel.app.input.PlayerSlots
import com.khel.app.library.GameSearch
import com.khel.app.library.GameSheet
import com.khel.app.library.Library
import com.khel.app.library.Mark
import com.khel.app.library.MyGamesScreen
import com.khel.app.library.Page
import com.khel.app.library.PictureLoader
import com.khel.app.library.SearchScreen
import com.khel.app.library.Showcase
import com.khel.app.library.TabBar
import com.khel.app.library.factsOf
import com.khel.app.library.sizeText
import com.khel.app.library.together
import com.khel.app.menu.MenuView
import com.khel.app.online.OnlineScreen
import com.khel.app.online.Rooms
import com.khel.app.player.GameActivity
import com.khel.app.player.Start
import com.khel.app.settings.Settings
import com.khel.app.settings.SettingsMenu
import com.khel.app.store.GamesHere
import com.khel.app.store.Store
import com.khel.app.store.StoreGame
import com.khel.app.store.StorePage

/**
 * The tabs at the top and the page below them. Most pages have a screen of their own; Home, the
 * consoles and the genres share one, and [Library] decides which games go where.
 */
class MainActivity : Activity() {

    private lateinit var repo: GameRepository
    private lateinit var pictures: PictureLoader
    private lateinit var tabs: TabBar
    private lateinit var libraryScreen: Showcase<Game>
    private lateinit var searchScreen: SearchScreen
    private lateinit var onlineScreen: OnlineScreen
    private lateinit var myGamesScreen: MyGamesScreen
    private lateinit var settingsScreen: MenuView
    private var store: Store? = null
    private var storePage: StorePage? = null
    private val ui = Handler(Looper.getMainLooper())

    private var games: List<Game> = emptyList()
    private var isLooking = false
    private var lookAgain = false
    private var search = GameSearch<Card>(emptyList())
    private var searches = 0
    private var searchedInStore: List<StoreGame> = emptyList()
    private var lastPlayed: Map<String, Long> = emptyMap()
    private var library = library()  // needs the ones above
    private var openPage: Page? = null
    private var savesWatcher: FileObserver? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)
        repo = GameRepository(this)
        store = (application as KhelApp).store
        pictures = PictureLoader(fetch = { store?.fetchPicture(it) })
        tabs = findViewById(R.id.tabs)
        libraryScreen = findViewById(R.id.library)
        libraryScreen.setUp(pictures, ::wordsFor, onChosen = ::play)
        searchScreen = findViewById(R.id.search)
        searchScreen.setUp(pictures, ::factsOf, ::markFor, ::choose)
        onlineScreen = findViewById(R.id.online)
        onlineScreen.setUp { game, seat -> startActivity(GameActivity.joinIntent(this, game, seat)) }
        myGamesScreen = findViewById(R.id.myGames)
        myGamesScreen.setUp(pictures, repo.appGamesDir ?: filesDir, ::manage)
        settingsScreen = findViewById(R.id.settings)
        val settings = SettingsMenu(this, Settings(this), gameCount = { games.size.takeUnless { isLooking } }, ::lookForGames)
        settingsScreen.setUp(pictures, settings::lines)
        store?.let {
            storePage = StorePage(this, findViewById(R.id.store), it, pictures, ::play)
            it.listener = storeListener
        }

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
        if (store?.listener === storeListener) store?.listener = null
        storePage?.close()
        onlineScreen.close()
        ui.removeCallbacksAndMessages(null)
        pictures.close()
        super.onDestroy()
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, results: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, results)
        lookForGames()
    }

    // ---- games -----------------------------------------------------------------

    private fun lookForGames() {
        if (isLooking) {
            lookAgain = true  // it may have passed the new one already
            return
        }
        isLooking = true
        if (openPage == null) libraryScreen.showMessage(getString(R.string.looking), "")
        Thread {
            // Slow, so not on the UI thread.
            val found = repo.scan()
            runOnUiThread {
                if (isDestroyed) return@runOnUiThread
                isLooking = false
                setGames(found)
                if (lookAgain) {
                    lookAgain = false
                    lookForGames()
                }
            }
        }.start()
    }

    private fun library() = Library(games, lastPlayed, Rooms.exist, Store.exists)

    /** You stay where you are, as far as that is still there. */
    private fun setGames(found: List<Game>) {
        val isFirstTime = openPage == null
        games = found
        lastPlayed = repo.lastPlayed()
        library = library()
        val here = GamesHere(found) { store?.crcOf(it) }
        storePage?.gamesChanged(here)
        renewSearch(here)
        val wasInTabs = tabs.hasFocus()
        val page = openPage?.takeIf { it in library.pages } ?: Page.Home
        makeTabs()
        if (page == openPage) fill(page, keepPlaces = true) else open(page)
        if (wasInTabs) tabs.requestFocus() else if (isFirstTime || currentFocus == null) focusContents()
        if (isFirstTime) store?.look()
    }

    /** Playing a game changes which ones were played last. */
    private fun refresh() {
        val page = openPage ?: return
        val now = repo.lastPlayed()
        if (now == lastPlayed) return
        lastPlayed = now
        library = library()
        if (isLibrary(page)) fill(page, keepPlaces = true)
    }

    /** Games on this TV first, then what else is in the store. */
    private fun renewSearch(here: GamesHere) {
        val mine = games
        val others = store?.games.orEmpty()
        searchedInStore = others
        val number = ++searches
        Thread {
            // Takes names apart, which is slow for thousands of games.
            val made = GameSearch(mine + others.filter { here.find(it) == null })
            runOnUiThread {
                if (isDestroyed || number != searches) return@runOnUiThread
                search = made
                searchScreen.update(made)
            }
        }.start()
    }

    // ---- pages -----------------------------------------------------------------

    private fun makeTabs() {
        if (library.pages == (0 until tabs.childCount).map { tabs.getChildAt(it).tag }) return
        tabs.removeAllViews()
        for (page in library.pages) {
            addTab(page.label) { open(page); focusContents() }.apply {
                tag = page
                isSelected = page == openPage
                if (page == Page.Search) showAsIcon(R.drawable.ic_search)
                if (page == Page.Online) showAsIcon(R.drawable.ic_friends)
                if (page == Page.Settings) showAsIcon(R.drawable.ic_settings)
                // Moving onto a tab opens it, but not every tab you pass on the way.
                setOnFocusChangeListener { _, focused ->
                    ui.removeCallbacksAndMessages(OPEN_PAGE)
                    if (focused) {
                        ui.postAtTime({ open(page) }, OPEN_PAGE, SystemClock.uptimeMillis() + Showcase.SETTLE_MS)
                    }
                }
            }
        }
    }

    private fun TextView.showAsIcon(icon: Int) {
        contentDescription = text
        text = ""
        setCompoundDrawablesRelativeWithIntrinsicBounds(icon, 0, 0, 0)
    }

    private fun addTab(label: String, onClick: () -> Unit): TextView {
        val tab = layoutInflater.inflate(R.layout.tab, tabs, false) as TextView
        tab.text = label
        tab.setOnClickListener { onClick() }
        tabs.addView(tab)
        return tab
    }

    private val screens = mapOf(
        Page.Search to R.id.search, Page.Online to R.id.online, Page.Store to R.id.store,
        Page.MyGames to R.id.myGames, Page.Settings to R.id.settings,
    )

    private fun isLibrary(page: Page) = page !in screens

    private fun open(page: Page) {
        if (page == openPage) return
        openPage = page
        for (i in 0 until tabs.childCount) tabs.getChildAt(i).run { isSelected = tag == page }
        val screen = screens[page] ?: R.id.library
        for (id in screens.values + R.id.library) {
            findViewById<View>(id).visibility = if (id == screen) View.VISIBLE else View.GONE
        }
        onlineScreen.close()
        fill(page, keepPlaces = false)
        if (page == Page.Store) store?.look()
    }

    /** [keepPlaces]: the page is open already, but the games have changed. */
    private fun fill(page: Page, keepPlaces: Boolean) {
        when (page) {
            Page.Search -> if (!keepPlaces) {
                val today = System.currentTimeMillis() / DateUtils.DAY_IN_MILLIS
                searchScreen.open(search, library.youMayLike(seed = today))
            }
            Page.Online -> if (keepPlaces) onlineScreen.update(games) else onlineScreen.open(games)
            Page.Store -> storePage?.show(keepPlaces)
            Page.MyGames -> myGamesScreen.show(games, keepPlaces)
            Page.Settings -> if (keepPlaces) settingsScreen.refresh() else settingsScreen.open()
            else -> if (games.isEmpty()) {
                val hint = if (store == null) R.string.no_games_hint else R.string.no_games_hint_store
                val openStore = getString(R.string.store_open) to { open(Page.Store); focusContents() }
                libraryScreen.showMessage(
                    getString(R.string.no_games), getString(hint, repo.sharedGamesDir), openStore.takeIf { store != null },
                )
            } else {
                libraryScreen.show(library.shelves(page), keepPlaces)
            }
        }
    }

    private fun focusContents() {
        val hasFocus = when (openPage) {
            Page.Search -> searchScreen.focusKeys()
            Page.Online -> onlineScreen.focusKeys()
            Page.Store -> findViewById<Showcase<*>>(R.id.store).focusContents()
            Page.MyGames -> myGamesScreen.focusLines()
            Page.Settings -> settingsScreen.focusLines()
            else -> libraryScreen.focusContents()
        }
        if (!hasFocus) tabs.requestFocus()  // nothing there yet
    }

    // ---- the store -------------------------------------------------------------

    private val storeListener = object : Store.Listener {
        override fun onStoreChanged() {
            // The list from last time comes long before the new one.
            if (store?.games.orEmpty() !== searchedInStore) renewSearch(GamesHere(games) { store?.crcOf(it) })
            if (openPage != Page.Store) return
            storePage?.show(keepPlaces = true)
            if (currentFocus == null) focusContents()
        }

        override fun onDownloadChanged(game: StoreGame) {
            storePage?.downloadChanged()
            searchScreen.refreshMarks()
        }

        override fun onArrived(game: StoreGame) {
            storePage?.arrived(game)
            lookForGames()
        }
    }

    /** In the search, where games on this TV and in the store are side by side. */
    private fun markFor(game: Card): Mark? {
        if (game !is StoreGame) return null
        return storePage?.markFor(game) ?: Mark.InStore
    }

    private fun choose(game: Card) {
        when (game) {
            is Game -> play(game)
            is StoreGame -> storePage?.choose(game)
        }
    }

    // ---- a game ----------------------------------------------------------------

    private fun wordsFor(game: Game): Showcase.Words {
        val played = lastPlayed[game.crc]
        val hint = if (played == null) getString(R.string.press_a) else getString(R.string.press_a_continue, ago(played))
        return Showcase.Words(factsOf(game), hint)
    }

    private fun ago(time: Long): CharSequence {
        val now = System.currentTimeMillis()
        if (now - time < DateUtils.MINUTE_IN_MILLIS) return "just now"
        return DateUtils.getRelativeTimeSpanString(time, now, DateUtils.MINUTE_IN_MILLIS).toString().replaceFirstChar(Char::lowercase)
    }

    private fun sheetFor(game: Game, facts: String): GameSheet {
        val whereYouStopped = repo.thumbnail(game.crc, 0).takeIf { it.exists() }
        return GameSheet(this, game, facts, pictures, whereYouStopped ?: game.picture)
    }

    private fun play(game: Game) {
        val start = { way: Start -> startActivity(GameActivity.intent(this, game, way)) }
        val canContinue = repo.hasAutoSave(game)
        // Nothing to choose: play.
        if (!canContinue && !Rooms.canPlay(game)) return start(Start.TITLE_SCREEN)
        val sheet = sheetFor(game, factsOf(game))
        fun button(label: Int, icon: Int, way: Start) = GameSheet.Button(label, icon) {
            sheet.dismiss()
            start(way)
        }
        sheet.show(
            listOfNotNull(
                button(R.string.continue_game, R.drawable.ic_play, Start.CONTINUE).takeIf { canContinue },
                if (canContinue) button(R.string.start_over, R.drawable.ic_restart, Start.TITLE_SCREEN)
                else button(R.string.play_game, R.drawable.ic_play, Start.TITLE_SCREEN),
                button(R.string.play_online, R.drawable.ic_friends_button, Start.ONLINE).takeIf { Rooms.canPlay(game) },
            ),
            getString(R.string.two_players_hint).takeIf { game.info.players >= 2 }, noteIsLast = true,
        )
        sheet.show()
    }

    /** From My Games: play it, or delete it. */
    private fun manage(game: Game) {
        val sheet = sheetFor(game, together(factsOf(game), sizeText(game.size)))
        val play = GameSheet.Button(R.string.play_game, R.drawable.ic_play) {
            sheet.dismiss()
            play(game)
        }
        val no = GameSheet.Button(R.string.delete_no, R.drawable.ic_restart) { sheet.dismiss() }
        val yes = GameSheet.Button(R.string.delete_yes, R.drawable.ic_delete) {
            if (repo.delete(game)) {
                sheet.dismiss()
                setGames(games - game)
                lookForGames()  // it can be there twice, under two names
            } else {
                sheet.show(listOf(play), getString(R.string.delete_failed, game.path))
            }
        }
        val delete = GameSheet.Button(R.string.delete_game, R.drawable.ic_delete) {
            sheet.show(listOf(no, yes), getString(R.string.delete_really, game.title))
        }
        sheet.show(listOf(play, delete))
        sheet.show()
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
        val openScreen = findViewById<View>(screens[openPage] ?: R.id.library)
        when {
            openScreen.hasFocus() -> {
                val stays = when (openScreen) {
                    is SearchScreen -> openScreen.goBack()
                    is MyGamesScreen -> openScreen.goBack()
                    is MenuView -> openScreen.goBack()
                    is Showcase<*> -> false.also { openScreen.goToTop() }
                    else -> false
                }
                if (!stays) tabs.requestFocus()
            }
            openPage != null && openPage != Page.Home -> {
                open(Page.Home)
                tabs.requestFocus()
            }
            else -> @Suppress("DEPRECATION") super.onBackPressed()
        }
    }

    private companion object {
        /** Name for waiting work, so it can be called off. */
        val OPEN_PAGE = Any()
    }
}
