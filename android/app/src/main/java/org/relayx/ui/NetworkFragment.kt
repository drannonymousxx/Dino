package org.relayx.ui

import android.content.res.ColorStateList
import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.content.ContextCompat
import androidx.fragment.app.Fragment
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import android.bluetooth.BluetoothAdapter
import android.content.Intent
import org.relayx.R
import org.relayx.app.DinoRuntime
import org.relayx.databinding.FragmentNetworkBinding
import org.relayx.databinding.ItemPeerBinding

/** Network: live mesh/Bluetooth state and the BLE peers discovered by the running mesh service. */
class NetworkFragment : Fragment() {

    private var _b: FragmentNetworkBinding? = null
    private val b get() = _b!!
    private val adapter = PeerAdapter()

    private val permissionLauncher =
        registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
            DinoRuntime.ensureMesh()
            render()
        }
    private val enableBtLauncher =
        registerForActivityResult(ActivityResultContracts.StartActivityForResult()) {
            DinoRuntime.ensureMesh()
            render()
        }

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, state: Bundle?): View {
        _b = FragmentNetworkBinding.inflate(inflater, container, false)
        return b.root
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        b.list.layoutManager = LinearLayoutManager(requireContext())
        b.list.adapter = adapter
        b.btnRefresh.setOnClickListener {
            DinoRuntime.ensureMesh()
            val ok = DinoRuntime.refreshDiscovery()
            Toast.makeText(
                requireContext(),
                if (ok) R.string.network_scanning else R.string.network_scan_unavailable,
                Toast.LENGTH_SHORT
            ).show()
            render()
        }
        Ui.fadeIn(b.cardMesh)
        Ticker(viewLifecycleOwner, 2000) { render() }
    }

    private fun render() {
        if (_b == null) return
        val ctx = requireContext()
        val radio = DinoRuntime.radioStatus()
        val running = DinoRuntime.isMeshRunning()

        val (detail, badge, color) = when {
            radio == DinoRuntime.Radio.UNSUPPORTED ->
                Triple(R.string.setup_ble_unsupported, R.string.network_mesh_inactive_badge, R.color.mesh_inactive)
            radio == DinoRuntime.Radio.PERMISSIONS_MISSING ->
                Triple(R.string.network_permissions_missing, R.string.network_mesh_inactive_badge, R.color.status_received)
            radio == DinoRuntime.Radio.BLUETOOTH_OFF ->
                Triple(R.string.network_bt_off, R.string.network_mesh_inactive_badge, R.color.status_received)
            running -> Triple(R.string.network_mesh_running, R.string.network_mesh_active_badge, R.color.mesh_active)
            else -> Triple(R.string.network_mesh_starting, R.string.network_mesh_inactive_badge, R.color.mesh_inactive)
        }
        b.tvMeshDetail.setText(detail)
        b.tvBadge.setText(badge)
        b.tvBadge.setBackgroundResource(R.drawable.bg_pill_brand)
        b.tvBadge.backgroundTintList = ColorStateList.valueOf(ContextCompat.getColor(ctx, color))

        when (radio) {
            DinoRuntime.Radio.PERMISSIONS_MISSING -> {
                b.btnMeshAction.visibility = View.VISIBLE
                b.btnMeshAction.setText(R.string.network_grant)
                b.btnMeshAction.setOnClickListener { permissionLauncher.launch(DinoRuntime.runtimePermissions()) }
            }
            DinoRuntime.Radio.BLUETOOTH_OFF -> {
                b.btnMeshAction.visibility = View.VISIBLE
                b.btnMeshAction.setText(R.string.setup_enable_bluetooth)
                b.btnMeshAction.setOnClickListener {
                    enableBtLauncher.launch(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE))
                }
            }
            else -> b.btnMeshAction.visibility = View.GONE
        }

        val peers = DinoRuntime.peers()
        adapter.submit(peers)
        b.tvEmpty.visibility = if (peers.isEmpty()) View.VISIBLE else View.GONE
        b.tvNearbyTitle.text = getString(R.string.network_nearby_count, peers.size)
    }

    override fun onDestroyView() {
        super.onDestroyView()
        _b = null
    }

    private class PeerAdapter : RecyclerView.Adapter<PeerAdapter.VH>() {
        private var items: List<String> = emptyList()

        class VH(val b: ItemPeerBinding) : RecyclerView.ViewHolder(b.root)

        fun submit(list: List<String>) {
            if (list == items) return
            items = list
            notifyDataSetChanged()
        }

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) =
            VH(ItemPeerBinding.inflate(LayoutInflater.from(parent.context), parent, false))

        override fun getItemCount() = items.size

        override fun onBindViewHolder(h: VH, position: Int) {
            h.b.tvName.text = h.b.root.context.getString(R.string.network_peer_fmt, position + 1)
            h.b.tvDetail.text = items[position]
        }
    }
}
