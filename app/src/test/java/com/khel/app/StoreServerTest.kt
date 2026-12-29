package com.khel.app

import com.khel.app.store.NotTheStore
import com.khel.app.store.StoreRefused
import com.khel.app.store.StoreServer
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File
import java.io.IOException
import java.util.Base64

/** Against a server that only says what it is told to. The script has its own tests, in store/test. */
class StoreServerTest {

    @get:Rule val folder = TemporaryFolder()
    private val http = MockWebServer()
    private lateinit var server: StoreServer
    private val target get() = File(folder.root, "game.nes")

    @Before
    fun start() {
        http.start()
        server = StoreServer(http.url("/exec").toString(), "secret") { Base64.getMimeDecoder().wrap(it) }
    }

    @After
    fun stop() = http.shutdown()

    /** Google never answers directly, but says where the answer is. */
    private fun answer(body: String) {
        http.enqueue(MockResponse().setResponseCode(302).setHeader("Location", "/echo?once=1"))
        http.enqueue(MockResponse().setBody(body))
    }

    private fun question(): Map<String, Any> {
        val request = http.takeRequest()
        assertEquals("POST /exec", "${request.method} ${request.path}")
        assertEquals("GET", http.takeRequest().method)
        return JSONObject(request.body.readUtf8()).toMap()
    }

    @Test
    fun asksForTheList() {
        answer("""{"games": []}""")
        assertEquals("""{"games": []}""", server.list())
        assertEquals(mapOf("what" to "list", "password" to "secret"), question())
    }

    @Test
    fun bringsAFile() {
        val game = ByteArray(100_000) { (it * 7).toByte() }
        answer(Base64.getEncoder().encodeToString(game))
        val heard = mutableListOf<Long>()
        server.download("id-1", target, heard::add)
        assertEquals(mapOf("what" to "file", "id" to "id-1", "password" to "secret"), question())
        assertEquals(game.toList(), target.readBytes().toList())
        assertEquals(100_000L, heard.last())
        assertEquals(heard.sorted(), heard)
    }

    @Test
    fun tellsWhyTheStoreSaidNo() {
        answer("""{"error": "wrong password"}""")
        assertEquals("wrong password", assertThrows(StoreRefused::class.java) { server.list() }.reason)
        answer("""{"error": "not in the store"}""")
        assertEquals("not in the store", assertThrows(StoreRefused::class.java) { server.download("x", target) }.reason)
        assertFalse(target.exists())
    }

    @Test
    fun aWebPageIsNotTheStore() {
        answer("<!DOCTYPE html><title>Sign in</title>")
        assertThrows(NotTheStore::class.java) { server.list() }
        answer("<!DOCTYPE html><title>Sign in</title>")
        assertThrows(NotTheStore::class.java) { server.download("x", target) }
        http.enqueue(MockResponse().setResponseCode(404))
        assertThrows(NotTheStore::class.java) { server.list() }
    }

    @Test
    fun whatIsStoppedLeavesNothingBehind() {
        answer(Base64.getEncoder().encodeToString(ByteArray(100_000)))
        assertThrows(IOException::class.java) { server.download("x", target) { throw IOException("stop") } }
        assertEquals(emptyList<String>(), folder.root.list().orEmpty().toList())
    }
}
