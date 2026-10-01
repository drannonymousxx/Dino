package org.relayx.transport

import android.bluetooth.*
import android.content.Context
import android.os.Build
import android.util.Log
import org.relayx.core.RelayXCore
import java.util.concurrent.ConcurrentHashMap

enum class PeerLinkState {
    DISCOVERED,
    CONNECTING,
    SERVICES_DISCOVERED,
    READY,
    DISCONNECTED
}

/**
 * BleGattClient — Android BLE Central role for RelayX emergency mesh.
 * Manages outgoing GATT connections, service discovery, MTU negotiation, notification subscription,
 * and outbound characteristic writing to remote GATT servers.
 */
class BleGattClient(
    private val context: Context,
    private val coreNode: RelayXCore
) {
    companion object {
        private const val TAG = "BleGattClient"
        const val DEFAULT_ATT_MTU = 23
        const val TARGET_ATT_MTU = 512
    }

    private val bluetoothManager: BluetoothManager? =
        context.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager
    private val bluetoothAdapter: BluetoothAdapter? = bluetoothManager?.adapter

    data class ClientPeerConnection(
        val device: BluetoothDevice,
        var gatt: BluetoothGatt? = null,
        var state: PeerLinkState = PeerLinkState.DISCOVERED,
        var rxChar: BluetoothGattCharacteristic? = null,
        var txChar: BluetoothGattCharacteristic? = null,
        var mtu: Int = DEFAULT_ATT_MTU,
        var isWritePending: Boolean = false
    )

    private val activeConnections = ConcurrentHashMap<String, ClientPeerConnection>()

    private val gattCallback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(gatt: BluetoothGatt?, status: Int, newState: Int) {
            val devAddress = gatt?.device?.address ?: return
            val conn = activeConnections[devAddress] ?: return

            if (status != BluetoothGatt.GATT_SUCCESS) {
                Log.w(TAG, "GATT connection status error: $status for peer $devAddress")
                disconnectPeer(devAddress)
                return
            }

            if (newState == BluetoothProfile.STATE_CONNECTED) {
                Log.i(TAG, "Connected to GATT Server: $devAddress. Discovering services...")
                conn.state = PeerLinkState.CONNECTING
                try {
                    gatt.discoverServices()
                } catch (e: SecurityException) {
                    Log.e(TAG, "SecurityException discovering services", e)
                    disconnectPeer(devAddress)
                }
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                Log.i(TAG, "Disconnected from GATT Server: $devAddress")
                disconnectPeer(devAddress)
            }
        }

        override fun onServicesDiscovered(gatt: BluetoothGatt?, status: Int) {
            val devAddress = gatt?.device?.address ?: return
            val conn = activeConnections[devAddress] ?: return

            if (status != BluetoothGatt.GATT_SUCCESS) {
                Log.e(TAG, "Service discovery failed with status $status for $devAddress")
                disconnectPeer(devAddress)
                return
            }

            val service = gatt.getService(BlePeerManager.SERVICE_UUID)
            if (service == null) {
                Log.w(TAG, "RelayX Service UUID not found on remote peer $devAddress")
                disconnectPeer(devAddress)
                return
            }

            conn.rxChar = service.getCharacteristic(BlePeerManager.RX_CHARACTERISTIC_UUID)
            conn.txChar = service.getCharacteristic(BlePeerManager.TX_CHARACTERISTIC_UUID)

            if (conn.rxChar == null) {
                Log.w(TAG, "RelayX RX Characteristic missing on $devAddress")
                disconnectPeer(devAddress)
                return
            }

            conn.state = PeerLinkState.SERVICES_DISCOVERED

            // Request higher MTU
            try {
                gatt.requestMtu(TARGET_ATT_MTU)
            } catch (e: SecurityException) {
                enableNotificationsAndMarkReady(conn)
            }
        }

        override fun onMtuChanged(gatt: BluetoothGatt?, mtu: Int, status: Int) {
            val devAddress = gatt?.device?.address ?: return
            val conn = activeConnections[devAddress] ?: return

            if (status == BluetoothGatt.GATT_SUCCESS) {
                conn.mtu = mtu
                Log.i(TAG, "MTU negotiated to $mtu bytes for $devAddress")
            } else {
                conn.mtu = DEFAULT_ATT_MTU
            }
            enableNotificationsAndMarkReady(conn)
        }

        override fun onCharacteristicChanged(
            gatt: BluetoothGatt,
            characteristic: BluetoothGattCharacteristic,
            value: ByteArray
        ) {
            val devAddress = gatt.device?.address ?: return
            if (characteristic.uuid == BlePeerManager.TX_CHARACTERISTIC_UUID && value.isNotEmpty()) {
                RelayXCore.nativeReceivePeerBytes(coreNode.getHandle(), devAddress, value)
            }
        }

        override fun onCharacteristicWrite(
            gatt: BluetoothGatt?,
            characteristic: BluetoothGattCharacteristic?,
            status: Int
        ) {
            val devAddress = gatt?.device?.address ?: return
            val conn = activeConnections[devAddress] ?: return
            conn.isWritePending = false
            if (status != BluetoothGatt.GATT_SUCCESS) {
                Log.w(TAG, "Characteristic write failed with status $status to $devAddress")
            }
        }
    }

    private fun enableNotificationsAndMarkReady(conn: ClientPeerConnection) {
        val gatt = conn.gatt ?: return
        val txChar = conn.txChar
        if (txChar != null) {
            try {
                gatt.setCharacteristicNotification(txChar, true)
                val descriptor = txChar.getDescriptor(BleGattServer.CLIENT_CHARACTERISTIC_CONFIG_UUID)
                if (descriptor != null) {
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                        gatt.writeDescriptor(descriptor, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
                    } else {
                        @Suppress("DEPRECATION")
                        descriptor.value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
                        @Suppress("DEPRECATION")
                        gatt.writeDescriptor(descriptor)
                    }
                }
            } catch (e: SecurityException) {
                Log.e(TAG, "SecurityException enabling notifications", e)
            }
        }

        conn.state = PeerLinkState.READY
        RelayXCore.nativeRegisterPeer(coreNode.getHandle(), conn.device.address)
        Log.i(TAG, "Peer ${conn.device.address} link READY for transmission.")
    }

    fun connectToPeer(device: BluetoothDevice): Boolean {
        if (!BlePeerManager.hasPermissions(context) || bluetoothAdapter == null || !bluetoothAdapter.isEnabled) {
            return false
        }

        val devAddress = device.address ?: return false

        val existing = activeConnections[devAddress]
        if (existing != null && (existing.state == PeerLinkState.CONNECTING || existing.state == PeerLinkState.READY)) {
            return true // Already connected or connecting
        }

        val conn = ClientPeerConnection(device = device, state = PeerLinkState.CONNECTING)
        activeConnections[devAddress] = conn

        return try {
            val gatt = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
                device.connectGatt(context, false, gattCallback, BluetoothDevice.TRANSPORT_LE)
            } else {
                device.connectGatt(context, false, gattCallback)
            }
            conn.gatt = gatt
            gatt != null
        } catch (e: SecurityException) {
            Log.e(TAG, "SecurityException connecting GATT to $devAddress", e)
            activeConnections.remove(devAddress)
            false
        } catch (e: Exception) {
            Log.e(TAG, "Error connecting GATT to $devAddress", e)
            activeConnections.remove(devAddress)
            false
        }
    }

    fun writeChunkToPeer(peerIdAddress: String, chunk: ByteArray): Boolean {
        val conn = activeConnections[peerIdAddress] ?: return false
        if (conn.state != PeerLinkState.READY || conn.isWritePending) return false
        val gatt = conn.gatt ?: return false
        val rxChar = conn.rxChar ?: return false

        conn.isWritePending = true
        return try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                val res = gatt.writeCharacteristic(rxChar, chunk, BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE)
                res == BluetoothStatusCodes.SUCCESS
            } else {
                @Suppress("DEPRECATION")
                rxChar.value = chunk
                @Suppress("DEPRECATION")
                rxChar.writeType = BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
                @Suppress("DEPRECATION")
                gatt.writeCharacteristic(rxChar)
            }
        } catch (e: SecurityException) {
            conn.isWritePending = false
            false
        } catch (e: Exception) {
            conn.isWritePending = false
            false
        }
    }

    fun disconnectPeer(peerIdAddress: String) {
        val conn = activeConnections.remove(peerIdAddress) ?: return
        conn.state = PeerLinkState.DISCONNECTED
        RelayXCore.nativeUnregisterPeer(coreNode.getHandle(), peerIdAddress)
        try {
            conn.gatt?.disconnect()
            conn.gatt?.close()
        } catch (_: Exception) {}
    }

    fun disconnectAll() {
        val addresses = activeConnections.keys.toList()
        for (addr in addresses) {
            disconnectPeer(addr)
        }
    }

    fun getReadyPeerAddresses(): List<String> {
        return activeConnections.filter { it.value.state == PeerLinkState.READY }.keys.toList()
    }

    fun getPeerState(peerIdAddress: String): PeerLinkState {
        return activeConnections[peerIdAddress]?.state ?: PeerLinkState.DISCONNECTED
    }

    fun getPeerMaxPayloadChunkSize(peerIdAddress: String): Int {
        val mtu = activeConnections[peerIdAddress]?.mtu ?: DEFAULT_ATT_MTU
        // ATT write without response payload limit = MTU - 3 byte ATT header
        return maxOf(20, mtu - 3)
    }
}
