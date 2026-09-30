package org.relayx.core

import java.io.Closeable

/**
 * RelayXCore — Kotlin wrapper around the native C++20 RelayX core engine via JNI.
 */
class RelayXCore private constructor(private var handle: Long) : Closeable {

    companion object {
        init {
            try {
                System.loadLibrary("relayx_jni")
            } catch (e: UnsatisfiedLinkError) {
                // Ignore if library loaded manually or running in mock mode
            }
        }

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

        fun getVersion(): String = nativeGetVersion()

        fun generateIdentity(): String = nativeGenerateDeviceIdentity()

        fun openNode(
            dbPath: String,
            pubKeyHex: String = "",
            privKeyHex: String = "",
            isGateway: Boolean = false
        ): RelayXCore {
            val handle = nativeCreateNode(dbPath, pubKeyHex, privKeyHex, isGateway)
            if (handle == 0L) {
                throw IllegalStateException("Failed to initialize native RelayX node at path: $dbPath")
            }
            return RelayXCore(handle)
        }
    }

    fun createAndSignPacket(
        typeCode: Int = 1, // MESSAGE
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

    override fun close() {
        if (handle != 0L) {
            nativeDestroyNode(handle)
            handle = 0L
        }
    }
}
