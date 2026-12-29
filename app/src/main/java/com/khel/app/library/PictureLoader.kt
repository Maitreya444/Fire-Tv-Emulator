package com.khel.app.library

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.os.Handler
import android.os.Looper
import android.util.LruCache
import android.widget.ImageView
import java.io.File
import java.util.concurrent.Executors

/**
 * Loads pictures off the UI thread and keeps the latest ones in memory.
 *
 * [fetch] is called off the UI thread for a file that isn't there, and may get it from the internet.
 */
class PictureLoader(private val fetch: (File) -> Unit = {}) {

    private val ui = Handler(Looper.getMainLooper())
    private val loader = Executors.newFixedThreadPool(2)
    private val fetcher = Executors.newFixedThreadPool(4)  // apart, so a slow internet doesn't hold up the rest
    private val ready = object : LruCache<String, Bitmap>(CACHE_BYTES) {
        override fun sizeOf(key: String, value: Bitmap) = value.byteCount
    }

    /**
     * Shows [file] in [view], at least [widthPx] wide if the file is. Clears the view when there is
     * no file. [onShown] runs when the picture is there; not if the view was given another meanwhile.
     */
    fun show(view: ImageView, file: File?, widthPx: Int, onShown: () -> Unit = {}) {
        val time = file?.lastModified() ?: 0  // 0 too if it isn't there
        // The time is part of the key: a saved game's screenshot changes after playing.
        val key = file?.let { "${it.path}@$time@$widthPx" }
        view.tag = key
        val picture = key?.let(ready::get)
        view.setImageBitmap(picture)
        if (picture != null) return onShown()
        if (key == null || loader.isShutdown) return
        (if (time == 0L) fetcher else loader).execute {
            if (view.tag != key) return@execute  // scrolled past already
            if (time == 0L) fetch(file)
            val loaded = decode(file, widthPx) ?: return@execute
            ui.post {
                ready.put(key, loaded)
                if (view.tag == key) {
                    view.setImageBitmap(loaded)
                    onShown()
                }
            }
        }
    }

    fun close() {
        loader.shutdownNow()
        fetcher.shutdownNow()
    }

    /** Decodes at roughly the size shown, so big covers don't fill the stick's memory. */
    private fun decode(file: File, widthPx: Int): Bitmap? {
        val options = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(file.path, options)
        if (options.outWidth <= 0) return null
        options.inJustDecodeBounds = false
        options.inSampleSize = 1
        while (options.outWidth / (options.inSampleSize * 2) >= widthPx) options.inSampleSize *= 2
        return BitmapFactory.decodeFile(file.path, options)
    }

    private companion object {
        const val CACHE_BYTES = 32 * 1024 * 1024
    }
}
