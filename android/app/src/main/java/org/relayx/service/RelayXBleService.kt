package org.relayx.service

import android.app.*
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Binder
import android.os.Build
import android.os.IBinder
import android.util.Log
import androidx.core.app.NotificationCompat
import org.relayx.core.RelayXCore
import org.relayx.transport.BleGattClient
import org.relayx.transport.BleGattServer
import org.relayx.transport.BleOutboundPoller
import org.relayx.transport.BlePeerManager
import org.relayx.ui.MainActivity

/**
 * RelayXBleService — Dedicated Android Foreground Service for RelayX Mesh Operation.
 * Runs GATT Server, BLE Advertising, BLE Scanning, GATT Client connection manager,
 * and JNI Outbound Poller continuously in the background with persistent notification.
 */
class RelayXBleService : Service() {

    companion object {
        private const val TAG = "RelayXBleService"
        private const val CHANNEL_ID = "relayx_mesh_channel"
        private const val NOTIFICATION_ID = 1001

        const val ACTION_START_MESH = "org.relayx.action.START_MESH"
        const val ACTION_STOP_MESH = "org.relayx.action.STOP_MESH"
    }

    inner class LocalBinder : Binder() {
        fun getService(): RelayXBleService = this@RelayXBleService
    }

    private val binder = LocalBinder()

    private var node: RelayXCore? = null
    private var blePeerManager: BlePeerManager? = null
    private var gattServer: BleGattServer? = null
    private var gattClient: BleGattClient? = null
    private var outboundPoller: BleOutboundPoller? = null

    private var isMeshActive = false

    override fun onCreate() {
        super.onCreate()
        createNotificationChannel()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val action = intent?.action ?: ACTION_START_MESH
        if (action == ACTION_STOP_MESH) {
            stopMesh()
            stopForeground(STOP_FOREGROUND_REMOVE)
            stopSelf()
            return START_NOT_STICKY
        }

        startForegroundCompat(NOTIFICATION_ID, buildNotification("Starting mesh…"))
        return START_STICKY
    }

    fun initializeMesh(coreNode: RelayXCore) {
        if (isMeshActive) return
        this.node = coreNode

        val manager = BlePeerManager(applicationContext, coreNode)
        val server = BleGattServer(applicationContext, coreNode)
        val client = BleGattClient(applicationContext, coreNode)
        val poller = BleOutboundPoller(coreNode, client)

        this.blePeerManager = manager
        this.gattServer = server
        this.gattClient = client
        this.outboundPoller = poller

        server.startServer()
        server.startAdvertising()
        manager.startPeerDiscovery()
        poller.start()

        isMeshActive = true
        updateNotification("Listening for and relaying nearby alerts")
        Log.i(TAG, "RelayX Mesh Service initialized successfully.")
    }

    fun stopMesh() {
        if (!isMeshActive) return
        isMeshActive = false

        outboundPoller?.stop()
        blePeerManager?.stopPeerDiscovery()
        gattServer?.stopServer()
        gattClient?.disconnectAll()

        outboundPoller = null
        gattServer = null
        gattClient = null
        blePeerManager = null
        node = null

        Log.i(TAG, "RelayX Mesh Service stopped.")
    }

    fun isMeshRunning(): Boolean = isMeshActive

    /** Addresses of BLE peers discovered by the active scanner (empty when mesh is stopped). */
    fun getDiscoveredPeers(): List<String> = blePeerManager?.getDiscoveredPeers() ?: emptyList()

    /** Restarts BLE scanning. Returns false when the mesh is not running or the scan could not start. */
    fun refreshDiscovery(): Boolean {
        val manager = blePeerManager ?: return false
        manager.stopPeerDiscovery()
        return manager.startPeerDiscovery()
    }

    /**
     * Calls startForeground() with the correct FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE
     * flag on API 29+ (Android 10+), where foregroundServiceType must be specified
     * explicitly in code when it is declared in the manifest.
     * Falls back to the no-type overload on older APIs.
     * Wraps in try/catch so a SecurityException is logged rather than crashing the process.
     */
    private fun startForegroundCompat(id: Int, notification: Notification) {
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                startForeground(
                    id,
                    notification,
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE
                )
            } else {
                startForeground(id, notification)
            }
        } catch (e: SecurityException) {
            Log.e(TAG, "startForeground failed — missing BLUETOOTH_CONNECT or FOREGROUND_SERVICE permission: ${e.message}")
        }
    }

    private fun createNotificationChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val name = "RelayX Emergency Mesh Service"
            val desc = "Persistent notifications for RelayX BLE offline mesh networking"
            val importance = NotificationManager.IMPORTANCE_LOW
            val channel = NotificationChannel(CHANNEL_ID, name, importance).apply {
                description = desc
            }
            val notificationManager = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
            notificationManager.createNotificationChannel(channel)
        }
    }

    private fun buildNotification(statusText: String): Notification {
        val intent = Intent(this, MainActivity::class.java).apply {
            flags = Intent.FLAG_ACTIVITY_SINGLE_TOP
        }
        val pendingIntent = PendingIntent.getActivity(
            this, 0, intent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        return NotificationCompat.Builder(this, CHANNEL_ID)
            .setContentTitle("Dino mesh active")
            .setContentText(statusText)
            .setSmallIcon(org.relayx.R.drawable.ic_stat_dino)
            .setContentIntent(pendingIntent)
            .setOngoing(true)
            .setPriority(NotificationCompat.PRIORITY_LOW)
            .build()
    }

    private fun updateNotification(statusText: String) {
        val notificationManager = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        notificationManager.notify(NOTIFICATION_ID, buildNotification(statusText))
    }

    override fun onBind(intent: Intent?): IBinder = binder

    override fun onDestroy() {
        stopMesh()
        super.onDestroy()
    }
}
