package be.rgbclock.remote

import android.app.Application
import android.os.SystemClock
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.ProcessLifecycleOwner
import be.rgbclock.remote.net.AndroidNet
import be.rgbclock.remote.net.ClockClient
import be.rgbclock.remote.net.Connection
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch

class RemoteApplication : Application() {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)

    lateinit var settings: Settings
        private set
    lateinit var client: ClockClient
        private set

    override fun onCreate() {
        super.onCreate()
        settings = Settings(this)
        val net = AndroidNet(this) { if (::client.isInitialized) client.retry(byUser = false) }
        client = ClockClient(scope, net, SystemClock::elapsedRealtime)

        scope.launch {
            client.connection.collect { if (it == Connection.Connected) settings.workingHost = settings.load()?.host }
        }
        // Only connected while the app is visible. A rotation does not count as leaving the app
        ProcessLifecycleOwner.get().lifecycle.addObserver(object : DefaultLifecycleObserver {
            override fun onStart(owner: LifecycleOwner) {
                settings.load()?.let(client::start)
            }

            override fun onStop(owner: LifecycleOwner) = client.stop()
        })
    }
}
