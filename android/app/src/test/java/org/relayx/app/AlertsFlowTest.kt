package org.relayx.app

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.relayx.ui.Ui

class AlertsFlowTest {

    @Test
    fun testTimeAgoFormatting() {
        val now = 1000000000L // 1,000,000 seconds in millis
        assertEquals("—", Ui.timeAgo(0L, now))
        assertEquals("just now", Ui.timeAgo(now - 10000L, now))
        assertEquals("5 min ago", Ui.timeAgo(now - 300000L, now))
        assertEquals("2 h ago", Ui.timeAgo(now - 7200000L, now))
        assertEquals("3 d ago", Ui.timeAgo(now - 259200000L, now))
    }

    @Test
    fun testToMillisNormalisation() {
        val seconds = 1700000000L
        assertEquals(1700000000000L, Ui.toMillis(seconds))

        val millis = 1700000000000L
        assertEquals(1700000000000L, Ui.toMillis(millis))
    }

    @Test
    fun testShortIdFormatting() {
        assertEquals("SHORT-ID", Ui.shortId("SHORT-ID"))
        assertEquals("12345678…9012", Ui.shortId("1234567890123456789012"))
    }

    @Test
    fun testPacketStatusLogic() {
        val mineActive = PacketInfo("MSG-1", "RECEIVED", 1000L, "MESSAGE", "HIGH", "MINE-DEV", 64)
        val mineDelivered = PacketInfo("MSG-2", "DELIVERED", 1000L, "MESSAGE", "HIGH", "MINE-DEV", 64)
        val otherActive = PacketInfo("MSG-3", "RECEIVED", 1000L, "MESSAGE", "HIGH", "OTHER-DEV", 64)

        assertTrue(mineDelivered.state == "DELIVERED")
        assertTrue(Ui.isHistory(mineDelivered))
        assertFalse(Ui.isHistory(mineActive))
        assertFalse(Ui.isHistory(otherActive))
    }

    @Test
    fun testParsePacketsJsonHelper() {
        val json = """
        {
          "packets": [
            {
              "message_id": "MSG-99",
              "state": "ACTIVE",
              "received_at": 1700000000,
              "packet_type": "MESSAGE",
              "priority": "HIGH",
              "origin_device_id": "DEV-ABC",
              "blob_bytes": 128
            }
          ]
        }
        """.trimIndent()

        val arr = JSONObject(json).optJSONArray("packets")!!
        val o = arr.getJSONObject(0)
        val p = PacketInfo(
            messageId = o.optString("message_id"),
            state = o.optString("state"),
            receivedAt = o.optLong("received_at"),
            packetType = o.optString("packet_type"),
            priority = o.optString("priority"),
            originDeviceId = o.optString("origin_device_id"),
            blobBytes = o.optInt("blob_bytes")
        )
        assertEquals("MSG-99", p.messageId)
        assertEquals("ACTIVE", p.state)
        assertEquals(1700000000L, p.receivedAt)
        assertEquals("HIGH", p.priority)
        assertEquals("DEV-ABC", p.originDeviceId)
        assertEquals(128, p.blobBytes)
    }
}
