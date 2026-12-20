package org.relayx.core

import android.content.Context
import android.content.SharedPreferences
import org.junit.Assert.*
import org.junit.Before
import org.junit.Test
import org.mockito.ArgumentMatchers.anyInt
import org.mockito.ArgumentMatchers.anyString
import org.mockito.Mockito.`when`
import org.mockito.Mockito.mock

class SecureIdentityStoreTest {

    private lateinit var mockContext: Context
    private lateinit var mockSecurePrefs: SharedPreferences
    private lateinit var mockSecureEditor: SharedPreferences.Editor
    private lateinit var mockLegacyPrefs: SharedPreferences
    private lateinit var mockLegacyEditor: SharedPreferences.Editor

    private val secureStorageMap = mutableMapOf<String, String>()
    private val legacyStorageMap = mutableMapOf<String, String>()

    @Before
    fun setUp() {
        mockContext = mock(Context::class.java)
        mockSecurePrefs = mock(SharedPreferences::class.java)
        mockSecureEditor = mock(SharedPreferences.Editor::class.java)
        mockLegacyPrefs = mock(SharedPreferences::class.java)
        mockLegacyEditor = mock(SharedPreferences.Editor::class.java)

        secureStorageMap.clear()
        legacyStorageMap.clear()

        // Mock Secure Preferences behavior
        `when`(mockSecurePrefs.getString(anyString(), anyString())).thenAnswer { inv ->
            val key = inv.getArgument<String>(0)
            val defaultVal = inv.getArgument<String>(1)
            secureStorageMap[key] ?: defaultVal
        }
        `when`(mockSecurePrefs.edit()).thenReturn(mockSecureEditor)
        `when`(mockSecureEditor.putString(anyString(), anyString())).thenAnswer { inv ->
            val key = inv.getArgument<String>(0)
            val value = inv.getArgument<String>(1)
            secureStorageMap[key] = value
            mockSecureEditor
        }
        `when`(mockSecureEditor.clear()).thenAnswer {
            secureStorageMap.clear()
            mockSecureEditor
        }
        `when`(mockSecureEditor.commit()).thenReturn(true)

        // Mock Legacy Preferences behavior
        `when`(mockLegacyPrefs.getString(anyString(), anyString())).thenAnswer { inv ->
            val key = inv.getArgument<String>(0)
            val defaultVal = inv.getArgument<String>(1)
            legacyStorageMap[key] ?: defaultVal
        }
        `when`(mockLegacyPrefs.edit()).thenReturn(mockLegacyEditor)
        `when`(mockLegacyEditor.putString(anyString(), anyString())).thenAnswer { inv ->
            val key = inv.getArgument<String>(0)
            val value = inv.getArgument<String>(1)
            legacyStorageMap[key] = value
            mockLegacyEditor
        }
        `when`(mockLegacyEditor.clear()).thenAnswer {
            legacyStorageMap.clear()
            mockLegacyEditor
        }
        `when`(mockLegacyEditor.commit()).thenReturn(true)

        `when`(mockContext.getSharedPreferences(anyString(), anyInt())).thenAnswer { inv ->
            val name = inv.getArgument<String>(0)
            if (name == "relayx_sec_prefs") mockLegacyPrefs else mockSecurePrefs
        }
    }

    @Test
    fun testFreshIdentitySaveAndLoad() {
        val testIdentity = SecureIdentityStore.StoredIdentity(
            deviceId = "DEV-1234567890ABCDEF",
            pubKeyHex = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
            privKeyHex = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
        )

        SecureIdentityStore.saveIdentity(mockContext, testIdentity, mockSecurePrefs)

        val loaded = SecureIdentityStore.loadOrMigrateIdentity(mockContext, mockSecurePrefs)
        assertNotNull(loaded)
        assertEquals(testIdentity.deviceId, loaded?.deviceId)
        assertEquals(testIdentity.pubKeyHex, loaded?.pubKeyHex)
        assertEquals(testIdentity.privKeyHex, loaded?.privKeyHex)
    }

    @Test
    fun testLegacyPlaintextIdentityMigration() {
        val legDev = "DEV-MIGRATION-TEST-0001"
        val legPub = "a".repeat(64)
        val legPriv = "b".repeat(128)

        // Populate legacy storage
        legacyStorageMap["device_id"] = legDev
        legacyStorageMap["pub_key_hex"] = legPub
        legacyStorageMap["priv_key_hex"] = legPriv

        // Perform migration load
        val migrated = SecureIdentityStore.loadOrMigrateIdentity(mockContext, mockSecurePrefs)

        assertNotNull("Migrated identity must not be null", migrated)
        assertEquals(legDev, migrated?.deviceId)
        assertEquals(legPub, migrated?.pubKeyHex)
        assertEquals(legPriv, migrated?.privKeyHex)

        // Verify legacy storage was wiped after successful migration
        assertTrue("Legacy preferences must be cleared post-migration", legacyStorageMap.isEmpty())
        // Verify secure storage contains migrated values
        assertEquals(legDev, secureStorageMap["device_id"])
    }

    @Test
    fun testCorruptedLegacyMigrationFailsSafely() {
        // Populate legacy storage with invalid hex length
        legacyStorageMap["device_id"] = "DEV-CORRUPTED"
        legacyStorageMap["pub_key_hex"] = "invalid_short_hex"
        legacyStorageMap["priv_key_hex"] = "invalid_priv_hex"

        val result = SecureIdentityStore.loadOrMigrateIdentity(mockContext, mockSecurePrefs)
        assertNull("Corrupted legacy identity must return null", result)
    }

    @Test
    fun testClearIdentityRemovesAllKeys() {
        val testIdentity = SecureIdentityStore.StoredIdentity(
            deviceId = "DEV-RESET-TEST",
            pubKeyHex = "f".repeat(64),
            privKeyHex = "e".repeat(128)
        )
        SecureIdentityStore.saveIdentity(mockContext, testIdentity, mockSecurePrefs)

        SecureIdentityStore.clearIdentity(mockContext, mockSecurePrefs)

        val loaded = SecureIdentityStore.loadOrMigrateIdentity(mockContext, mockSecurePrefs)
        assertNull("Cleared identity must be null", loaded)
        assertTrue(secureStorageMap.isEmpty())
        assertTrue(legacyStorageMap.isEmpty())
    }
}
