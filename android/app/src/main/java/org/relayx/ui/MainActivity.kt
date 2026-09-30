package org.relayx.ui

import android.os.Bundle
import android.widget.Button
import android.widget.EditText
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import org.relayx.core.RelayXCore
import java.io.File

/**
 * MainActivity — Minimal Android UI displaying RelayX node status and allowing
 * emergency packet submission and gateway sync via the native C++ JNI core.
 */
class MainActivity : AppCompatActivity() {

    private var node: RelayXCore? = null
    private lateinit var tvStatus: TextView
    private lateinit var tvPackets: TextView
    private lateinit var etMessage: EditText
    private lateinit var btnSend: Button
    private lateinit var btnSync: Button

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        
        val dbFile = File(filesDir, "relayx_android.db")
        try {
            node = RelayXCore.openNode(dbFile.absolutePath)
        } catch (e: Exception) {
            e.printStackTrace()
        }

        setupUI()
        updateDashboard()
    }

    private fun setupUI() {
        // Build UI programmatically for zero external XML layout dependency
        val container = android.widget.LinearLayout(this).apply {
            orientation = android.widget.LinearLayout.VERTICAL
            setPadding(32, 32, 32, 32)
        }

        tvStatus = TextView(this).apply {
            text = "RelayX Status: Initializing..."
            textSize = 18f
        }
        container.addView(tvStatus)

        etMessage = EditText(this).apply {
            hint = "Enter emergency message..."
        }
        container.addView(etMessage)

        btnSend = Button(this).apply {
            text = "Broadcast Emergency Alert"
            setOnClickListener { sendAlert() }
        }
        container.addView(btnSend)

        btnSync = Button(this).apply {
            text = "Sync to Gateway Backend"
            setOnClickListener { syncGateway() }
        }
        container.addView(btnSync)

        tvPackets = TextView(this).apply {
            text = "Stored Packets: 0"
            textSize = 14f
        }
        container.addView(tvPackets)

        setContentView(container)
    }

    private fun sendAlert() {
        val text = etMessage.text.toString().trim()
        if (text.isEmpty()) return

        val activeNode = node ?: run {
            Toast.makeText(this, "Native node not initialized", Toast.LENGTH_SHORT).show()
            return
        }

        try {
            val msgId = activeNode.createAndSignPacket(
                typeCode = 1,     // MESSAGE
                priorityCode = 3, // CRITICAL
                ttl = 3,
                payload = text.toByteArray(Charsets.UTF_8)
            )
            Toast.makeText(this, "Packet Created: ${msgId.take(8)}...", Toast.LENGTH_SHORT).show()
            etMessage.text.clear()
            updateDashboard()
        } catch (e: Exception) {
            Toast.makeText(this, "Error: ${e.message}", Toast.LENGTH_LONG).show()
        }
    }

    private fun syncGateway() {
        val activeNode = node ?: return
        try {
            val count = activeNode.syncGateway("http://10.0.2.2:8080")
            Toast.makeText(this, "Synced $count packets to gateway", Toast.LENGTH_SHORT).show()
            updateDashboard()
        } catch (e: Exception) {
            Toast.makeText(this, "Sync failed: ${e.message}", Toast.LENGTH_LONG).show()
        }
    }

    private fun updateDashboard() {
        val activeNode = node
        if (activeNode != null) {
            val ver = try { RelayXCore.getVersion() } catch (e: Exception) { "Native v0.1.0" }
            tvStatus.text = "RelayX Status: Ready ($ver)"
            val count = activeNode.getStoredPacketCount()
            val metaJson = activeNode.getPacketMetadataJson()
            tvPackets.text = "Stored Packets: $count\n\nMetadata JSON:\n$metaJson"
        } else {
            tvStatus.text = "RelayX Status: Standalone Mode (Native unavailable)"
        }
    }

    override fun onDestroy() {
        node?.close()
        node = null
        super.onDestroy()
    }
}
