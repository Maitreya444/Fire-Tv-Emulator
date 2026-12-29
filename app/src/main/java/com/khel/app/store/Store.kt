package com.khel.app.store

import android.content.Context
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.util.Base64
import android.util.Base64InputStream
import com.khel.app.BuildConfig
import com.khel.app.NativeEngine
import com.khel.app.data.GameRepository
import org.json.JSONException
import java.io.File
import java.io.IOException
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.Executors

/** How a download is going. When it is done there is none any more, but a game on this TV. */
sealed interface Download {
    data object Waiting : Download
    data class Arriving(val percent: Int) : Download
    data class Failed(val problem: Throwable) : Download
}

/** What came isn't a game for one of the consoles Khel has. */
class NotAGame : IOException("not a game Khel can play")
class NoSpace : IOException("not enough free space")

/**
 * The games you can download: what is on offer, and the downloads, which go on whatever page is
 * open. There is one for the whole app. Everything but [fetchPicture] is for the UI thread.
 */
class Store(private val context: Context) {

    interface Listener {
        /** The games on offer, [isLooking] or [problem]. */
        fun onStoreChanged()
        fun onDownloadChanged(game: StoreGame)
        /** The file is on this TV now, and has to be found by looking for games. */
        fun onArrived(game: StoreGame)
    }

    var listener: Listener? = null

    var games: List<StoreGame> = emptyList()
        private set
    var isLooking = false
        private set
    /** Why the last look at the store failed. */
    var problem: Throwable? = null
        private set

    private val repo = GameRepository(context)
    private val server = StoreServer(BuildConfig.STORE, BuildConfig.STORE_PASSWORD) { Base64InputStream(it, Base64.DEFAULT) }
    private val ui = Handler(Looper.getMainLooper())
    private val looker = Executors.newSingleThreadExecutor()
    private val downloader = Executors.newSingleThreadExecutor()
    private var lookedAt = 0L

    // ---- what is on offer ------------------------------------------------------

    /** The list from last time is there at once; a new one follows. */
    private val keptList = File(context.filesDir, "store.json")
    private val pictureDir = File(context.cacheDir, "store").apply { mkdirs() }
    private val reader by lazy {
        val pictures = TitlePictures(context.assets.open("title-pictures.tsv").reader())
        StoreList(repo.gameInfoTable(), pictures, pictureDir, NativeEngine::titleOf)
    }

    /** Asks what is on offer, unless that was only just asked. [again]: even then. */
    fun look(again: Boolean = false) {
        val isNew = lookedAt != 0L && SystemClock.elapsedRealtime() - lookedAt < STAYS_NEW_MS
        if (isLooking || (isNew && !again)) return
        isLooking = true
        problem = null
        noPicture.clear()
        val haveNone = games.isEmpty()
        looker.execute {
            if (haveNone && keptList.exists()) {
                // An older version of the app may have left something else.
                runCatching { reader.read(keptList.readText()) }.onSuccess { ui.post { games = it; tellListChanged() } }
            }
            val found = runCatching {
                val json = server.list()
                val list = try {
                    reader.read(json)
                } catch (e: JSONException) {
                    throw NotTheStore()
                }
                keptList.writeText(json)
                list
            }
            ui.post {
                isLooking = false
                found.onSuccess {
                    games = it
                    lookedAt = SystemClock.elapsedRealtime()
                }
                problem = found.exceptionOrNull()
                tellListChanged()
            }
        }
        listener?.onStoreChanged()
    }

    private fun tellListChanged() {
        byPicture = games.filter { it.picture != null }.associateBy { it.picture!!.name }
        listener?.onStoreChanged()
    }

    // ---- downloads -------------------------------------------------------------

    private class Job(val game: StoreGame) {
        var state: Download = Download.Waiting
        @Volatile var isCalledOff = false
    }

    private class CalledOff : IOException()

    /** Which game it is, and the files that are new. */
    private class Arrived(val crc: String, val files: List<File>)

    private val jobs = HashMap<String, Job>()

    /** Which game a file turned out to be. The same game can be on this TV under another name. */
    private val arrived = context.getSharedPreferences("store", Context.MODE_PRIVATE)

    fun downloadOf(game: StoreGame): Download? = jobs[game.id]?.state

    /** [com.khel.app.data.Game.crc] of a game that was downloaded before. */
    fun crcOf(game: StoreGame): String? = arrived.getString(game.id, null)

    fun download(game: StoreGame) {
        if (jobs[game.id]?.state is Download.Failed) jobs.remove(game.id)
        if (game.id in jobs) return
        val job = Job(game)
        if (jobs.values.all { it.state is Download.Failed }) job.state = Download.Arriving(0)
        jobs[game.id] = job
        downloader.execute {
            if (job.isCalledOff) return@execute
            val result = runCatching { bring(job) }
            ui.post {
                // It can be called off after the last byte came.
                if (job.isCalledOff) result.getOrNull()?.files?.forEach(File::delete) else finish(job, result)
            }
        }
        listener?.onDownloadChanged(game)
    }

    fun callOff(game: StoreGame) {
        jobs.remove(game.id)?.isCalledOff = true
        listener?.onDownloadChanged(game)
    }

    private fun tellPercent(job: Job, percent: Int) = ui.post {
        if (jobs[job.game.id] !== job) return@post
        job.state = Download.Arriving(percent)
        listener?.onDownloadChanged(job.game)
    }

    private fun finish(job: Job, result: Result<Arrived>) {
        result.onSuccess {
            jobs.remove(job.game.id)
            arrived.edit().putString(job.game.id, it.crc).apply()
            listener?.onArrived(job.game)
        }.onFailure {
            job.state = Download.Failed(it)
            listener?.onDownloadChanged(job.game)
        }
    }

    /** Downloads a game, checks it and puts it with the others. */
    private fun bring(job: Job): Arrived {
        val game = job.game
        // On the same disk as the games, so that a complete file only has to be renamed.
        val gamesDir = repo.appGamesDir ?: throw IOException("no place for games")
        val waitingRoom = File(gamesDir.parentFile, "Arriving")
        waitingRoom.deleteRecursively()
        waitingRoom.mkdirs()
        try {
            if (waitingRoom.usableSpace < game.size + KEEP_FREE) throw NoSpace()
            val file = File(waitingRoom, game.fileName)
            var shown = 0
            tellPercent(job, 0)
            server.download(game.id, file) { bytes ->
                if (job.isCalledOff) throw CalledOff()
                val percent = if (game.size > 0) (bytes * 100 / game.size).toInt().coerceAtMost(100) else 0
                if (percent != shown) tellPercent(job, percent)
                shown = percent
            }
            if (file.length() != game.size) throw IOException("only ${file.length()} of ${game.size} bytes came")
            val found = repo.identify(waitingRoom) ?: throw NotAGame()
            if (repo.scan().any { it.crc == found.crc }) return Arrived(found.crc, emptyList())  // under another name
            val folder = File(gamesDir, found.console.key).apply { mkdirs() }
            val target = File(folder, game.fileName)
            val picture = File(folder, "${target.nameWithoutExtension}.png")
            bringPicture(game, picture)
            if (!file.renameTo(target)) throw IOException("cannot write $target")
            return Arrived(found.crc, listOf(target, picture))
        } finally {
            waitingRoom.deleteRecursively()
        }
    }

    // ---- pictures --------------------------------------------------------------

    @Volatile private var byPicture: Map<String, StoreGame> = emptyMap()
    private val noPicture: MutableSet<String> = ConcurrentHashMap.newKeySet()
    private val pictureLocks = ConcurrentHashMap<String, Any>()

    /**
     * For [com.khel.app.library.PictureLoader]: gets the picture that belongs in [file], if this
     * is one of the store's. Title screens come first, because the store itself is slower.
     */
    fun fetchPicture(file: File) {
        val game = byPicture[file.name]?.takeIf { it.picture == file } ?: return
        // A card and the large picture can ask for the same one.
        synchronized(pictureLocks.getOrPut(file.name) { Any() }) {
            if (file.exists() || file.name in noPicture) return
            val isThere = game.pictureUrls.any { tryTo { StoreServer.fetch(it, file) } } ||
                (game.pictureId != null && tryTo { server.download(game.pictureId, file) })
            if (!isThere) noPicture += file.name
        }
    }

    /** The game keeps its own picture if it has one. Without any it is still a good game. */
    private fun bringPicture(game: StoreGame, target: File) {
        if (game.pictureId != null && tryTo { server.download(game.pictureId, target) }) return
        val titleScreen = game.picture ?: return
        fetchPicture(titleScreen)
        if (titleScreen.exists()) tryTo { titleScreen.copyTo(target, overwrite = true) }
    }

    private fun tryTo(action: () -> Unit): Boolean = try {
        action()
        true
    } catch (e: IOException) {
        false
    }

    companion object {
        /** Whoever builds the app puts in the address of their store; see the README. */
        val exists: Boolean get() = BuildConfig.STORE.isNotEmpty()

        private const val STAYS_NEW_MS = 5 * 60 * 1000L
        /** A TV that is completely full stops working properly. */
        private const val KEEP_FREE = 50L * 1024 * 1024
    }
}
