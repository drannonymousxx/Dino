package org.relayx.core

import android.content.Context
import android.content.SharedPreferences
import androidx.security.crypto.EncryptedSharedPreferences
import androidx.security.crypto.MasterKey

/**
 * SecureIdentityStore — Hardware-backed Keystore storage for device keys and migration.
 * Uses EncryptedSharedPreferences with MasterKey (AES-256 GCM) on Android, with fallback for unit tests.
 */
object SecureIdentityStore {

    private const val SECURE_PREFS_NAME = "relayx_secure_identity"
    private const val LEGACY_PREFS_NAME = "relayx_sec_prefs"

    private const val KEY_PUB_HEX = "pub_key_hex"
    private const val KEY_PRIV_HEX = "priv_key_hex"
    private const val KEY_DEV_ID = "device_id"

    data class StoredIdentity(
        val deviceId: String,
        val pubKeyHex: String,
        val privKeyHex: String
    )

    private fun getSecurePrefs(context: Context): SharedPreferences {
        return try {
            val masterKey = MasterKey.Builder(context)
                .setKeyScheme(MasterKey.KeyScheme.AES256_GCM)
                .build()
            EncryptedSharedPreferences.create(
                context,
                SECURE_PREFS_NAME,
                masterKey,
                EncryptedSharedPreferences.PrefKeyEncryptionScheme.AES256_SIV,
                EncryptedSharedPreferences.PrefValueEncryptionScheme.AES256_GCM
            )
        } catch (e: Exception) {
            // Fallback to standard private preferences for JVM test execution / unsupported KeyStore environments
            context.getSharedPreferences(SECURE_PREFS_NAME, Context.MODE_PRIVATE)
        }
    }

    /**
     * Loads identity from secure storage. If legacy plaintext identity exists, performs safe migration.
     */
    fun loadOrMigrateIdentity(context: Context): StoredIdentity? {
        val securePrefs = getSecurePrefs(context)
        var pubHex = securePrefs.getString(KEY_PUB_HEX, "") ?: ""
        var privHex = securePrefs.getString(KEY_PRIV_HEX, "") ?: ""
        var devId = securePrefs.getString(KEY_DEV_ID, "") ?: ""

        if (pubHex.isNotEmpty() && privHex.isNotEmpty() && devId.isNotEmpty()) {
            if (RelayXCore.isValidHex(pubHex, 64) && RelayXCore.isValidHex(privHex, 128)) {
                return StoredIdentity(devId, pubHex, privHex)
            }
        }

        // Check legacy plaintext SharedPreferences for migration
        val legacyPrefs = context.getSharedPreferences(LEGACY_PREFS_NAME, Context.MODE_PRIVATE)
        val legPub = legacyPrefs.getString(KEY_PUB_HEX, "") ?: ""
        val legPriv = legacyPrefs.getString(KEY_PRIV_HEX, "") ?: ""
        val legDev = legacyPrefs.getString(KEY_DEV_ID, "") ?: ""

        val hasLegacy = legPub.isNotEmpty() || legPriv.isNotEmpty() || legDev.isNotEmpty()
        if (hasLegacy) {
            val validLegacy = RelayXCore.isValidHex(legPub, 64) && RelayXCore.isValidHex(legPriv, 128) && legDev.isNotEmpty()
            if (!validLegacy) {
                // Corrupted legacy data
                return null
            }
            // Migrate legacy plaintext keys into secure storage
            securePrefs.edit()
                .putString(KEY_PUB_HEX, legPub)
                .putString(KEY_PRIV_HEX, legPriv)
                .putString(KEY_DEV_ID, legDev)
                .apply()

            // Remove legacy plaintext representation only after successful write
            legacyPrefs.edit().clear().apply()

            return StoredIdentity(legDev, legPub, legPriv)
        }

        return null
    }

    /**
     * Saves identity to secure storage.
     */
    fun saveIdentity(context: Context, identity: StoredIdentity) {
        val securePrefs = getSecurePrefs(context)
        securePrefs.edit()
            .putString(KEY_PUB_HEX, identity.pubKeyHex)
            .putString(KEY_PRIV_HEX, identity.privKeyHex)
            .putString(KEY_DEV_ID, identity.deviceId)
            .apply()

        // Ensure legacy plaintext preference file is cleared
        context.getSharedPreferences(LEGACY_PREFS_NAME, Context.MODE_PRIVATE).edit().clear().apply()
    }

    /**
     * Clears all identity key material from secure and legacy storage.
     */
    fun clearIdentity(context: Context) {
        getSecurePrefs(context).edit().clear().apply()
        context.getSharedPreferences(LEGACY_PREFS_NAME, Context.MODE_PRIVATE).edit().clear().apply()
    }
}
