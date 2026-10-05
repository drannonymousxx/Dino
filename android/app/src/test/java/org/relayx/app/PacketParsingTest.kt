package org.relayx.app

import org.junit.Assert.*
import org.junit.Test

class PacketParsingTest {

    @Test
    fun testParsePacketsValidJsonArray() {
        val json = """
        {
          "count": 2,
          "packets": [
            {
              "message_id": "MSG-001",
              "state": "RECEIVED",
              "received_at": 1000,
              "packet_type": "MESSAGE",
              "priority": "HIGH",
              "origin_device_id": "DEV-AAA",
              "blob_bytes": 128
            },
            {
              "message_id": "MSG-002",
              "state": "ACTIVE",
              "received_at": 2000,
              "packet_type": "MESSAGE",
              "priority": "CRITICAL",
              "origin_device_id": "DEV-BBB",
              "blob_bytes": 256
            }
          ]
        }
        """.trimIndent()

        val parsed = PacketParser.parsePackets(json)
        assertEquals(2, parsed.size)
        // Descending order by receivedAt: MSG-002 (2000) should be first
        assertEquals("MSG-002", parsed[0].messageId)
        assertEquals("MSG-001", parsed[1].messageId)
        assertEquals(256, parsed[0].blobBytes)
        assertEquals("DEV-AAA", parsed[1].originDeviceId)
    }

    @Test
    fun testParsePacketsEmptyOrMalformedJson() {
        val emptyParsed = PacketParser.parsePackets("{}")
        assertTrue(emptyParsed.isEmpty())

        val malformedParsed = PacketParser.parsePackets("invalid json string")
        assertTrue(malformedParsed.isEmpty())
    }

    @Test
    fun testAlertCategoryAndPriorityCodes() {
        assertEquals(1, AlertCategory.SOS.code)
        assertEquals(2, AlertCategory.MEDICAL.code)
        assertEquals(3, AlertCategory.FIRE.code)
        assertEquals(4, AlertCategory.TRAPPED.code)
        assertEquals(5, AlertCategory.RESOURCE.code)
        assertEquals(6, AlertCategory.STATUS.code)

        assertEquals(1, AlertPriority.CRITICAL.code)
        assertEquals(2, AlertPriority.HIGH.code)
        assertEquals(3, AlertPriority.NORMAL.code)
        assertEquals(4, AlertPriority.LOW.code)
    }

    @Test
    fun testSetupStateTypes() {
        val idle: SetupState = SetupState.Idle
        val ready: SetupState = SetupState.Ready
        val failed: SetupState = SetupState.Failed("Native error")

        assertTrue(idle is SetupState.Idle)
        assertTrue(ready is SetupState.Ready)
        assertTrue(failed is SetupState.Failed)
        assertEquals("Native error", (failed as SetupState.Failed).message)
    }
}
