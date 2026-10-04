package org.relayx.ui

import android.bluetooth.BluetoothAdapter
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.provider.Settings
import android.view.View
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.app.AppCompatActivity
import org.relayx.R
import org.relayx.app.DinoRuntime
import org.relayx.app.SetupState
import org.relayx.databinding.ActivitySetupBinding

/**
 * Device setup: creates / loads the secure identity through the native core, requests Bluetooth
 * permissions, checks the adapter, then hands over to the main app. Every failure state is shown
 * with an actionable button; nothing is mocked.
 */
class SetupActivity : AppCompatActivity() {

    private lateinit var binding: ActivitySetupBinding
    private var advanced = false

    private val permissionLauncher =
        registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { render() }

    private val enableBluetoothLauncher =
        registerForActivityResult(ActivityResultContracts.StartActivityForResult()) { render() }

    override fun onCreate(savedInstanceState: Bundle?) {
        setTheme(R.style.Theme_Dino)
        super.onCreate(savedInstanceState)
        binding = ActivitySetupBinding.inflate(layoutInflater)
        setContentView(binding.root)
        DinoRuntime.state.observe(this) { render() }
        DinoRuntime.initialize()
    }

    override fun onResume() {
        super.onResume()
        render()
    }

    private fun render() {
        if (advanced) return
        when (val s = DinoRuntime.state.value) {
            null, SetupState.Idle, SetupState.Initializing -> showLoading()
            SetupState.Ready -> renderReady()
            SetupState.NativeUnavailable -> showError(
                getString(R.string.err_native_unavailable), getString(R.string.setup_retry)
            ) { DinoRuntime.initialize() }
            SetupState.Corrupted -> showError(
                getString(R.string.err_identity_corrupted), getString(R.string.settings_reset_identity)
            ) { confirmReset() }
            is SetupState.Failed -> showError(
                getString(R.string.err_generic) + "\n" + s.message, getString(R.string.setup_retry)
            ) { DinoRuntime.initialize() }
        }
    }

    private fun showLoading() {
        setDino(R.drawable.dino_calm)
        binding.tvTitle.setText(R.string.setup_title)
        binding.tvDesc.setText(R.string.setup_initializing)
        binding.progress.visibility = View.VISIBLE
        binding.tvIdentity.visibility = View.GONE
        binding.btnPrimary.visibility = View.GONE
        binding.btnSecondary.visibility = View.GONE
    }

    private fun showError(message: String, actionLabel: String, action: () -> Unit) {
        setDino(R.drawable.dino_worried)
        binding.tvTitle.setText(R.string.setup_failed)
        binding.tvDesc.text = message
        binding.progress.visibility = View.GONE
        binding.tvIdentity.visibility = View.GONE
        binding.btnPrimary.visibility = View.VISIBLE
        binding.btnPrimary.text = actionLabel
        binding.btnPrimary.setOnClickListener { action() }
        binding.btnSecondary.visibility = View.GONE
    }

    private fun renderReady() {
        binding.progress.visibility = View.GONE
        binding.tvIdentity.visibility = View.VISIBLE
        binding.tvIdentity.text = getString(R.string.setup_device_id_fmt, DinoRuntime.deviceId)

        when (DinoRuntime.radioStatus()) {
            DinoRuntime.Radio.PERMISSIONS_MISSING -> {
                setDino(R.drawable.dino_smartphone)
                binding.tvTitle.setText(R.string.setup_permission_title)
                binding.tvDesc.setText(R.string.setup_permission_desc)
                binding.btnPrimary.visibility = View.VISIBLE
                binding.btnPrimary.setText(R.string.setup_grant)
                binding.btnPrimary.setOnClickListener {
                    permissionLauncher.launch(DinoRuntime.runtimePermissions())
                }
                showSkip(
                    getString(R.string.setup_skip_bluetooth)
                )
            }
            DinoRuntime.Radio.BLUETOOTH_OFF -> {
                setDino(R.drawable.dino_thoughtful)
                binding.tvTitle.setText(R.string.setup_bt_off_title)
                binding.tvDesc.setText(R.string.setup_bt_disabled)
                binding.btnPrimary.visibility = View.VISIBLE
                binding.btnPrimary.setText(R.string.setup_enable_bluetooth)
                binding.btnPrimary.setOnClickListener {
                    enableBluetoothLauncher.launch(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE))
                }
                showSkip(getString(R.string.setup_skip_bluetooth))
            }
            DinoRuntime.Radio.UNSUPPORTED -> {
                setDino(R.drawable.dino_thoughtful)
                binding.tvTitle.setText(R.string.setup_ble_unsupported_title)
                binding.tvDesc.setText(R.string.setup_ble_unsupported)
                binding.btnPrimary.visibility = View.VISIBLE
                binding.btnPrimary.setText(R.string.setup_continue)
                binding.btnPrimary.setOnClickListener { proceed() }
                binding.btnSecondary.visibility = View.GONE
            }
            DinoRuntime.Radio.READY -> {
                setDino(R.drawable.dino_confident)
                binding.tvTitle.setText(R.string.setup_ready)
                binding.tvDesc.setText(R.string.setup_ready_desc)
                binding.btnPrimary.visibility = View.GONE
                binding.btnSecondary.visibility = View.GONE
                proceed()
            }
        }
    }

    private fun showSkip(label: String) {
        binding.btnSecondary.visibility = View.VISIBLE
        binding.btnSecondary.text = label
        binding.btnSecondary.setOnClickListener { proceed() }
    }

    private fun setDino(res: Int) {
        if (binding.imgDino.tag != res) {
            binding.imgDino.tag = res
            binding.imgDino.setImageResource(res)
            binding.imgDino.alpha = 0f
            binding.imgDino.animate().alpha(1f).setDuration(250).start()
        }
    }

    private fun proceed() {
        if (advanced) return
        advanced = true
        DinoRuntime.ensureMesh()
        startActivity(Intent(this, MainActivity::class.java))
        @Suppress("DEPRECATION")
        overridePendingTransition(android.R.anim.fade_in, android.R.anim.fade_out)
        finish()
    }

    private fun confirmReset() {
        AlertDialog.Builder(this)
            .setTitle(R.string.settings_reset_confirm_title)
            .setMessage(R.string.settings_reset_confirm_msg)
            .setPositiveButton(R.string.settings_reset_confirm_yes) { _, _ -> DinoRuntime.resetIdentity() }
            .setNegativeButton(R.string.settings_reset_cancel, null)
            .show()
    }
}
