package org.relayx.core

import org.junit.Assert.*
import org.junit.Test

class RelayXCoreTest {

    @Test
    fun testParseValidIdentityJson() {
        val pubHex = "a".repeat(64)
        val privHex = "b".repeat(128)
        val devId = "DEV-0123456789ABCDEF"
        val jsonStr = """
            {
                "device_id": "$devId",
                "public_key_hex": "$pubHex",
                "private_key_hex": "$privHex"
            }
        """.trimIndent()

        val data = RelayXCore.parseIdentityJson(jsonStr)
        assertNotNull("Valid identity JSON should parse successfully", data)
        assertEquals(devId, data?.deviceId)
        assertEquals(pubHex, data?.pubKeyHex)
        assertEquals(privHex, data?.privKeyHex)
    }

    @Test
    fun testParseEmptyJsonReturnsNull() {
        val data = RelayXCore.parseIdentityJson("{}")
        assertNull("Empty JSON should return null", data)
    }

    @Test
    fun testParseMalformedJsonReturnsNull() {
        val data = RelayXCore.parseIdentityJson("not_a_json_string")
        assertNull("Malformed JSON should return null", data)
    }

    @Test
    fun testParseIncompleteJsonMissingFieldsReturnsNull() {
        val jsonMissingPriv = """{"device_id": "DEV-123", "public_key_hex": "${"a".repeat(64)}"}"""
        assertNull("Missing private_key_hex should return null", RelayXCore.parseIdentityJson(jsonMissingPriv))

        val jsonMissingPub = """{"device_id": "DEV-123", "private_key_hex": "${"b".repeat(128)}"}"""
        assertNull("Missing public_key_hex should return null", RelayXCore.parseIdentityJson(jsonMissingPub))

        val jsonMissingDevId = """{"public_key_hex": "${"a".repeat(64)}", "private_key_hex": "${"b".repeat(128)}"}"""
        assertNull("Missing device_id should return null", RelayXCore.parseIdentityJson(jsonMissingDevId))
    }

    @Test
    fun testParseInvalidHexLengthsReturnsNull() {
        val pubShort = "a".repeat(62) // Short pub key (expected 64)
        val privHex = "b".repeat(128)
        val jsonStr = """
            {
                "device_id": "DEV-123",
                "public_key_hex": "$pubShort",
                "private_key_hex": "$privHex"
            }
        """.trimIndent()

        assertNull("Invalid hex length should return null", RelayXCore.parseIdentityJson(jsonStr))
    }

    @Test
    fun testIsValidHex() {
        assertTrue(RelayXCore.isValidHex("0123456789abcdefABCDEF", 22))
        assertFalse(RelayXCore.isValidHex("0123456789abcdefABCDEG", 22)) // 'G' is non-hex
        assertFalse(RelayXCore.isValidHex("123", 4)) // Wrong length
    }
}
