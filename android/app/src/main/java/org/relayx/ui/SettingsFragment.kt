package org.relayx.ui

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.Toast
import androidx.appcompat.app.AlertDialog
import androidx.fragment.app.Fragment
import org.relayx.R
import org.relayx.app.DinoRuntime
import org.relayx.databinding.DialogGatewayBinding
import org.relayx.databinding.FragmentSettingsBinding
import org.relayx.databinding.ItemSettingBinding

/** Settings: identity, permissions, notifications, gateway sync, privacy, about, identity reset. */
class SettingsFragment : Fragment() {

    private var _b: FragmentSettingsBinding? = null
    private val b get() = _b!!

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, state: Bundle?): View {
        _b = FragmentSettingsBinding.inflate(inflater, container, false)
        return b.root
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        b.tvProfileId.text = Ui.shortId(DinoRuntime.deviceId)
        b.rowProfile.setOnClickListener { showProfile() }
        b.tvVersion.text = getString(R.string.app_version_fmt, versionName())

        val main = requireActivity() as MainActivity
        addRow(R.drawable.ic_bluetooth, R.string.settings_device_network, R.string.settings_device_network_sub) {
            main.switchTab(R.id.networkFragment)
        }
        addRow(R.drawable.ic_notifications, R.string.settings_notifications, R.string.settings_notifications_sub) {
            openNotificationSettings()
        }
        addRow(R.drawable.ic_shield, R.string.settings_permissions, R.string.settings_permissions_sub) {
            openAppSettings()
        }
        addRow(R.drawable.ic_cloud_sync, R.string.settings_gateway, R.string.settings_gateway_sub) {
            showGatewayDialog()
        }
        addRow(R.drawable.ic_lock, R.string.settings_privacy, R.string.settings_privacy_sub) {
            simpleDialog(R.string.settings_privacy, getString(R.string.settings_privacy_body))
        }
        addRow(R.drawable.ic_info, R.string.settings_about, R.string.settings_about_sub) {
            simpleDialog(R.string.settings_about, getString(R.string.settings_about_body, versionName()))
        }
        addRow(R.drawable.ic_refresh, R.string.settings_reset_identity, R.string.settings_reset_identity_sub) {
            confirmReset()
        }
        for (i in 0 until b.rows.childCount) Ui.fadeIn(b.rows.getChildAt(i), i * 40L)
    }

    private fun addRow(icon: Int, title: Int, sub: Int, onClick: () -> Unit) {
        val row = ItemSettingBinding.inflate(layoutInflater, b.rows, false)
        row.imgIcon.setImageResource(icon)
        row.tvTitle.setText(title)
        row.tvSub.setText(sub)
        row.root.setOnClickListener { onClick() }
        b.rows.addView(row.root)
    }

    private fun versionName(): String = runCatching {
        requireContext().packageManager.getPackageInfo(requireContext().packageName, 0).versionName
    }.getOrNull() ?: "—"

    private fun simpleDialog(title: Int, message: String) {
        AlertDialog.Builder(requireContext())
            .setTitle(title).setMessage(message)
            .setPositiveButton(R.string.dialog_close, null).show()
    }

    private fun showProfile() {
        val text = getString(R.string.profile_body, DinoRuntime.deviceId, DinoRuntime.pubKeyHex)
        AlertDialog.Builder(requireContext())
            .setTitle(R.string.settings_profile_title)
            .setMessage(text)
            .setPositiveButton(R.string.dialog_close, null)
            .setNeutralButton(R.string.profile_copy) { _, _ ->
                val cm = requireContext().getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
                cm.setPrimaryClip(ClipData.newPlainText("Dino device ID", DinoRuntime.deviceId))
                Toast.makeText(requireContext(), R.string.profile_copied, Toast.LENGTH_SHORT).show()
            }
            .show()
    }

    private fun openAppSettings() {
        startActivity(
            Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS)
                .setData(Uri.fromParts("package", requireContext().packageName, null))
        )
    }

    private fun openNotificationSettings() {
        val intent = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS)
                .putExtra(Settings.EXTRA_APP_PACKAGE, requireContext().packageName)
        } else {
            Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS)
                .setData(Uri.fromParts("package", requireContext().packageName, null))
        }
        startActivity(intent)
    }

    private fun showGatewayDialog() {
        val d = DialogGatewayBinding.inflate(layoutInflater)
        d.etUrl.setText(DinoRuntime.gatewayUrl())
        val dialog = AlertDialog.Builder(requireContext())
            .setTitle(R.string.settings_gateway)
            .setMessage(R.string.settings_gateway_msg)
            .setView(d.root)
            .setPositiveButton(R.string.settings_gateway_sync, null)
            .setNegativeButton(R.string.sos_cancel, null)
            .create()
        dialog.setOnShowListener {
            val btn = dialog.getButton(AlertDialog.BUTTON_POSITIVE)
            btn.setOnClickListener {
                val url = d.etUrl.text?.toString()?.trim().orEmpty()
                if (url.isEmpty()) {
                    d.etUrl.error = getString(R.string.settings_gateway_required)
                    return@setOnClickListener
                }
                DinoRuntime.setGatewayUrl(url)
                btn.isEnabled = false
                btn.setText(R.string.settings_gateway_syncing)
                DinoRuntime.syncGateway(url) { r ->
                    dialog.dismiss()
                    if (!isAdded) return@syncGateway
                    val msg = r.fold(
                        onSuccess = { getString(R.string.settings_gateway_done, it) },
                        onFailure = { getString(R.string.settings_gateway_failed, it.message ?: "") }
                    )
                    Toast.makeText(requireContext(), msg, Toast.LENGTH_LONG).show()
                }
            }
        }
        dialog.show()
    }

    private fun confirmReset() {
        AlertDialog.Builder(requireContext())
            .setTitle(R.string.settings_reset_confirm_title)
            .setMessage(R.string.settings_reset_confirm_msg)
            .setPositiveButton(R.string.settings_reset_confirm_yes) { _, _ ->
                DinoRuntime.resetIdentity()
                startActivity(Intent(requireContext(), SetupActivity::class.java))
                requireActivity().finish()
            }
            .setNegativeButton(R.string.settings_reset_cancel, null)
            .show()
    }

    override fun onDestroyView() {
        super.onDestroyView()
        _b = null
    }
}
