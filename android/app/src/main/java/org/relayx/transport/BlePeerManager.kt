package org.relayx.transport

import android.Manifest
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothManager
import android.bluetooth.le.BluetoothLeScanner
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.os.ParcelUuid
import android.util.Log
import androidx.core.content.ContextCompat
import org.relayx.core.RelayXCore
import java.util.UUID
import java.util.concurrent.ConcurrentHashMap

enum class BleStatus {
    NOT_SUPPORTED,
    PERMISSIONS_MISSING,
    BLUETOOTH_DISABLED,
    READY
}

/**
 * BlePeerManager — Android Kotlin BLE Advertiser & Scanner manager.
 * Centralizes BLE service/characteristic UUIDs, runtime permission checks,
 * adapter state verification, service UUID scan filtering, peer timestamp expiration,
 * and JNI core transport bridge.
 */
class BlePeerManager(
    private val context: Context,
    private val coreNode: RelayXCore
) {
    companion object {
        private const val TAG = "BlePeerManager"
        private const val PEER_EXPIRATION_MS = 15_000L // 15s peer expiration timeout

        // Valid 128-bit hex UUIDs for RelayX BLE service and GATT characteristics
        val SERVICE_UUID: UUID = UUID.fromString("0000FE55-0000-1000-8000-00805F9B34FB")
        val RX_CHARACTERISTIC_UUID: UUID = UUID.fromString("0000FE56-0000-1000-8000-00805F9B34FB")
        val TX_CHARACTERISTIC_UUID: UUID = UUID.fromString("0000FE57-0000-1000-8000-00805F9B34FB")

        fun isBleSupported(context: Context): Boolean {
            return context.packageManager.hasSystemFeature(PackageManager.FEATURE_BLUETOOTH_LE)
        }

        fun getRequiredPermissions(): Array<String> {
            return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                arrayOf(
                    Manifest.permission.BLUETOOTH_SCAN,
                    Manifest.permission.BLUETOOTH_CONNECT,
                    Manifest.permission.BLUETOOTH_ADVERTISE
                )
            } else {
                arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)
            }
        }

        fun hasPermissions(context: Context): Boolean {
            for (perm in getRequiredPermissions()) {
                if (ContextCompat.checkSelfPermission(context, perm) != PackageManager.PERMISSION_GRANTED) {
                    return false
                }
            }
            return true
        }
    }

    private val bluetoothManager: BluetoothManager? =
        context.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager
    private val bluetoothAdapter: BluetoothAdapter? = bluetoothManager?.adapter

    // Map device MAC address to lastSeenTimestampMs
    private val discoveredPeers = ConcurrentHashMap<String, Long>()

    fun isBluetoothEnabled(): Boolean {
        return bluetoothAdapter != null && bluetoothAdapter.isEnabled
    }

    fun getBleStatus(): BleStatus {
        if (!isBleSupported(context)) return BleStatus.NOT_SUPPORTED
        if (!hasPermissions(context)) return BleStatus.PERMISSIONS_MISSING
        if (!isBluetoothEnabled()) return BleStatus.BLUETOOTH_DISABLED
        return BleStatus.READY
    }

    private val scanCallback = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult?) {
            val device = result?.device ?: return
            val devAddress = device.address ?: return
            val now = System.currentTimeMillis()

            val isNew = !discoveredPeers.containsKey(devAddress)
            discoveredPeers[devAddress] = now

            if (isNew) {
                Log.d(TAG, "Discovered new Dino BLE peer: $devAddress")
                RelayXCore.nativeRegisterPeer(coreNode.getHandle(), devAddress)
            }
            cleanExpiredPeers(now)
        }

        override fun onBatchScanResults(results: MutableList<ScanResult>?) {
            val now = System.currentTimeMillis()
            results?.forEach { res ->
                val devAddress = res.device?.address ?: return@forEach
                val isNew = !discoveredPeers.containsKey(devAddress)
                discoveredPeers[devAddress] = now

                if (isNew) {
                    Log.d(TAG, "Discovered new Dino BLE peer (batch): $devAddress")
                    RelayXCore.nativeRegisterPeer(coreNode.getHandle(), devAddress)
                }
            }
            cleanExpiredPeers(now)
        }

        override fun onScanFailed(errorCode: Int) {
            Log.e(TAG, "BLE scan failed with error code: $errorCode")
        }
    }

    private fun cleanExpiredPeers(now: Long = System.currentTimeMillis()) {
        val iterator = discoveredPeers.entries.iterator()
        while (iterator.hasNext()) {
            val entry = iterator.next()
            if (now - entry.value > PEER_EXPIRATION_MS) {
                val peerAddr = entry.key
                iterator.remove()
                Log.d(TAG, "Evicting stale BLE peer: $peerAddr")
                RelayXCore.nativeUnregisterPeer(coreNode.getHandle(), peerAddr)
            }
        }
    }

    fun startPeerDiscovery(): Boolean {
        if (getBleStatus() != BleStatus.READY) return false
        val scanner: BluetoothLeScanner = bluetoothAdapter?.bluetoothLeScanner ?: return false

        // Clear stale scan state before beginning new scan session
        cleanExpiredPeers()

        return try {
            val filter = ScanFilter.Builder()
                .setServiceUuid(ParcelUuid(SERVICE_UUID))
                .build()
            val scanSettings = ScanSettings.Builder()
                .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY)
                .build()

            scanner.startScan(listOf(filter), scanSettings, scanCallback)
            true
        } catch (e: SecurityException) {
            Log.e(TAG, "SecurityException starting BLE scan", e)
            false
        } catch (e: Exception) {
            // Fallback to unfiltered scan if service UUID filter fails on specific hardware
            try {
                scanner.startScan(scanCallback)
                true
            } catch (_: Exception) {
                false
            }
        }
    }

    fun stopPeerDiscovery() {
        if (isBluetoothEnabled()) {
            try {
                bluetoothAdapter?.bluetoothLeScanner?.stopScan(scanCallback)
            } catch (_: Exception) {}
        }
        // Unregister all active peers and clear map when discovery stops
        for (peerAddr in discoveredPeers.keys) {
            RelayXCore.nativeUnregisterPeer(coreNode.getHandle(), peerAddr)
        }
        discoveredPeers.clear()
    }

    fun onInboundChunkReceived(peerIdAddress: String, chunk: ByteArray) {
        RelayXCore.nativeReceivePeerBytes(coreNode.getHandle(), peerIdAddress, chunk)
    }

    fun getDiscoveredPeerCount(): Int {
        cleanExpiredPeers()
        return discoveredPeers.size
    }

    fun getDiscoveredPeers(): List<String> {
        cleanExpiredPeers()
        return discoveredPeers.keys.toList().sorted()
    }
}
