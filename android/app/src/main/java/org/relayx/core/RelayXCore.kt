package org.relayx.core

import java.io.Closeable
import org.json.JSONObject

/**
 * Data class representing a parsed device identity.
 */
data class DeviceIdentityData(
    val deviceId: String,
    val pubKeyHex: String,
    val privKeyHex: String
)

/**
 * RelayXCore — Kotlin wrapper around the native C++20 RelayX core engine via JNI.
 */
class RelayXCore private constructor(private var handle: Long) : Closeable {

    fun getHandle(): Long = handle

    companion object {
        private var isLibraryLoaded = false

        init {
            try {
                System.loadLibrary("relayx_jni")
                isLibraryLoaded = true
            } catch (e: UnsatisfiedLinkError) {
                isLibraryLoaded = false
            } catch (e: Exception) {
                isLibraryLoaded = false
            }
        }

        fun isNativeAvailable(): Boolean = isLibraryLoaded

        @JvmStatic
        external fun nativeGetVersion(): String

        @JvmStatic
        external fun nativeGenerateDeviceIdentity(): String

        @JvmStatic
        external fun nativeCreateNode(
            dbPath: String,
            pubKeyHex: String,
            privKeyHex: String,
            isGateway: Boolean
        ): Long

        @JvmStatic
        external fun nativeDestroyNode(handle: Long)

        @JvmStatic
        external fun nativeCreateAndSignPacket(
            handle: Long,
            typeCode: Int,
            priorityCode: Int,
            ttl: Int,
            payload: ByteArray
        ): String

        @JvmStatic
        external fun nativeGetStoredPacketCount(handle: Long): Int

        @JvmStatic
        external fun nativeGetPacketMetadataList(handle: Long): String

        @JvmStatic
        external fun nativeSyncGatewayOnce(handle: Long, backendUrl: String): Int

        @JvmStatic
        external fun nativeRegisterPeer(handle: Long, peerId: String)

        @JvmStatic
        external fun nativeUnregisterPeer(handle: Long, peerId: String)

        @JvmStatic
        external fun nativeReceivePeerBytes(handle: Long, peerId: String, chunk: ByteArray): Int

        @JvmStatic
        external fun nativeGetPendingOutboundBytes(handle: Long, peerId: String, maxBytes: Int): ByteArray

        fun getVersion(): String {
            check(isLibraryLoaded) { "Native library relayx_jni not available" }
            return nativeGetVersion()
        }

        fun generateIdentity(): String {
            check(isLibraryLoaded) { "Native library relayx_jni not available" }
            return nativeGenerateDeviceIdentity()
        }

        fun parseIdentityJson(jsonStr: String): DeviceIdentityData? {
            return try {
                val json = JSONObject(jsonStr)
                val devId = json.optString("device_id", "")
                val pubHex = json.optString("public_key_hex", "")
                val privHex = json.optString("private_key_hex", "")
                if (devId.isNotEmpty() && isValidHex(pubHex, 64) && isValidHex(privHex, 128)) {
                    DeviceIdentityData(devId, pubHex, privHex)
                } else {
                    null
                }
            } catch (e: Exception) {
                null
            }
        }

        fun isValidHex(hex: String, expectedLen: Int): Boolean {
            if (hex.length != expectedLen) return false
            return hex.all { c -> c in '0'..'9' || c in 'a'..'f' || c in 'A'..'F' }
        }

        fun openNode(
            dbPath: String,
            pubKeyHex: String = "",
            privKeyHex: String = "",
            isGateway: Boolean = false
        ): RelayXCore {
            check(isLibraryLoaded) { "Native library relayx_jni not available" }

            if (pubKeyHex.isNotEmpty() || privKeyHex.isNotEmpty()) {
                require(isValidHex(pubKeyHex, 64)) { "Invalid public key hex format or length" }
                require(isValidHex(privKeyHex, 128)) { "Invalid private key hex format or length" }
            }

            val handle = nativeCreateNode(dbPath, pubKeyHex, privKeyHex, isGateway)
            if (handle == 0L) {
                throw IllegalStateException("Failed to initialize native RelayX node at path: $dbPath")
            }
            return RelayXCore(handle)
        }
    }

    fun createAndSignPacket(
        typeCode: Int = 1,     // MESSAGE
        priorityCode: Int = 3, // CRITICAL
        ttl: Int = 3,
        payload: ByteArray
    ): String {
        check(handle != 0L) { "RelayXCore node has been closed" }
        val msgId = nativeCreateAndSignPacket(handle, typeCode, priorityCode, ttl, payload)
        if (msgId.isEmpty()) {
            throw IllegalStateException("Failed to create and sign emergency packet")
        }
        return msgId
    }

    fun getStoredPacketCount(): Int {
        check(handle != 0L) { "RelayXCore node has been closed" }
        return nativeGetStoredPacketCount(handle)
    }

    fun getPacketMetadataJson(): String {
        check(handle != 0L) { "RelayXCore node has been closed" }
        return nativeGetPacketMetadataList(handle)
    }

    fun syncGateway(backendUrl: String): Int {
        check(handle != 0L) { "RelayXCore node has been closed" }
        return nativeSyncGatewayOnce(handle, backendUrl)
    }

    fun registerPeer(peerId: String) {
        check(handle != 0L) { "RelayXCore node has been closed" }
        nativeRegisterPeer(handle, peerId)
    }

    fun unregisterPeer(peerId: String) {
        check(handle != 0L) { "RelayXCore node has been closed" }
        nativeUnregisterPeer(handle, peerId)
    }

    fun onPeerBytesReceived(peerId: String, chunk: ByteArray): Int {
        check(handle != 0L) { "RelayXCore node has been closed" }
        return nativeReceivePeerBytes(handle, peerId, chunk)
    }

    fun getPendingOutboundBytes(peerId: String, maxBytes: Int): ByteArray {
        check(handle != 0L) { "RelayXCore node has been closed" }
        return nativeGetPendingOutboundBytes(handle, peerId, maxBytes)
    }

    override fun close() {
        if (handle != 0L) {
            nativeDestroyNode(handle)
            handle = 0L
        }
    }
}
