package org.relayx.transport

import android.util.Log
import org.relayx.core.RelayXCore
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledExecutorService
import java.util.concurrent.TimeUnit

/**
 * BleOutboundPoller — Outbound BLE Packet Transmitter Loop.
 * Periodically polls the native C++ `BleTransport` queue via JNI for pending framed bytes,
 * slices chunks according to peer MTU capacity, and transmits them over GATT.
 */
class BleOutboundPoller(
    private val coreNode: RelayXCore,
    private val gattClient: BleGattClient
) {
    companion object {
        private const val TAG = "BleOutboundPoller"
        private const val POLL_INTERVAL_MS = 100L
    }

    private var executor: ScheduledExecutorService? = null
    private var isRunning = false

    fun start() {
        if (isRunning) return
        isRunning = true
        executor = Executors.newSingleThreadScheduledExecutor()
        executor?.scheduleWithFixedDelay(
            { pollOutboundQueues() },
            POLL_INTERVAL_MS,
            POLL_INTERVAL_MS,
            TimeUnit.MILLISECONDS
        )
        Log.i(TAG, "BleOutboundPoller loop started (interval ${POLL_INTERVAL_MS}ms).")
    }

    private fun pollOutboundQueues() {
        if (!isRunning) return

        val readyPeers = gattClient.getReadyPeerAddresses()
        if (readyPeers.isEmpty()) return

        for (peerId in readyPeers) {
            try {
                val chunkSize = gattClient.getPeerMaxPayloadChunkSize(peerId)
                val pendingBytes = coreNode.getPendingOutboundBytes(peerId, chunkSize)

                if (pendingBytes.isNotEmpty()) {
                    val success = gattClient.writeChunkToPeer(peerId, pendingBytes)
                    if (!success) {
                        Log.w(TAG, "Failed to write ${pendingBytes.size} bytes to peer $peerId")
                    }
                }
            } catch (e: Exception) {
                Log.e(TAG, "Error polling outbound queue for peer $peerId", e)
            }
        }
    }

    fun stop() {
        isRunning = false
        try {
            executor?.shutdown()
            executor?.awaitTermination(500, TimeUnit.MILLISECONDS)
        } catch (_: Exception) {}
        executor = null
        Log.i(TAG, "BleOutboundPoller loop stopped.")
    }
}
