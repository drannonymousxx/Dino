package org.relayx.app

import org.json.JSONObject

/**
 * PacketParser — Pure Kotlin parser for native packet JSON metadata.
 * Extracted for standalone testability without Android runtime dependencies.
 */
object PacketParser {

    fun parsePackets(json: String): List<PacketInfo> {
        return try {
            val arr = JSONObject(json).optJSONArray("packets") ?: return emptyList()
            val out = ArrayList<PacketInfo>(arr.length())
            for (i in 0 until arr.length()) {
                val o = arr.optJSONObject(i) ?: continue
                out.add(
                    PacketInfo(
                        messageId = o.optString("message_id"),
                        state = o.optString("state"),
                        receivedAt = o.optLong("received_at"),
                        packetType = o.optString("packet_type"),
                        priority = o.optString("priority"),
                        originDeviceId = o.optString("origin_device_id"),
                        blobBytes = o.optInt("blob_bytes")
                    )
                )
            }
            out.sortedByDescending { it.receivedAt }
        } catch (_: Exception) {
            emptyList()
        }
    }
}
