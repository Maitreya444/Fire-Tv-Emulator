package com.khel.app

import com.khel.app.online.OnlineStatus
import com.khel.app.online.OnlineStatus.End
import com.khel.app.online.OnlineStatus.Phase
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class OnlineStatusTest {

    @Test
    fun readsWhatTheEngineSays() {
        assertEquals(
            OnlineStatus(Phase.PLAYING, End.NONE, 43, 3, waiting = false, friendPaused = true),
            OnlineStatus.parse("2\t0\t43\t3\t0\t1"),
        )
        assertEquals(End.CONNECTION_LOST, OnlineStatus.parse("3\t2\t0\t0\t1\t0")?.end)
    }

    @Test
    fun nothingWhenNotOnline() = assertNull(OnlineStatus.parse(""))
}
