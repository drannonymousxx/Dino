package org.relayx.ui

import android.content.Intent
import android.os.Bundle
import androidx.appcompat.app.AppCompatActivity
import androidx.navigation.NavOptions
import androidx.navigation.fragment.NavHostFragment
import org.relayx.R
import org.relayx.app.DinoRuntime
import org.relayx.app.SetupState
import org.relayx.databinding.ActivityMainBinding

/**
 * Main shell: nav host + bottom navigation for Home, Alerts, Network, Activity and Settings.
 * Identity, node and mesh service are owned by [DinoRuntime]; if the process was restarted
 * (e.g. from the foreground notification) the user is routed back through setup first.
 */
class MainActivity : AppCompatActivity() {

    private lateinit var binding: ActivityMainBinding

    override fun onCreate(savedInstanceState: Bundle?) {
        setTheme(R.style.Theme_Dino)
        super.onCreate(savedInstanceState)

        if (DinoRuntime.state.value != SetupState.Ready) {
            startActivity(Intent(this, SetupActivity::class.java))
            finish()
            return
        }

        binding = ActivityMainBinding.inflate(layoutInflater)
        setContentView(binding.root)

        val host = supportFragmentManager.findFragmentById(R.id.nav_host_fragment) as NavHostFragment
        val navController = host.navController

        val options = NavOptions.Builder()
            .setLaunchSingleTop(true)
            .setPopUpTo(navController.graph.startDestinationId, false)
            .setEnterAnim(android.R.anim.fade_in)
            .setExitAnim(android.R.anim.fade_out)
            .setPopEnterAnim(android.R.anim.fade_in)
            .setPopExitAnim(android.R.anim.fade_out)
            .build()

        binding.bottomNav.setOnItemSelectedListener { item ->
            if (navController.currentDestination?.id != item.itemId) {
                navController.navigate(item.itemId, null, options)
            }
            true
        }
        binding.bottomNav.setOnItemReselectedListener { }
        navController.addOnDestinationChangedListener { _, destination, _ ->
            if (binding.bottomNav.selectedItemId != destination.id) {
                binding.bottomNav.menu.findItem(destination.id)?.isChecked = true
            }
        }

        // Keep the mesh running while the app is in use (no-op if radio isn't ready).
        DinoRuntime.ensureMesh()
    }

    override fun onStart() {
        super.onStart()
        if (DinoRuntime.state.value == SetupState.Ready) DinoRuntime.ensureMesh()
    }

    /** Lets child screens jump to another tab, keeping the bottom bar in sync. */
    fun switchTab(destinationId: Int) {
        binding.bottomNav.selectedItemId = destinationId
    }
}
