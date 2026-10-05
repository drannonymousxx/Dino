package org.relayx.core

import org.junit.Assert.*
import org.junit.Test

class RelayXCoreValidationTest {

    @Test
    fun testIsValidHexValid64Chars() {
        val valid64 = "0123456789abcdefABCDEF0123456789abcdefABCDEF0123456789abcdefABCD"
        assertTrue(RelayXCore.isValidHex(valid64, 64))
    }

    @Test
    fun testIsValidHexInvalidLength() {
        val shortHex = "0123456789abcdef"
        assertFalse(RelayXCore.isValidHex(shortHex, 64))
    }

    @Test
    fun testIsValidHexInvalidCharacters() {
        val invalidChars = "0123456789abcdefABCDEF0123456789abcdefABCDEF0123456789abcdefZZZZ"
        assertFalse(RelayXCore.isValidHex(invalidChars, 64))
    }

    @Test
    fun testParseIdentityJsonValid() {
        val pubHex = "a".repeat(64)
        val privHex = "b".repeat(128)
        val json = """
        {
          "device_id": "DEV-12345678",
          "public_key_hex": "$pubHex",
          "private_key_hex": "$privHex"
        }
        """.trimIndent()

        val parsed = RelayXCore.parseIdentityJson(json)
        assertNotNull(parsed)
        assertEquals("DEV-12345678", parsed?.deviceId)
        assertEquals(pubHex, parsed?.pubKeyHex)
        assertEquals(privHex, parsed?.privKeyHex)
    }

    @Test
    fun testParseIdentityJsonInvalidOrMissingFields() {
        val jsonMissingPriv = """
        {
          "device_id": "DEV-12345678",
          "public_key_hex": "${"a".repeat(64)}"
        }
        """.trimIndent()

        val parsed = RelayXCore.parseIdentityJson(jsonMissingPriv)
        assertNull(parsed)
    }
}
