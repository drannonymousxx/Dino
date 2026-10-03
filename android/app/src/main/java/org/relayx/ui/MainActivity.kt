package org.relayx.ui

import android.Manifest
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothManager
import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.ServiceConnection
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.view.View
import android.widget.*
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.app.AppCompatActivity
import org.relayx.core.RelayXCore
import org.relayx.service.RelayXBleService
import org.relayx.transport.BlePeerManager
import java.io.File
import java.util.concurrent.Executors

/**
 * MainActivity — Functional Android UI for RelayX Emergency Coordination Mesh.
 * Integrates directly with the native C++20 core engine via JNI, handles
 * runtime BLE permissions, starts the RelayXBleService foreground mesh service,
 * and monitors Bluetooth adapter state transitions.
 */
class MainActivity : AppCompatActivity() {

    private val bgExecutor = Executors.newSingleThreadExecutor()
    private val mainHandler = Handler(Looper.getMainLooper())

    private var node: RelayXCore? = null
    private var activeDeviceId: String = ""
    private var activePubKeyHex: String = ""

    private lateinit var tvStatus: TextView
    private lateinit var tvIdentity: TextView
    private lateinit var tvBleStatus: TextView
    private lateinit var tvPacketsHeader: TextView
    private lateinit var tvPacketsList: TextView
    private lateinit var etMessage: EditText
    private lateinit var spinnerCategory: Spinner
    private lateinit var spinnerPriority: Spinner
    private lateinit var btnSend: Button
    private lateinit var btnSync: Button
    private lateinit var btnResetIdentity: Button
    private lateinit var etGatewayUrl: EditText

    private var bleService: RelayXBleService? = null
    private var isServiceBound = false

    private val serviceConnection = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName?, service: IBinder?) {
            val binder = service as? RelayXBleService.LocalBinder
            bleService = binder?.getService()
            isServiceBound = true
            node?.let { activeNode ->
                bleService?.initializeMesh(activeNode)
            }
        }

        override fun onServiceDisconnected(name: ComponentName?) {
            bleService = null
            isServiceBound = false
        }
    }

    private var isReceiverRegistered = false
    private val bluetoothStateReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context?, intent: Intent?) {
            if (intent?.action == BluetoothAdapter.ACTION_STATE_CHANGED) {
                updateBleStatusDisplay()
            }
        }
    }

    private val blePermissionsLauncher = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) { _ ->
        updateBleStatusDisplay()
        startMeshServiceIfReady()
    }

    companion object {
        private const val PREFS_NAME = "relayx_sec_prefs"
        private const val KEY_PUB_HEX = "pub_key_hex"
        private const val KEY_PRIV_HEX = "priv_key_hex"
        private const val KEY_DEV_ID = "device_id"
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setupUI()
        initNodeAsync()
        checkAndRequestBlePermissions()
    }

    override fun onStart() {
        super.onStart()
        updateBleStatusDisplay()
        if (!isReceiverRegistered) {
            try {
                registerReceiver(bluetoothStateReceiver, IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED))
                isReceiverRegistered = true
            } catch (_: Exception) {}
        }
    }

    override fun onStop() {
        if (isReceiverRegistered) {
            try {
                unregisterReceiver(bluetoothStateReceiver)
                isReceiverRegistered = false
            } catch (_: Exception) {}
        }
        super.onStop()
    }

    private fun checkAndRequestBlePermissions() {
        if (!BlePeerManager.hasPermissions(this)) {
            blePermissionsLauncher.launch(BlePeerManager.getRequiredPermissions())
        }
    }

    private fun updateBleStatusDisplay() {
        runOnUiThreadSafe {
            if (!BlePeerManager.isBleSupported(this)) {
                tvBleStatus.text = "BLE Mesh: Unsupported on this device hardware"
                tvBleStatus.setTextColor(Color.RED)
                return@runOnUiThreadSafe
            }
            if (!BlePeerManager.hasPermissions(this)) {
                tvBleStatus.text = "BLE Mesh: Permissions Missing (Tap to grant)"
                tvBleStatus.setTextColor(Color.MAGENTA)
                return@runOnUiThreadSafe
            }
            val bluetoothManager = getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager
            val adapter = bluetoothManager?.adapter
            if (adapter == null || !adapter.isEnabled) {
                tvBleStatus.text = "BLE Mesh: Bluetooth Disabled (Please turn ON Bluetooth)"
                tvBleStatus.setTextColor(Color.parseColor("#D97706")) // Amber
                return@runOnUiThreadSafe
            }
            val meshActive = bleService?.isMeshRunning() == true
            val statusStr = if (meshActive) "Ready & Active" else "Ready"
            tvBleStatus.text = "BLE Mesh: $statusStr (Adapter Active & Authorized)"
            tvBleStatus.setTextColor(Color.parseColor("#15803D")) // Green
        }
    }

    private fun startMeshServiceIfReady() {
        if (node == null) return
        if (BlePeerManager.hasPermissions(this) && !isServiceBound) {
            val intent = Intent(this, RelayXBleService::class.java).apply {
                action = RelayXBleService.ACTION_START_MESH
            }
            try {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    startForegroundService(intent)
                } else {
                    startService(intent)
                }
                bindService(intent, serviceConnection, Context.BIND_AUTO_CREATE)
            } catch (_: Exception) {}
        }
    }

    private fun setupUI() {
        val rootLayout = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(32, 32, 32, 32)
        }

        val scrollView = ScrollView(this).apply {
            addView(rootLayout)
        }

        // --- HEADER & STATUS ---
        tvStatus = TextView(this).apply {
            text = "RelayX Status: Initializing C++ Engine..."
            textSize = 16f
            setTextColor(Color.DKGRAY)
        }
        rootLayout.addView(tvStatus)

        tvIdentity = TextView(this).apply {
            text = "Device ID: Loading..."
            textSize = 12f
            setPadding(0, 4, 0, 4)
        }
        rootLayout.addView(tvIdentity)

        tvBleStatus = TextView(this).apply {
            text = "BLE Mesh: Checking permissions & Bluetooth state..."
            textSize = 12f
            setPadding(0, 0, 0, 16)
            setOnClickListener {
                if (!BlePeerManager.hasPermissions(this@MainActivity)) {
                    checkAndRequestBlePermissions()
                }
            }
        }
        rootLayout.addView(tvBleStatus)

        // --- SECTION 1: EMERGENCY ALERT CREATION FORM ---
        val section1Title = TextView(this).apply {
            text = "1. CREATE EMERGENCY ALERT"
            textSize = 14f
            setTextColor(Color.BLUE)
            setPadding(0, 16, 0, 8)
        }
        rootLayout.addView(section1Title)

        val catLabel = TextView(this).apply { text = "Category:" }
        rootLayout.addView(catLabel)

        spinnerCategory = Spinner(this)
        val categories = arrayOf(
            "SOS / General Emergency (1)",
            "Medical Assistance (2)",
            "Fire Alert (3)",
            "Trapped Persons (4)",
            "Resource Request (5)",
            "Status Update (6)"
        )
        spinnerCategory.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, categories)
        rootLayout.addView(spinnerCategory)

        val prioLabel = TextView(this).apply { text = "Priority:" }
        rootLayout.addView(prioLabel)

        spinnerPriority = Spinner(this)
        val priorities = arrayOf(
            "CRITICAL (3)",
            "HIGH (2)",
            "DEFAULT (1)",
            "LOW (0)"
        )
        spinnerPriority.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, priorities)
        rootLayout.addView(spinnerPriority)

        etMessage = EditText(this).apply {
            hint = "Enter emergency situation details..."
            minLines = 2
        }
        rootLayout.addView(etMessage)

        btnSend = Button(this).apply {
            text = "Send Emergency Message (Broadcast)"
            setOnClickListener { sendAlert() }
            isEnabled = false
        }
        rootLayout.addView(btnSend)

        btnResetIdentity = Button(this).apply {
            text = "Reset Corrupted Identity"
            visibility = View.GONE
            setOnClickListener { promptResetIdentity() }
        }
        rootLayout.addView(btnResetIdentity)

        // --- SECTION 2: GATEWAY SYNC ---
        val section2Title = TextView(this).apply {
            text = "2. GATEWAY BACKEND SYNC"
            textSize = 14f
            setTextColor(Color.BLUE)
            setPadding(0, 24, 0, 8)
        }
        rootLayout.addView(section2Title)

        etGatewayUrl = EditText(this).apply {
            setText("http://127.0.0.1:8080")
            hint = "Backend URL (e.g. http://127.0.0.1:8080)"
        }
        rootLayout.addView(etGatewayUrl)

        btnSync = Button(this).apply {
            text = "Sync Gateway Now"
            setOnClickListener { syncGateway() }
            isEnabled = false
        }
        rootLayout.addView(btnSync)

        // --- SECTION 3: STORED MESSAGES HISTORY ---
        tvPacketsHeader = TextView(this).apply {
            text = "Stored Packets: 0"
            textSize = 14f
            setTextColor(Color.DKGRAY)
            setPadding(0, 24, 0, 8)
        }
        rootLayout.addView(tvPacketsHeader)

        tvPacketsList = TextView(this).apply {
            text = "No stored emergency messages."
            textSize = 11f
        }
        rootLayout.addView(tvPacketsList)

        setContentView(scrollView)
    }

    private fun initNodeAsync() {
        bgExecutor.execute {
            if (!RelayXCore.isNativeAvailable()) {
                runOnUiThreadSafe {
                    tvStatus.text = "RelayX Status: ERROR — JNI native library unavailable"
                    tvStatus.setTextColor(Color.RED)
                    btnSend.isEnabled = false
                    btnSync.isEnabled = false
                }
                return@execute
            }

            try {
                val prefs = getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
                var pubHex = prefs.getString(KEY_PUB_HEX, "") ?: ""
                var privHex = prefs.getString(KEY_PRIV_HEX, "") ?: ""
                var devId = prefs.getString(KEY_DEV_ID, "") ?: ""

                val hasStoredKeys = pubHex.isNotEmpty() || privHex.isNotEmpty()
                val isValidStored = hasStoredKeys &&
                        RelayXCore.isValidHex(pubHex, 64) &&
                        RelayXCore.isValidHex(privHex, 128)

                if (hasStoredKeys && !isValidStored) {
                    runOnUiThreadSafe {
                        tvStatus.text = "RelayX Status: ERROR — Stored Device Identity Corrupted"
                        tvStatus.setTextColor(Color.RED)
                        tvIdentity.text = "Device ID: CORRUPTED KEY MATERIAL"
                        btnSend.isEnabled = false
                        btnSync.isEnabled = false
                        btnResetIdentity.visibility = View.VISIBLE
                    }
                    return@execute
                }

                if (!isValidStored) {
                    val identityJson = RelayXCore.generateIdentity()
                    val idData = RelayXCore.parseIdentityJson(identityJson)
                        ?: throw IllegalStateException("Generated identity JSON parsing failed")

                    pubHex = idData.pubKeyHex
                    privHex = idData.privKeyHex
                    devId = idData.deviceId

                    prefs.edit()
                        .putString(KEY_PUB_HEX, pubHex)
                        .putString(KEY_PRIV_HEX, privHex)
                        .putString(KEY_DEV_ID, devId)
                        .apply()
                }

                activeDeviceId = devId
                activePubKeyHex = pubHex

                val dbFile = File(filesDir, "relayx_android.db")
                val activeNode = RelayXCore.openNode(
                    dbPath = dbFile.absolutePath,
                    pubKeyHex = pubHex,
                    privKeyHex = privHex,
                    isGateway = false
                )

                node?.close()
                node = activeNode

                val count = activeNode.getStoredPacketCount()
                val metadataJson = activeNode.getPacketMetadataJson()

                runOnUiThreadSafe {
                    tvStatus.text = "RelayX Status: Ready (Node Active)"
                    tvStatus.setTextColor(Color.parseColor("#15803D"))
                    tvIdentity.text = "Device ID: $activeDeviceId\nPub: ${activePubKeyHex.take(16)}..."
                    btnSend.isEnabled = true
                    btnSync.isEnabled = true
                    btnResetIdentity.visibility = View.GONE
                    renderPacketHistory(count, metadataJson)
                    startMeshServiceIfReady()
                }
            } catch (e: Exception) {
                runOnUiThreadSafe {
                    tvStatus.text = "RelayX Status: Initialization Failed — ${e.message}"
                    tvStatus.setTextColor(Color.RED)
                    tvIdentity.text = "Device ID: Initialization Failed"
                    btnSend.isEnabled = false
                    btnSync.isEnabled = false
                }
            }
        }
    }

    private fun sendAlert() {
        val activeNode = node ?: return
        val text = etMessage.text.toString().trim()
        if (text.isEmpty()) {
            Toast.makeText(this, "Please enter message details", Toast.LENGTH_SHORT).show()
            return
        }

        val typeCode = spinnerCategory.selectedItemPosition + 1
        val priorityCode = when (spinnerPriority.selectedItemPosition) {
            0 -> 3 // CRITICAL
            1 -> 2 // HIGH
            2 -> 1 // DEFAULT
            else -> 0 // LOW
        }

        btnSend.isEnabled = false
        bgExecutor.execute {
            try {
                val payload = text.toByteArray(Charsets.UTF_8)
                val msgId = activeNode.createAndSignPacket(
                    typeCode = typeCode,
                    priorityCode = priorityCode,
                    ttl = 3,
                    payload = payload
                )

                val count = activeNode.getStoredPacketCount()
                val metadataJson = activeNode.getPacketMetadataJson()

                runOnUiThreadSafe {
                    etMessage.text.clear()
                    Toast.makeText(this, "Alert Created & Stored! MsgId: ${msgId.take(8)}...", Toast.LENGTH_LONG).show()
                    renderPacketHistory(count, metadataJson)
                    btnSend.isEnabled = true
                }
            } catch (e: Exception) {
                runOnUiThreadSafe {
                    Toast.makeText(this, "Failed to send alert: ${e.message}", Toast.LENGTH_LONG).show()
                    btnSend.isEnabled = true
                }
            }
        }
    }

    private fun syncGateway() {
        val activeNode = node ?: return
        val url = etGatewayUrl.text.toString().trim()
        if (url.isEmpty()) {
            Toast.makeText(this, "Please enter a backend URL", Toast.LENGTH_SHORT).show()
            return
        }

        btnSync.isEnabled = false
        tvStatus.text = "RelayX Status: Syncing with Gateway..."

        bgExecutor.execute {
            try {
                val syncedCount = activeNode.syncGateway(url)
                val count = activeNode.getStoredPacketCount()
                val metadataJson = activeNode.getPacketMetadataJson()

                runOnUiThreadSafe {
                    tvStatus.text = "RelayX Status: Gateway Sync Done ($syncedCount synced)"
                    tvStatus.setTextColor(Color.parseColor("#15803D"))
                    renderPacketHistory(count, metadataJson)
                    btnSync.isEnabled = true
                }
            } catch (e: Exception) {
                runOnUiThreadSafe {
                    tvStatus.text = "RelayX Status: Gateway Sync Failed"
                    tvStatus.setTextColor(Color.RED)
                    Toast.makeText(this, "Sync Error: ${e.message}", Toast.LENGTH_LONG).show()
                    btnSend.isEnabled = true
                    btnSync.isEnabled = true
                }
            }
        }
    }

    private fun promptResetIdentity() {
        AlertDialog.Builder(this)
            .setTitle("Reset Corrupted Device Identity?")
            .setMessage("Your stored device identity is corrupted. Resetting will generate a new device keypair. Proceed?")
            .setPositiveButton("Reset") { _, _ ->
                getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).edit().clear().apply()
                initNodeAsync()
            }
            .setNegativeButton("Cancel", null)
            .show()
    }

    private fun renderPacketHistory(count: Int, metadataJson: String) {
        tvPacketsHeader.text = "Stored Packets: $count"
        if (count == 0 || metadataJson.isEmpty()) {
            tvPacketsList.text = "No stored emergency messages."
            return
        }
        tvPacketsList.text = metadataJson
    }

    private fun runOnUiThreadSafe(action: () -> Unit) {
        if (!isFinishing && !isDestroyed) {
            mainHandler.post(action)
        }
    }

    override fun onDestroy() {
        if (isServiceBound) {
            try {
                unbindService(serviceConnection)
                isServiceBound = false
            } catch (_: Exception) {}
        }
        bgExecutor.shutdown()
        node?.close()
        node = null
        super.onDestroy()
    }
}
