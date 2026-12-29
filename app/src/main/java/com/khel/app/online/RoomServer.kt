package com.khel.app.online

import org.json.JSONObject
import java.io.IOException
import java.io.Serializable
import java.net.HttpURLConnection
import java.net.URL

/** The game two friends want to play. */
data class RoomGame(val crc: String, val console: String, val title: String) : Serializable

/** Two servers that help two homes find each other; see ice_link.h. The relay's host is empty if there is none. */
data class IceServers(
    val stunHost: String,
    val stunPort: Int,
    val relayHost: String = "",
    val relayPort: Int = 0,
    val relayUser: String = "",
    val relayPassword: String = "",
) : Serializable

/** One player's place in a room. */
data class Seat(
    val code: String,
    /** Belongs to this player only: proves to the server who is asking. */
    val token: String,
    /** The same for both players: the two games know each other by it. */
    val key: Long,
    val servers: IceServers,
    /** How to reach the host. Empty for the host. */
    val hostDescription: String = "",
) : Serializable

/** The server said no. [status] is the HTTP status. */
class RoomRefused(val status: Int) : IOException("the room server answered $status")

/**
 * The server that brings two players together with a code; it is in server/. The game itself never
 * goes through it. Every function waits for the answer, so not on the UI thread: see [Rooms].
 * They throw [RoomRefused], or another IOException if there is no answer.
 */
class RoomServer(private val address: String) {

    fun open(game: RoomGame): Seat {
        val asked = JSONObject().put("crc", game.crc).put("console", game.console).put("title", game.title)
        val room = call("POST", "", body = JSONObject().put("game", asked))
        return Seat(room.getString("code"), room.getString("token"), keyOf(room), serversOf(room))
    }

    /** The game that is waiting behind [code]. */
    fun look(code: String): RoomGame {
        val game = call("GET", "/$code").getJSONObject("game")
        return RoomGame(game.getString("crc"), game.getString("console"), game.getString("title"))
    }

    fun join(code: String): Seat {
        val room = call("POST", "/$code/join", body = JSONObject())
        return Seat(code, room.getString("token"), keyOf(room), serversOf(room), room.getString("description"))
    }

    /** Tells the other player how to reach this one. */
    fun describe(seat: Seat, description: String) {
        call("PUT", "/${seat.code}/description", seat.token, JSONObject().put("description", description))
    }

    /** How to reach the friend, or null if nobody has come yet. */
    fun friend(seat: Seat): String? {
        val answer = call("GET", "/${seat.code}/friend", seat.token)
        return if (answer.isNull("description")) null else answer.getString("description")
    }

    fun close(seat: Seat) {
        call("DELETE", "/${seat.code}", seat.token)
    }

    private fun call(method: String, path: String, token: String? = null, body: JSONObject? = null): JSONObject {
        val connection = URL("$address/rooms$path").openConnection() as HttpURLConnection
        try {
            connection.requestMethod = method
            connection.connectTimeout = TIMEOUT_MS
            connection.readTimeout = TIMEOUT_MS
            connection.useCaches = false
            if (token != null) connection.setRequestProperty("Authorization", "Bearer $token")
            if (body != null) {
                connection.doOutput = true
                connection.setRequestProperty("Content-Type", "application/json")
                connection.outputStream.use { it.write(body.toString().toByteArray()) }
            }
            val status = connection.responseCode
            if (status !in 200..299) throw RoomRefused(status)
            val text = connection.inputStream.use { it.readBytes().decodeToString() }
            return JSONObject(text)
        } finally {
            connection.disconnect()
        }
    }

    private fun keyOf(room: JSONObject): Long = room.getString("key").toULong(16).toLong()

    private fun serversOf(room: JSONObject): IceServers {
        val servers = room.getJSONObject("servers")
        val stun = servers.getJSONObject("stun")
        val relay = servers.optJSONObject("relay")
            ?: return IceServers(stun.getString("host"), stun.getInt("port"))
        return IceServers(
            stun.getString("host"), stun.getInt("port"),
            relay.getString("host"), relay.getInt("port"), relay.getString("user"), relay.getString("password"),
        )
    }

    private companion object {
        const val TIMEOUT_MS = 10_000
    }
}
