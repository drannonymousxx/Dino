package org.relayx.transport

import android.Manifest
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothManager
import android.bluetooth.le.BluetoothLeScanner
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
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
 * adapter state verification, and JNI core transport bridge.
 */
class BlePeerManager(
    private val context: Context,
    private val coreNode: RelayXCore
) {
    companion object {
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
    private val discoveredPeers = ConcurrentHashMap<String, String>()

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
            if (!discoveredPeers.containsKey(devAddress)) {
                discoveredPeers[devAddress] = devAddress
                // Register peer in native C++ BleTransport
                RelayXCore.nativeRegisterPeer(coreNode.getHandle(), devAddress)
            }
        }
    }

    fun startPeerDiscovery(): Boolean {
        if (getBleStatus() != BleStatus.READY) return false
        val scanner: BluetoothLeScanner = bluetoothAdapter?.bluetoothLeScanner ?: return false
        return try {
            scanner.startScan(scanCallback)
            true
        } catch (e: SecurityException) {
            false
        } catch (e: Exception) {
            false
        }
    }

    fun stopPeerDiscovery() {
        if (!isBluetoothEnabled()) return
        try {
            bluetoothAdapter?.bluetoothLeScanner?.stopScan(scanCallback)
        } catch (_: Exception) {}
    }

    fun onInboundChunkReceived(peerIdAddress: String, chunk: ByteArray) {
        RelayXCore.nativeReceivePeerBytes(coreNode.getHandle(), peerIdAddress, chunk)
    }

    fun getDiscoveredPeerCount(): Int = discoveredPeers.size

    fun getDiscoveredPeers(): List<String> = discoveredPeers.keys.toList().sorted()
}
