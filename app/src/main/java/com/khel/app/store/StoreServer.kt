package com.khel.app.store

import org.json.JSONException
import org.json.JSONObject
import java.io.BufferedInputStream
import java.io.File
import java.io.FilterInputStream
import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.URL

/** The store said no: [reason] is one of the errors in store/Code.gs. */
class StoreRefused(val reason: String) : IOException("the store answered: $reason")

/** Whoever answered, it wasn't the store. */
class NotTheStore : IOException("this is not an answer from the store")

/**
 * The script in store/, which runs at Google and reads a folder in Google Drive. Every function
 * waits for the answer, so not on the UI thread: see [Store]. They throw an IOException.
 *
 * [decode] undoes the Base64 in which files arrive.
 */
class StoreServer(
    private val address: String,
    private val password: String,
    private val decode: (InputStream) -> InputStream,
) {

    /** The list as JSON, for [StoreList]. */
    fun list(): String = ask(JSONObject().put("what", "list"), LIST_TIMEOUT_MS) { answer ->
        val text = answer.readBytes().decodeToString()
        val error = try {
            JSONObject(text).optString("error")
        } catch (e: JSONException) {
            throw NotTheStore()
        }
        if (error.isNotEmpty()) throw StoreRefused(error)
        text
    }

    /** Writes a file to [target]. [onBytes] hears how much there is so far, and can stop it by throwing. */
    fun download(id: String, target: File, onBytes: (Long) -> Unit = {}) {
        ask(JSONObject().put("what", "file").put("id", id), FILE_TIMEOUT_MS) { answer ->
            answer.mark(1)
            val first = answer.read()
            answer.reset()
            if (first == '{'.code) {
                throw StoreRefused(JSONObject(answer.readBytes().decodeToString()).optString("error"))
            }
            if (first == '<'.code) throw NotTheStore()  // a web page
            save(decode(FullReads(answer)), target, onBytes)
        }
    }

    private fun <T> ask(question: JSONObject, timeoutMs: Int, read: (BufferedInputStream) -> T): T {
        val connection = URL(address).openConnection() as HttpURLConnection
        try {
            connection.connectTimeout = CONNECT_TIMEOUT_MS
            connection.readTimeout = timeoutMs
            connection.useCaches = false
            connection.doOutput = true
            connection.setRequestProperty("Content-Type", "application/json")
            connection.outputStream.use { it.write(question.put("password", password).toString().toByteArray()) }
            // Google answers with the address of the answer, and Android goes there by itself.
            if (connection.responseCode != HttpURLConnection.HTTP_OK) throw NotTheStore()
            return BufferedInputStream(connection.inputStream).use(read)
        } finally {
            connection.disconnect()
        }
    }

    /**
     * Only the last read brings less than was asked for. Android's Base64InputStream needs that: when
     * a read brings fewer than 4 letters, it takes them for the end of the file.
     */
    private class FullReads(from: InputStream) : FilterInputStream(from) {
        override fun read(buffer: ByteArray, offset: Int, length: Int): Int {
            var filled = 0
            while (filled < length) {
                val n = super.read(buffer, offset + filled, length - filled)
                if (n < 0) break
                filled += n
            }
            return if (filled == 0 && length > 0) -1 else filled
        }
    }

    companion object {
        private const val CONNECT_TIMEOUT_MS = 15_000
        private const val FILE_TIMEOUT_MS = 60_000
        /** A script may run for six minutes, and a folder with thousands of games takes a while. */
        private const val LIST_TIMEOUT_MS = 370_000

        /** For pictures, which come from an ordinary web server. */
        fun fetch(url: String, target: File) {
            val connection = URL(url).openConnection() as HttpURLConnection
            try {
                connection.connectTimeout = CONNECT_TIMEOUT_MS
                connection.readTimeout = CONNECT_TIMEOUT_MS
                if (connection.responseCode != HttpURLConnection.HTTP_OK) throw IOException("no picture at $url")
                save(connection.inputStream, target) {}
            } finally {
                connection.disconnect()
            }
        }

        /** [target] is only there once it is complete. */
        private fun save(from: InputStream, target: File, onBytes: (Long) -> Unit) {
            val part = File(target.path + ".part")
            try {
                from.use { input ->
                    part.outputStream().use { output ->
                        val buffer = ByteArray(16 * 1024)
                        var bytes = 0L
                        while (true) {
                            val n = input.read(buffer)
                            if (n < 0) break
                            output.write(buffer, 0, n)
                            bytes += n
                            onBytes(bytes)
                        }
                    }
                }
                if (!part.renameTo(target)) throw IOException("cannot write $target")
            } finally {
                part.delete()
            }
        }
    }
}
