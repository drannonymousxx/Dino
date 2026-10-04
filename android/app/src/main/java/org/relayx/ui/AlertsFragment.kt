package org.relayx.ui

import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.ArrayAdapter
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AlertDialog
import androidx.core.content.ContextCompat
import androidx.fragment.app.Fragment
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import org.relayx.R
import org.relayx.app.AlertCategory
import org.relayx.app.AlertPriority
import org.relayx.app.DinoRuntime
import org.relayx.app.PacketInfo
import org.relayx.databinding.DialogNewAlertBinding
import org.relayx.databinding.FragmentAlertsBinding
import org.relayx.databinding.ItemAlertBinding

/** Alerts: filterable list of stored packets (from the native store) plus alert composition. */
class AlertsFragment : Fragment() {

    private enum class Filter { ALL, ACTIVE, RECEIVED, HISTORY }

    private var _b: FragmentAlertsBinding? = null
    private val b get() = _b!!
    private var filter = Filter.ALL
    private val adapter = AlertAdapter { showDetail(it) }

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, state: Bundle?): View {
        _b = FragmentAlertsBinding.inflate(inflater, container, false)
        return b.root
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        b.list.layoutManager = LinearLayoutManager(requireContext())
        b.list.adapter = adapter

        val chips = mapOf(
            Filter.ALL to b.chipAll, Filter.ACTIVE to b.chipActive,
            Filter.RECEIVED to b.chipReceived, Filter.HISTORY to b.chipHistory
        )
        val gap = resources.getDimensionPixelSize(R.dimen.spacing_s)
        chips.entries.forEachIndexed { i, (f, chip) ->
            chip.layoutParams = LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f).apply {
                if (i > 0) marginStart = gap
            }
            chip.setOnClickListener { filter = f; render() }
        }

        b.btnSendSos.setOnClickListener { Ui.confirmSos(this) }
        b.btnCustom.setOnClickListener { showComposer() }
        DinoRuntime.packets.observe(viewLifecycleOwner) { render() }
        Ui.fadeIn(b.list)
    }

    override fun onResume() {
        super.onResume()
        DinoRuntime.refreshPackets()
    }

    private fun render() {
        if (_b == null) return
        val ctx = context ?: return
        val all = DinoRuntime.packets.value.orEmpty()
        val shown = when (filter) {
            Filter.ALL -> all
            Filter.ACTIVE -> all.filter { Ui.isActive(it) }
            Filter.RECEIVED -> all.filter { Ui.isReceived(it) }
            Filter.HISTORY -> all.filter { Ui.isHistory(it) }
        }
        listOf(
            Filter.ALL to b.chipAll, Filter.ACTIVE to b.chipActive,
            Filter.RECEIVED to b.chipReceived, Filter.HISTORY to b.chipHistory
        ).forEach { (f, chip) ->
            val on = f == filter
            chip.setBackgroundResource(if (on) R.drawable.bg_pill_brand else R.drawable.bg_chip_off)
            chip.setTextColor(ContextCompat.getColor(ctx, if (on) R.color.white else R.color.text_secondary))
        }
        b.tvListTitle.setText(if (filter == Filter.ALL) R.string.alerts_recent else filterTitle())
        adapter.submit(shown)
        b.tvEmpty.visibility = if (shown.isEmpty()) View.VISIBLE else View.GONE
    }

    private fun filterTitle() = when (filter) {
        Filter.ACTIVE -> R.string.alerts_tab_active
        Filter.RECEIVED -> R.string.alerts_tab_received
        else -> R.string.alerts_tab_history
    }

    private fun showComposer() {
        val ctx = requireContext()
        val d = DialogNewAlertBinding.inflate(layoutInflater)
        d.spinnerCategory.adapter = ArrayAdapter(
            ctx, android.R.layout.simple_spinner_dropdown_item, AlertCategory.values().map { it.label }
        )
        d.spinnerPriority.adapter = ArrayAdapter(
            ctx, android.R.layout.simple_spinner_dropdown_item, AlertPriority.values().map { it.label }
        )
        val dialog = AlertDialog.Builder(ctx)
            .setTitle(R.string.alerts_send_new)
            .setView(d.root)
            .setPositiveButton(R.string.alerts_send, null)
            .setNegativeButton(R.string.sos_cancel, null)
            .create()
        dialog.setOnShowListener {
            dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener {
                val text = d.etMessage.text?.toString()?.trim().orEmpty()
                if (text.isEmpty()) {
                    d.tilMessage.error = getString(R.string.alerts_message_required)
                    return@setOnClickListener
                }
                it.isEnabled = false
                DinoRuntime.sendAlert(
                    AlertCategory.values()[d.spinnerCategory.selectedItemPosition],
                    AlertPriority.values()[d.spinnerPriority.selectedItemPosition],
                    text
                ) { r ->
                    dialog.dismiss()
                    if (!isAdded) return@sendAlert
                    val msg = r.fold(
                        onSuccess = { getString(R.string.sos_created) },
                        onFailure = { e -> getString(R.string.sos_failed, e.message ?: "") }
                    )
                    Toast.makeText(ctx, msg, Toast.LENGTH_LONG).show()
                }
            }
        }
        dialog.show()
    }

    private fun showDetail(p: PacketInfo) {
        val sent = DinoRuntime.sentAlert(p.messageId)
        val lines = buildString {
            sent?.let { append(it.category).append(": ").append(it.text).append("\n\n") }
            append(getString(R.string.detail_status, statusLabel(p))).append('\n')
            append(getString(R.string.detail_priority, p.priority)).append('\n')
            append(getString(R.string.detail_origin, if (DinoRuntime.isMine(p)) getString(R.string.detail_this_device) else p.originDeviceId)).append('\n')
            append(getString(R.string.detail_received, Ui.timeAgo(Ui.toMillis(p.receivedAt)))).append('\n')
            append(getString(R.string.detail_size, p.blobBytes)).append('\n')
            append(getString(R.string.detail_id, p.messageId))
        }
        AlertDialog.Builder(requireContext())
            .setTitle(sent?.let { "${it.category} alert" } ?: getString(R.string.alert_incoming_title))
            .setMessage(lines)
            .setPositiveButton(R.string.dialog_close, null)
            .show()
    }

    private fun statusLabel(p: PacketInfo) = getString(
        when {
            Ui.isHistory(p) -> R.string.alerts_tab_history
            Ui.isActive(p) -> R.string.alerts_tab_active
            else -> R.string.alerts_tab_received
        }
    )

    override fun onDestroyView() {
        super.onDestroyView()
        _b = null
    }

    private class AlertAdapter(val onClick: (PacketInfo) -> Unit) : RecyclerView.Adapter<AlertAdapter.VH>() {
        private var items: List<PacketInfo> = emptyList()

        class VH(val b: ItemAlertBinding) : RecyclerView.ViewHolder(b.root)

        fun submit(list: List<PacketInfo>) {
            items = list
            notifyDataSetChanged()
        }

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) =
            VH(ItemAlertBinding.inflate(LayoutInflater.from(parent.context), parent, false))

        override fun getItemCount() = items.size

        override fun onBindViewHolder(h: VH, position: Int) {
            val p = items[position]
            val ctx = h.b.root.context
            val sent = DinoRuntime.sentAlert(p.messageId)
            val cat = sent?.category

            val (icon, tileBg, tint) = when (cat) {
                "Fire" -> Triple(R.drawable.ic_fire, R.drawable.bg_circle_amber, R.color.status_received)
                "Medical" -> Triple(R.drawable.ic_medical, R.drawable.bg_circle_green, R.color.status_resolved)
                "Trapped", "Resources", "Status" -> Triple(R.drawable.ic_group, R.drawable.bg_circle_violet, R.color.status_history)
                else -> Triple(R.drawable.ic_warning, R.drawable.bg_circle_tint, R.color.dino_red)
            }
            h.b.imgIcon.setImageResource(icon)
            h.b.imgIcon.setBackgroundResource(tileBg)
            h.b.imgIcon.setColorFilter(ContextCompat.getColor(ctx, tint))

            h.b.tvTitle.text = if (sent != null) "${sent.category} alert" else ctx.getString(R.string.alert_incoming_title)
            h.b.tvSub.text = sent?.text
                ?: ctx.getString(R.string.alert_incoming_from, Ui.shortId(p.originDeviceId))
            h.b.tvTime.text = ctx.getString(R.string.alert_time_priority, Ui.timeAgo(Ui.toMillis(p.receivedAt)), p.priority)

            val (label, bg, color) = when {
                Ui.isHistory(p) -> Triple(R.string.alerts_tab_history, R.drawable.bg_pill_violet, R.color.status_history)
                Ui.isActive(p) -> Triple(R.string.alerts_tab_active, R.drawable.bg_pill_tint, R.color.dino_red)
                else -> Triple(R.string.alerts_tab_received, R.drawable.bg_pill_amber, R.color.status_received)
            }
            h.b.tvStatus.setText(label)
            h.b.tvStatus.setBackgroundResource(bg)
            h.b.tvStatus.setTextColor(ContextCompat.getColor(ctx, color))
            h.b.root.setOnClickListener { onClick(p) }
        }
    }
}
