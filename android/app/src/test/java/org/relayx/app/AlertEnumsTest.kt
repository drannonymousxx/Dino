package org.relayx.app

import org.junit.Assert.assertEquals
import org.junit.Test

class AlertEnumsTest {

    @Test
    fun testAlertCategoryValues() {
        assertEquals("SOS", AlertCategory.SOS.label)
        assertEquals(1, AlertCategory.SOS.code)
        assertEquals("Medical", AlertCategory.MEDICAL.label)
        assertEquals(2, AlertCategory.MEDICAL.code)
        assertEquals("Fire", AlertCategory.FIRE.label)
        assertEquals(3, AlertCategory.FIRE.code)
    }

    @Test
    fun testAlertPriorityValues() {
        assertEquals("Critical", AlertPriority.CRITICAL.label)
        assertEquals(1, AlertPriority.CRITICAL.code)
        assertEquals("High", AlertPriority.HIGH.label)
        assertEquals(2, AlertPriority.HIGH.code)
    }

    @Test
    fun testPacketInfoDataClass() {
        val p = PacketInfo(
            messageId = "MSG-123",
            state = "ACTIVE",
            receivedAt = 1000L,
            packetType = "MESSAGE",
            priority = "HIGH",
            originDeviceId = "DEV-1",
            blobBytes = 64
        )
        assertEquals("MSG-123", p.messageId)
        assertEquals("ACTIVE", p.state)
        assertEquals(64, p.blobBytes)
    }
}
