package be.rgbclock.remote.net

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.os.Build
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.suspendCancellableCoroutine
import java.net.Inet4Address
import kotlin.coroutines.resume

data class FoundClock(val name: String, val host: String, val port: Int)

/** Searches with mDNS as long as the flow is collected. */
fun discoverClocks(context: Context): Flow<FoundClock> = callbackFlow {
    val manager = context.getSystemService(NsdManager::class.java)
    val services = Channel<NsdServiceInfo>(Channel.UNLIMITED)
    val listener = object : NsdManager.DiscoveryListener {
        override fun onServiceFound(service: NsdServiceInfo) {
            services.trySend(service)
        }
        override fun onServiceLost(service: NsdServiceInfo) = Unit
        override fun onDiscoveryStarted(type: String) = Unit
        override fun onDiscoveryStopped(type: String) = Unit
        override fun onStartDiscoveryFailed(type: String, error: Int) {
            close()
        }
        override fun onStopDiscoveryFailed(type: String, error: Int) = Unit
    }
    // Older Android versions can only resolve one at a time
    launch {
        for (service in services) manager.resolve(service)?.let { send(it) }
    }
    manager.discoverServices("_rgbclock._tcp", NsdManager.PROTOCOL_DNS_SD, listener)
    awaitClose {
        // Throws when the discovery did not start
        runCatching { manager.stopServiceDiscovery(listener) }
    }
}

@Suppress("DEPRECATION")
private suspend fun NsdManager.resolve(service: NsdServiceInfo): FoundClock? = suspendCancellableCoroutine { result ->
    resolveService(service, object : NsdManager.ResolveListener {
        override fun onServiceResolved(info: NsdServiceInfo) {
            val addresses = if (Build.VERSION.SDK_INT >= 34) info.hostAddresses else listOfNotNull(info.host)
            val address = addresses.firstOrNull { it is Inet4Address } ?: addresses.firstOrNull()
            if (result.isActive) result.resume(address?.hostAddress?.let { FoundClock(info.serviceName, it, info.port) })
        }

        override fun onResolveFailed(info: NsdServiceInfo, error: Int) {
            if (result.isActive) result.resume(null)
        }
    })
}
