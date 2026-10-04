package org.relayx.ui

import android.content.res.ColorStateList
import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import androidx.core.content.ContextCompat
import androidx.fragment.app.Fragment
import org.relayx.R
import org.relayx.app.DinoRuntime
import org.relayx.databinding.FragmentHomeBinding

/** Dashboard: live peer count, active alerts, SOS shortcut, mesh status and latest alert. */
class HomeFragment : Fragment() {

    private var _b: FragmentHomeBinding? = null
    private val b get() = _b!!

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, state: Bundle?): View {
        _b = FragmentHomeBinding.inflate(inflater, container, false)
        return b.root
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        val main = requireActivity() as MainActivity
        b.tvDevice.text = getString(R.string.home_device_fmt, Ui.shortId(DinoRuntime.deviceId))
        b.btnSos.setOnClickListener { Ui.confirmSos(this) }
        b.cardSos.setOnClickListener { Ui.confirmSos(this) }
        b.tileDevices.setOnClickListener { main.switchTab(R.id.networkFragment) }
        b.tileAlerts.setOnClickListener { main.switchTab(R.id.alertsFragment) }
        b.cardMesh.setOnClickListener { main.switchTab(R.id.networkFragment) }
        b.cardRecent.setOnClickListener { main.switchTab(R.id.alertsFragment) }

        listOf(b.tileDevices, b.tileAlerts, b.cardSos, b.cardMesh, b.cardRecent)
            .forEachIndexed { i, v -> Ui.fadeIn(v, i * 60L) }

        DinoRuntime.packets.observe(viewLifecycleOwner) { renderPackets() }
        Ticker(viewLifecycleOwner, 2000) { renderMesh() }
    }

    private fun renderPackets() {
        val packets = DinoRuntime.packets.value.orEmpty()
        b.tvAlertCount.text = packets.count { Ui.isActive(it) || Ui.isReceived(it) }.toString()
        val latest = packets.firstOrNull()
        if (latest == null) {
            b.tvRecentDesc.setText(R.string.home_recent_alerts_desc)
        } else {
            val sent = DinoRuntime.sentAlert(latest.messageId)
            val title = sent?.let { "${it.category}: ${it.text}" }
                ?: getString(R.string.alert_incoming_from, Ui.shortId(latest.originDeviceId))
            b.tvRecentDesc.text = "$title\n${Ui.timeAgo(Ui.toMillis(latest.receivedAt))}"
        }
    }

    private fun renderMesh() {
        if (_b == null) return
        val ctx = requireContext()
        b.tvDeviceCount.text = DinoRuntime.peers().size.toString()
        val (text, color) = when {
            DinoRuntime.isMeshRunning() -> R.string.home_mesh_active to R.color.mesh_active
            DinoRuntime.radioStatus() == DinoRuntime.Radio.BLUETOOTH_OFF ->
                R.string.home_mesh_bt_off to R.color.status_received
            DinoRuntime.radioStatus() == DinoRuntime.Radio.PERMISSIONS_MISSING ->
                R.string.home_mesh_no_permission to R.color.status_received
            else -> R.string.home_mesh_inactive to R.color.mesh_inactive
        }
        b.tvMeshStatus.setText(text)
        b.dotMesh.backgroundTintList = ColorStateList.valueOf(ContextCompat.getColor(ctx, color))
    }

    override fun onDestroyView() {
        super.onDestroyView()
        _b = null
    }
}
