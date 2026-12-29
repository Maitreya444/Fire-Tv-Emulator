package com.khel.app

import com.khel.app.online.IceServers
import com.khel.app.online.RoomGame
import com.khel.app.online.RoomRefused
import com.khel.app.online.RoomServer
import com.khel.app.online.Seat
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.RecordedRequest
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Before
import org.junit.Test
import java.io.IOException

/** Against a server that only says what it is told to. The real one has its own tests, in server/test. */
class RoomServerTest {

    private val http = MockWebServer()
    private lateinit var server: RoomServer

    private val stun = """"stun": {"host": "stun.example", "port": 3478}"""
    private val seat = Seat("K7P4", "secret", 1, IceServers("stun.example", 3478))

    @Before
    fun start() {
        http.start()
        server = RoomServer(http.url("").toString().trimEnd('/'))
    }

    @After
    fun stop() = http.shutdown()

    private fun answer(body: String) = http.enqueue(MockResponse().setBody(body))

    private fun asked(line: String): RecordedRequest =
        http.takeRequest().also { assertEquals(line, "${it.method} ${it.path}") }

    @Test
    fun hostOpensARoom() {
        answer("""{"code": "K7P4", "token": "secret", "key": "ffffffffffffffff", "servers": {$stun, "relay": null}}""")
        val room = server.open(RoomGame("1234abcd", "nes", "Pals & “Friends”"))
        val game = JSONObject(asked("POST /rooms").body.readUtf8()).getJSONObject("game")
        assertEquals(listOf("1234abcd", "nes", "Pals & “Friends”"), listOf("crc", "console", "title").map(game::getString))
        assertEquals(Seat("K7P4", "secret", -1, IceServers("stun.example", 3478)), room)
    }

    @Test
    fun guestLooksAndJoins() {
        answer("""{"game": {"crc": "1234abcd", "console": "nes", "title": "Pals"}}""")
        assertEquals(RoomGame("1234abcd", "nes", "Pals"), server.look("K7P4"))
        asked("GET /rooms/K7P4")

        val relay = """"relay": {"host": "relay.example", "port": 80, "user": "me", "password": "word"}"""
        answer("""{"game": {}, "key": "000000000000000a", "token": "secret", "description": "here", "servers": {$stun, $relay}}""")
        val servers = IceServers("stun.example", 3478, "relay.example", 80, "me", "word")
        assertEquals(Seat("K7P4", "secret", 10, servers, "here"), server.join("K7P4"))
        asked("POST /rooms/K7P4/join")
    }

    @Test
    fun playersTellEachOtherWhereTheyAre() {
        answer("{}")
        server.describe(seat, "my\r\naddress")
        val told = asked("PUT /rooms/K7P4/description")
        assertEquals("Bearer secret", told.getHeader("Authorization"))
        assertEquals("my\r\naddress", JSONObject(told.body.readUtf8()).getString("description"))

        answer("""{"description": null}""")
        assertNull(server.friend(seat))
        asked("GET /rooms/K7P4/friend")
        answer("""{"description": "their address"}""")
        assertEquals("their address", server.friend(seat))
        asked("GET /rooms/K7P4/friend")

        answer("{}")
        server.close(seat)
        asked("DELETE /rooms/K7P4")
    }

    @Test
    fun saysWhatWentWrong() {
        http.enqueue(MockResponse().setResponseCode(404).setBody("""{"error": "no such room"}"""))
        assertEquals(404, assertThrows(RoomRefused::class.java) { server.look("K7P4") }.status)
        stop()
        assertThrows(IOException::class.java) { server.look("K7P4") }
    }
}
