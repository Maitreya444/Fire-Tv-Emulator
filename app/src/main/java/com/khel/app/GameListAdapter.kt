package com.khel.app

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.os.Handler
import android.os.Looper
import android.util.LruCache
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.BaseAdapter
import android.widget.ImageView
import android.widget.TextView
import com.khel.app.data.Game
import com.khel.app.data.GameRepository
import java.io.File
import java.util.concurrent.Executors

/**
 * The rows of the main list: first the [actions] (Settings, …), then one row
 * per game with its picture. The picture is the cover, or the last auto save's
 * screenshot, or the console's name when there is neither.
 */
class GameListAdapter(
    private val repo: GameRepository,
    private val actions: List<String>,
    private val games: List<Game>,
) : BaseAdapter() {

    private class Row(val picture: ImageView, val noPicture: TextView, val title: TextView, val detail: TextView)

    private val ui = Handler(Looper.getMainLooper())
    private val loader = Executors.newSingleThreadExecutor()  // decoding stays off the UI thread
    private val pictures = object : LruCache<String, Bitmap>(CACHE_BYTES) {
        override fun sizeOf(key: String, value: Bitmap) = value.byteCount
    }

    /** Stops loading pictures; call when the list is replaced or closed. */
    fun close() {
        loader.shutdownNow()
    }

    override fun getCount() = actions.size + games.size
    override fun getItem(position: Int): Any = if (position < actions.size) actions[position] else games[position - actions.size]
    override fun getItemId(position: Int) = position.toLong()
    override fun getViewTypeCount() = 2
    override fun getItemViewType(position: Int) = if (position < actions.size) 0 else 1

    override fun getView(position: Int, convertView: View?, parent: ViewGroup): View {
        val inflater = LayoutInflater.from(parent.context)
        if (position < actions.size) {
            val view = convertView ?: inflater.inflate(R.layout.row_action, parent, false)
            (view as TextView).text = actions[position]
            return view
        }
        val view = convertView ?: inflater.inflate(R.layout.row_game, parent, false).also {
            it.tag = Row(
                it.findViewById(R.id.picture), it.findViewById(R.id.noPicture),
                it.findViewById(R.id.title), it.findViewById(R.id.detail),
            )
        }
        val row = view.tag as Row
        val game = games[position - actions.size]
        row.title.text = game.title
        row.detail.text = game.console.label
        row.noPicture.text = game.console.label
        showPicture(row, game)
        return view
    }

    private fun showPicture(row: Row, game: Game) {
        val file = game.coverPath?.let(::File) ?: repo.thumbnail(game, 0).takeIf { it.exists() }
        // The time is part of the key: an auto save's screenshot changes after playing.
        val key = file?.let { "${it.path}@${it.lastModified()}" }
        row.picture.tag = key
        val ready = key?.let(pictures::get)
        row.picture.setImageBitmap(ready)
        row.noPicture.visibility = if (ready == null) View.VISIBLE else View.GONE
        if (file == null || key == null || ready != null || loader.isShutdown) return

        loader.execute {
            val bitmap = decode(file) ?: return@execute
            ui.post {
                pictures.put(key, bitmap)
                if (row.picture.tag == key) {  // the row may show another game by now
                    row.picture.setImageBitmap(bitmap)
                    row.noPicture.visibility = View.GONE
                }
            }
        }
    }

    /** Decodes at roughly the size shown, so big covers don't fill the stick's memory. */
    private fun decode(file: File): Bitmap? {
        val options = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(file.path, options)
        if (options.outWidth <= 0) return null
        options.inJustDecodeBounds = false
        options.inSampleSize = 1
        while (options.outWidth / (options.inSampleSize * 2) >= PICTURE_WIDTH_PX) options.inSampleSize *= 2
        return BitmapFactory.decodeFile(file.path, options)
    }

    private companion object {
        const val PICTURE_WIDTH_PX = 224  // 112dp on a 1080p Fire TV
        const val CACHE_BYTES = 12 * 1024 * 1024
    }
}
