package org.relayx.transport

import android.bluetooth.*
import android.bluetooth.le.AdvertiseCallback
import android.bluetooth.le.AdvertiseData
import android.bluetooth.le.AdvertiseSettings
import android.bluetooth.le.BluetoothLeAdvertiser
import android.content.Context
import android.os.ParcelUuid
import android.util.Log
import org.relayx.core.RelayXCore
import java.util.UUID

/**
 * BleGattServer — Android BLE Peripheral role for RelayX emergency mesh.
 * Hosts the RelayX GATT Service (0000FE55...), RX/TX characteristics, handles incoming
 * GATT characteristic write requests from remote central peers, and broadcasts advertisements.
 */
class BleGattServer(
    private val context: Context,
    private val coreNode: RelayXCore
) {
    companion object {
        private const val TAG = "BleGattServer"
        val CLIENT_CHARACTERISTIC_CONFIG_UUID: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
    }

    private val bluetoothManager: BluetoothManager? =
        context.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager
    private val bluetoothAdapter: BluetoothAdapter? = bluetoothManager?.adapter

    private var gattServer: BluetoothGattServer? = null
    private var advertiser: BluetoothLeAdvertiser? = null

    private var isAdvertising = false
    private var isServerRunning = false

    private val connectedDevices = mutableSetOf<String>()

    private val advertiseCallback = object : AdvertiseCallback() {
        override fun onStartSuccess(settingsInEffect: AdvertiseSettings?) {
            isAdvertising = true
            Log.i(TAG, "BLE Emergency Advertising started successfully.")
        }

        override fun onStartFailure(errorCode: Int) {
            isAdvertising = false
            Log.e(TAG, "BLE Advertising failed with error code: $errorCode")
        }
    }

    private val gattServerCallback = object : BluetoothGattServerCallback() {
        override fun onConnectionStateChange(device: BluetoothDevice?, status: Int, newState: Int) {
            val devAddress = device?.address ?: return
            if (newState == BluetoothProfile.STATE_CONNECTED) {
                Log.i(TAG, "Peer connected to GATT Server: $devAddress")
                synchronized(connectedDevices) {
                    connectedDevices.add(devAddress)
                }
                RelayXCore.nativeRegisterPeer(coreNode.getHandle(), devAddress)
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                Log.i(TAG, "Peer disconnected from GATT Server: $devAddress")
                synchronized(connectedDevices) {
                    connectedDevices.remove(devAddress)
                }
                RelayXCore.nativeUnregisterPeer(coreNode.getHandle(), devAddress)
            }
        }

        override fun onCharacteristicWriteRequest(
            device: BluetoothDevice?,
            requestId: Int,
            characteristic: BluetoothGattCharacteristic?,
            preparedWrite: Boolean,
            responseNeeded: Boolean,
            offset: Int,
            value: ByteArray?
        ) {
            val devAddress = device?.address ?: return
            val bytes = value ?: ByteArray(0)

            if (characteristic?.uuid == BlePeerManager.RX_CHARACTERISTIC_UUID) {
                if (bytes.isNotEmpty()) {
                    RelayXCore.nativeReceivePeerBytes(coreNode.getHandle(), devAddress, bytes)
                }
                if (responseNeeded) {
                    try {
                        gattServer?.sendResponse(device, requestId, BluetoothGatt.GATT_SUCCESS, offset, value)
                    } catch (e: Exception) {
                        Log.e(TAG, "Failed to send GATT response to $devAddress", e)
                    }
                }
            } else {
                if (responseNeeded) {
                    try {
                        gattServer?.sendResponse(device, requestId, BluetoothGatt.GATT_FAILURE, offset, null)
                    } catch (_: Exception) {}
                }
            }
        }

        override fun onDescriptorWriteRequest(
            device: BluetoothDevice?,
            requestId: Int,
            descriptor: BluetoothGattDescriptor?,
            preparedWrite: Boolean,
            responseNeeded: Boolean,
            offset: Int,
            value: ByteArray?
        ) {
            if (descriptor?.uuid == CLIENT_CHARACTERISTIC_CONFIG_UUID) {
                if (responseNeeded) {
                    try {
                        gattServer?.sendResponse(device, requestId, BluetoothGatt.GATT_SUCCESS, offset, value)
                    } catch (_: Exception) {}
                }
            }
        }
    }

    fun startServer(): Boolean {
        if (!BlePeerManager.hasPermissions(context) || bluetoothAdapter == null || !bluetoothAdapter.isEnabled) {
            return false
        }

        try {
            gattServer = bluetoothManager?.openGattServer(context, gattServerCallback)
            if (gattServer == null) {
                Log.e(TAG, "Unable to open GATT Server.")
                return false
            }

            val service = BluetoothGattService(
                BlePeerManager.SERVICE_UUID,
                BluetoothGattService.SERVICE_TYPE_PRIMARY
            )

            val rxChar = BluetoothGattCharacteristic(
                BlePeerManager.RX_CHARACTERISTIC_UUID,
                BluetoothGattCharacteristic.PROPERTY_WRITE or BluetoothGattCharacteristic.PROPERTY_WRITE_NO_RESPONSE,
                BluetoothGattCharacteristic.PERMISSION_WRITE
            )

            val txChar = BluetoothGattCharacteristic(
                BlePeerManager.TX_CHARACTERISTIC_UUID,
                BluetoothGattCharacteristic.PROPERTY_READ or BluetoothGattCharacteristic.PROPERTY_NOTIFY,
                BluetoothGattCharacteristic.PERMISSION_READ
            )

            val cccDescriptor = BluetoothGattDescriptor(
                CLIENT_CHARACTERISTIC_CONFIG_UUID,
                BluetoothGattDescriptor.PERMISSION_READ or BluetoothGattDescriptor.PERMISSION_WRITE
            )
            txChar.addDescriptor(cccDescriptor)

            service.addCharacteristic(rxChar)
            service.addCharacteristic(txChar)

            val added = gattServer?.addService(service) ?: false
            isServerRunning = added
            return isServerRunning
        } catch (e: SecurityException) {
            Log.e(TAG, "SecurityException starting GATT Server", e)
            return false
        } catch (e: Exception) {
            Log.e(TAG, "Error starting GATT Server", e)
            return false
        }
    }

    fun startAdvertising(): Boolean {
        if (!BlePeerManager.hasPermissions(context) || bluetoothAdapter == null || !bluetoothAdapter.isEnabled) {
            return false
        }

        advertiser = bluetoothAdapter.bluetoothLeAdvertiser
        if (advertiser == null) {
            Log.e(TAG, "BluetoothLeAdvertiser not supported on this device.")
            return false
        }

        val settings = AdvertiseSettings.Builder()
            .setAdvertiseMode(AdvertiseSettings.ADVERTISE_MODE_LOW_LATENCY)
            .setConnectable(true)
            .setTimeout(0)
            .setTxPowerLevel(AdvertiseSettings.ADVERTISE_TX_POWER_HIGH)
            .build()

        val data = AdvertiseData.Builder()
            .setIncludeDeviceName(false) // Omit device name for privacy
            .addServiceUuid(ParcelUuid(BlePeerManager.SERVICE_UUID))
            .build()

        return try {
            advertiser?.startAdvertising(settings, data, advertiseCallback)
            true
        } catch (e: SecurityException) {
            Log.e(TAG, "SecurityException starting advertising", e)
            false
        } catch (e: Exception) {
            Log.e(TAG, "Error starting advertising", e)
            false
        }
    }

    fun stopServer() {
        stopAdvertising()
        try {
            gattServer?.clearServices()
            gattServer?.close()
        } catch (_: Exception) {}
        gattServer = null
        isServerRunning = false
        synchronized(connectedDevices) {
            connectedDevices.clear()
        }
    }

    fun stopAdvertising() {
        if (isAdvertising && advertiser != null) {
            try {
                advertiser?.stopAdvertising(advertiseCallback)
            } catch (_: Exception) {}
            isAdvertising = false
        }
    }

    fun isRunning(): Boolean = isServerRunning
    fun isAdvertisingActive(): Boolean = isAdvertising
    fun getConnectedDeviceCount(): Int = synchronized(connectedDevices) { connectedDevices.size }
}
