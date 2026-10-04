package org.relayx.app

import android.Manifest
import android.bluetooth.BluetoothManager
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.content.pm.PackageManager
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import androidx.core.content.ContextCompat
import androidx.lifecycle.LiveData
import androidx.lifecycle.MutableLiveData
import org.json.JSONArray
import org.json.JSONObject
import org.relayx.core.RelayXCore
import org.relayx.service.RelayXBleService
import org.relayx.transport.BlePeerManager
import java.io.File
import java.util.concurrent.Executors

/** Lifecycle of the device identity / native node as seen by the UI. */
sealed class SetupState {
    object Idle : SetupState()
    object Initializing : SetupState()
    object Ready : SetupState()
    object NativeUnavailable : SetupState()
    object Corrupted : SetupState()
    data class Failed(val message: String) : SetupState()
}

/** Parsed entry from the native packet metadata JSON. */
data class PacketInfo(
    val messageId: String,
    val state: String,
    val receivedAt: Long,
    val packetType: String,
    val priority: String,
    val originDeviceId: String,
    val blobBytes: Int
)

/** A locally authored alert (payload text is only known on the sending device). */
data class SentAlert(val messageId: String, val category: String, val text: String, val timeMs: Long)

/** A locally recorded app event (identity, mesh and gateway events). */
data class AppEvent(val kind: String, val text: String, val timeMs: Long)

enum class AlertCategory(val code: Int, val label: String) {
    SOS(1, "SOS"),
    MEDICAL(2, "Medical"),
    FIRE(3, "Fire"),
    TRAPPED(4, "Trapped"),
    RESOURCE(5, "Resources"),
    STATUS(6, "Status")
}

/** Priority values mirror relayx::Priority in include/relayx/common/Types.hpp. */
enum class AlertPriority(val code: Int, val label: String) {
    CRITICAL(1, "Critical"),
    HIGH(2, "High"),
    NORMAL(3, "Normal"),
    LOW(4, "Low")
}

/**
 * DinoRuntime — process-wide owner of the native node, identity, and mesh service binding.
 * Wraps the existing RelayXCore JNI / RelayXBleService; contains no mock data.
 */
object DinoRuntime {

    private const val PREFS_NAME = "relayx_sec_prefs"
    private const val KEY_PUB_HEX = "pub_key_hex"
    private const val KEY_PRIV_HEX = "priv_key_hex"
    private const val KEY_DEV_ID = "device_id"
    private const val UI_PREFS = "dino_ui_prefs"
    private const val KEY_ONBOARDED = "onboarding_done"
    private const val KEY_SENT = "sent_alerts"
    private const val KEY_EVENTS = "events"
    private const val KEY_GATEWAY = "gateway_url"
    private const val MAX_LOG = 60

    private lateinit var appContext: Context
    private val executor = Executors.newSingleThreadExecutor()
    private val main = Handler(Looper.getMainLooper())

    private val _state = MutableLiveData<SetupState>(SetupState.Idle)
    val state: LiveData<SetupState> = _state

    private val _packets = MutableLiveData<List<PacketInfo>>(emptyList())
    val packets: LiveData<List<PacketInfo>> = _packets

    private val _events = MutableLiveData<List<AppEvent>>(emptyList())
    val events: LiveData<List<AppEvent>> = _events

    @Volatile var node: RelayXCore? = null
        private set
    @Volatile var deviceId: String = ""
        private set
    @Volatile var pubKeyHex: String = ""
        private set

    private var bleService: RelayXBleService? = null
    private var serviceBound = false

    private val connection = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName?, service: IBinder?) {
            bleService = (service as? RelayXBleService.LocalBinder)?.getService()
            serviceBound = true
            node?.let { bleService?.initializeMesh(it) }
        }

        override fun onServiceDisconnected(name: ComponentName?) {
            bleService = null
            serviceBound = false
        }
    }

    fun init(context: Context) {
        appContext = context.applicationContext
        _events.value = loadEvents()
    }

    // ── UI preferences ─────────────────────────────────────────────────────

    private fun uiPrefs() = appContext.getSharedPreferences(UI_PREFS, Context.MODE_PRIVATE)

    fun isOnboardingDone(): Boolean = uiPrefs().getBoolean(KEY_ONBOARDED, false)
    fun setOnboardingDone() = uiPrefs().edit().putBoolean(KEY_ONBOARDED, true).apply()
    fun gatewayUrl(): String = uiPrefs().getString(KEY_GATEWAY, "http://127.0.0.1:8080") ?: ""
    fun setGatewayUrl(url: String) = uiPrefs().edit().putString(KEY_GATEWAY, url).apply()

    // ── Identity & node ────────────────────────────────────────────────────

    /** Loads or creates the device identity and opens the native node. Safe to call repeatedly. */
    fun initialize() {
        if (_state.value == SetupState.Initializing) return
        if (_state.value == SetupState.Ready && node != null) return
        _state.value = SetupState.Initializing
        executor.execute {
            if (!RelayXCore.isNativeAvailable()) {
                postState(SetupState.NativeUnavailable)
                return@execute
            }
            try {
                val prefs = appContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
                var pubHex = prefs.getString(KEY_PUB_HEX, "") ?: ""
                var privHex = prefs.getString(KEY_PRIV_HEX, "") ?: ""
                var devId = prefs.getString(KEY_DEV_ID, "") ?: ""

                val hasStored = pubHex.isNotEmpty() || privHex.isNotEmpty()
                val validStored = hasStored &&
                    RelayXCore.isValidHex(pubHex, 64) && RelayXCore.isValidHex(privHex, 128)
                if (hasStored && !validStored) {
                    postState(SetupState.Corrupted)
                    return@execute
                }

                var created = false
                if (!validStored) {
                    val identity = RelayXCore.parseIdentityJson(RelayXCore.generateIdentity())
                        ?: throw IllegalStateException("Generated identity JSON parsing failed")
                    pubHex = identity.pubKeyHex
                    privHex = identity.privKeyHex
                    devId = identity.deviceId
                    prefs.edit()
                        .putString(KEY_PUB_HEX, pubHex)
                        .putString(KEY_PRIV_HEX, privHex)
                        .putString(KEY_DEV_ID, devId)
                        .apply()
                    created = true
                }

                val dbFile = File(appContext.filesDir, "relayx_android.db")
                val opened = RelayXCore.openNode(dbFile.absolutePath, pubHex, privHex, false)
                node?.close()
                node = opened
                deviceId = devId
                pubKeyHex = pubHex

                if (created) logEvent("identity", "Secure device identity created")
                refreshPackets()
                main.post { _state.value = SetupState.Ready }
            } catch (e: Exception) {
                postState(SetupState.Failed(e.message ?: "Unknown error"))
            }
        }
    }

    /** Erases the stored identity (after the caller confirmed with the user) and re-initializes. */
    fun resetIdentity() {
        // Must be called on the main thread; flips state immediately so screens never see a stale Ready.
        _state.value = SetupState.Initializing
        executor.execute {
            bleService?.stopMesh()
            node?.close()
            node = null
            deviceId = ""
            pubKeyHex = ""
            appContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).edit().clear().apply()
            main.post {
                _packets.value = emptyList()
                _state.value = SetupState.Idle
                initialize()
            }
        }
    }

    private fun postState(s: SetupState) = main.post { _state.value = s }

    // ── Bluetooth / mesh ───────────────────────────────────────────────────

    enum class Radio { UNSUPPORTED, PERMISSIONS_MISSING, BLUETOOTH_OFF, READY }

    fun radioStatus(): Radio {
        if (!BlePeerManager.isBleSupported(appContext)) return Radio.UNSUPPORTED
        if (!BlePeerManager.hasPermissions(appContext)) return Radio.PERMISSIONS_MISSING
        val adapter = (appContext.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager)?.adapter
        if (adapter == null || !adapter.isEnabled) return Radio.BLUETOOTH_OFF
        return Radio.READY
    }

    /** Permissions to request at runtime: BLE plus (API 33+) notifications for the mesh notification. */
    fun runtimePermissions(): Array<String> {
        val list = BlePeerManager.getRequiredPermissions().toMutableList()
        if (Build.VERSION.SDK_INT >= 33) list.add(Manifest.permission.POST_NOTIFICATIONS)
        return list.toTypedArray()
    }

    fun hasNotificationPermission(): Boolean =
        Build.VERSION.SDK_INT < 33 ||
            ContextCompat.checkSelfPermission(appContext, Manifest.permission.POST_NOTIFICATIONS) ==
            PackageManager.PERMISSION_GRANTED

    /** Starts the foreground mesh service and binds to it. No-op unless the radio is ready. */
    fun ensureMesh() {
        val n = node ?: return
        if (radioStatus() != Radio.READY) return
        if (serviceBound) {
            bleService?.initializeMesh(n)
            return
        }
        val intent = Intent(appContext, RelayXBleService::class.java).apply {
            action = RelayXBleService.ACTION_START_MESH
        }
        try {
            ContextCompat.startForegroundService(appContext, intent)
            appContext.bindService(intent, connection, Context.BIND_AUTO_CREATE)
            logEvent("mesh", "Mesh service started")
        } catch (_: Exception) {
        }
    }

    fun isMeshRunning(): Boolean = bleService?.isMeshRunning() == true
    fun peers(): List<String> = bleService?.getDiscoveredPeers() ?: emptyList()
    fun refreshDiscovery(): Boolean = bleService?.refreshDiscovery() == true

    // ── Alerts ─────────────────────────────────────────────────────────────

    /** Creates, signs and stores a packet through the native core, then refreshes state. */
    fun sendAlert(
        category: AlertCategory,
        priority: AlertPriority,
        text: String,
        callback: (Result<String>) -> Unit
    ) {
        val n = node
        if (n == null) {
            callback(Result.failure(IllegalStateException("Device not ready")))
            return
        }
        executor.execute {
            val result = runCatching {
                val payload = "${category.label}: $text".toByteArray(Charsets.UTF_8)
                n.createAndSignPacket(
                    typeCode = 1, // PacketType::MESSAGE
                    priorityCode = priority.code,
                    ttl = 3,
                    payload = payload
                )
            }
            result.onSuccess { id ->
                saveSent(SentAlert(id, category.label, text, System.currentTimeMillis()))
                logEvent("sent", "${category.label} alert created")
                refreshPackets()
            }
            main.post { callback(result) }
        }
    }

    fun syncGateway(url: String, callback: (Result<Int>) -> Unit) {
        val n = node
        if (n == null) {
            callback(Result.failure(IllegalStateException("Device not ready")))
            return
        }
        executor.execute {
            val result = runCatching {
                val synced = n.syncGateway(url)
                if (synced < 0) throw IllegalStateException("Gateway unreachable")
                synced
            }
            result.onSuccess { logEvent("gateway", "Gateway sync: $it packet(s)") }
            result.onFailure { logEvent("gateway", "Gateway sync failed") }
            refreshPackets()
            main.post { callback(result) }
        }
    }

    fun refreshPackets() {
        val n = node ?: return
        executor.execute {
            val list = runCatching { parsePackets(n.getPacketMetadataJson()) }.getOrDefault(emptyList())
            main.post { _packets.value = list }
        }
    }

    fun parsePackets(json: String): List<PacketInfo> {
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
        return out.sortedByDescending { it.receivedAt }
    }

    fun isMine(p: PacketInfo): Boolean = deviceId.isNotEmpty() && p.originDeviceId == deviceId

    fun sentAlert(messageId: String): SentAlert? = loadSent().firstOrNull { it.messageId == messageId }

    // ── Local logs ─────────────────────────────────────────────────────────

    private fun loadSent(): List<SentAlert> {
        val raw = uiPrefs().getString(KEY_SENT, "[]") ?: "[]"
        return runCatching {
            val arr = JSONArray(raw)
            (0 until arr.length()).map {
                val o = arr.getJSONObject(it)
                SentAlert(o.getString("id"), o.getString("cat"), o.getString("text"), o.getLong("t"))
            }
        }.getOrDefault(emptyList())
    }

    @Synchronized
    private fun saveSent(a: SentAlert) {
        val list = (listOf(a) + loadSent()).take(MAX_LOG)
        val arr = JSONArray()
        list.forEach {
            arr.put(JSONObject().put("id", it.messageId).put("cat", it.category).put("text", it.text).put("t", it.timeMs))
        }
        uiPrefs().edit().putString(KEY_SENT, arr.toString()).apply()
    }

    private fun loadEvents(): List<AppEvent> {
        val raw = uiPrefs().getString(KEY_EVENTS, "[]") ?: "[]"
        return runCatching {
            val arr = JSONArray(raw)
            (0 until arr.length()).map {
                val o = arr.getJSONObject(it)
                AppEvent(o.getString("k"), o.getString("x"), o.getLong("t"))
            }
        }.getOrDefault(emptyList())
    }

    @Synchronized
    private fun logEvent(kind: String, text: String) {
        val list = (listOf(AppEvent(kind, text, System.currentTimeMillis())) + loadEvents()).take(MAX_LOG)
        val arr = JSONArray()
        list.forEach { arr.put(JSONObject().put("k", it.kind).put("x", it.text).put("t", it.timeMs)) }
        uiPrefs().edit().putString(KEY_EVENTS, arr.toString()).apply()
        main.post { _events.value = list }
    }
}
