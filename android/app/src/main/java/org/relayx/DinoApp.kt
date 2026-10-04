package org.relayx

import android.app.Application
import org.relayx.app.DinoRuntime

/** Application entry point: wires the process-wide runtime before any screen starts. */
class DinoApp : Application() {
    override fun onCreate() {
        super.onCreate()
        DinoRuntime.init(this)
    }
}
