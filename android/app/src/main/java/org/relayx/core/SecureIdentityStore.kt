package org.relayx.core

import android.content.Context
import android.content.SharedPreferences
import androidx.security.crypto.EncryptedSharedPreferences
import androidx.security.crypto.MasterKey

/**
 * SecureIdentityStore — Hardware-backed Keystore storage for device keys and migration.
 * Uses EncryptedSharedPreferences with MasterKey (AES-256 GCM) on Android, with explicit secure-storage dependencies in unit tests.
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

    internal fun getSecurePrefs(context: Context, name: String = SECURE_PREFS_NAME): SharedPreferences {
        val masterKey = MasterKey.Builder(context)
            .setKeyScheme(MasterKey.KeyScheme.AES256_GCM)
            .build()
        val secure = EncryptedSharedPreferences.create(
            context,
            name,
            masterKey,
            EncryptedSharedPreferences.PrefKeyEncryptionScheme.AES256_SIV,
            EncryptedSharedPreferences.PrefValueEncryptionScheme.AES256_GCM
        )
        // Older builds could fall back to plaintext using this same file name.
        // Remove those raw keys only after their encrypted replacement is durable.
        if (name == SECURE_PREFS_NAME) {
            val raw = context.getSharedPreferences(name, Context.MODE_PRIVATE)
            val keys = listOf(KEY_PUB_HEX, KEY_PRIV_HEX, KEY_DEV_ID)
            if (keys.any { raw.contains(it) }) {
                val edit = secure.edit()
                for (key in keys) {
                    val value = raw.getString(key, null)
                    if (value != null && !secure.contains(key)) edit.putString(key, value)
                }
                check(edit.commit()) { "Could not encrypt previous identity" }
                val cleanup = raw.edit()
                keys.forEach { cleanup.remove(it) }
                check(cleanup.commit()) { "Could not clear previous plaintext identity" }
            }
        }
        return secure
    }

    /**
     * Loads identity from secure storage. If legacy plaintext identity exists, performs safe migration.
     */
    internal fun loadOrMigrateIdentity(context: Context, securePrefs: SharedPreferences = getSecurePrefs(context)): StoredIdentity? {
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
            check(securePrefs.edit()
                .putString(KEY_PUB_HEX, legPub)
                .putString(KEY_PRIV_HEX, legPriv)
                .putString(KEY_DEV_ID, legDev)
                .commit()) { "Could not persist encrypted identity" }

            // Remove legacy plaintext representation only after successful write
            check(legacyPrefs.edit().clear().commit()) { "Could not clear legacy identity" }

            return StoredIdentity(legDev, legPub, legPriv)
        }

        return null
    }

    /**
     * Saves identity to secure storage.
     */
    internal fun saveIdentity(context: Context, identity: StoredIdentity, securePrefs: SharedPreferences = getSecurePrefs(context)) {
        check(securePrefs.edit()
            .putString(KEY_PUB_HEX, identity.pubKeyHex)
            .putString(KEY_PRIV_HEX, identity.privKeyHex)
            .putString(KEY_DEV_ID, identity.deviceId)
            .commit()) { "Could not persist encrypted identity" }

        // Ensure legacy plaintext preference file is cleared
        check(context.getSharedPreferences(LEGACY_PREFS_NAME, Context.MODE_PRIVATE).edit().clear().commit()) { "Could not clear legacy identity" }
    }

    /**
     * Clears all identity key material from secure and legacy storage.
     */
    internal fun clearIdentity(context: Context, securePrefs: SharedPreferences = getSecurePrefs(context)) {
        check(securePrefs.edit().clear().commit()) { "Could not clear secure identity" }
        check(context.getSharedPreferences(LEGACY_PREFS_NAME, Context.MODE_PRIVATE).edit().clear().commit()) { "Could not clear legacy identity" }
    }
}
