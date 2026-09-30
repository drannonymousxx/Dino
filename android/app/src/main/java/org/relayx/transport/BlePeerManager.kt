package org.relayx.transport

import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothManager
import android.bluetooth.le.BluetoothLeScanner
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.content.Context
import org.relayx.core.RelayXCore
import java.util.UUID
import java.util.concurrent.ConcurrentHashMap

/**
 * BlePeerManager — Android Kotlin BLE Advertiser & Scanner manager.
 * Manages GATT server connections and bridges raw byte chunks to RelayX JNI core.
 */
class BlePeerManager(
    private val context: Context,
    private val coreNode: RelayXCore
) {
    companion object {
        val SERVICE_UUID: UUID = UUID.fromString("0000RLX1-0000-1000-8000-00805F9B34FB")
        val CHARACTERISTIC_UUID: UUID = UUID.fromString("0000RLX2-0000-1000-8000-00805F9B34FB")
    }

    private val bluetoothManager: BluetoothManager? =
        context.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager
    private val bluetoothAdapter: BluetoothAdapter? = bluetoothManager?.adapter
    private val discoveredPeers = ConcurrentHashMap<String, String>()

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
        val scanner: BluetoothLeScanner = bluetoothAdapter?.bluetoothLeScanner ?: return false
        try {
            scanner.startScan(scanCallback)
            return true
        } catch (e: Exception) {
            return false
        }
    }

    fun stopPeerDiscovery() {
        try {
            bluetoothAdapter?.bluetoothLeScanner?.stopScan(scanCallback)
        } catch (_: Exception) {}
    }

    fun onInboundChunkReceived(peerIdAddress: String, chunk: ByteArray) {
        RelayXCore.nativeReceivePeerBytes(coreNode.getHandle(), peerIdAddress, chunk)
    }

    fun getDiscoveredPeerCount(): Int = discoveredPeers.size
}
