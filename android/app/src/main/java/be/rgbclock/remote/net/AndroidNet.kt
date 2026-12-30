package be.rgbclock.remote.net

import android.content.Context
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import java.net.InetAddress
import java.net.Socket

/**
 * Uses the wifi for the clock, because Android may prefer mobile data when the wifi has no internet.
 * With a VPN the default network is used, so the clock can also be reached from outside.
 */
class AndroidNet(context: Context, private val onWifi: () -> Unit) : Net {
    private val manager = context.getSystemService(ConnectivityManager::class.java)

    @Volatile
    private var wifi: Network? = null

    init {
        val request = NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_WIFI).build()
        manager.registerNetworkCallback(request, object : ConnectivityManager.NetworkCallback() {
            override fun onAvailable(network: Network) {
                wifi = network
                onWifi()
            }

            override fun onLost(network: Network) {
                if (wifi == network) wifi = null
            }
        })
    }

    override fun createSocket(): Socket = network()?.socketFactory?.createSocket() ?: Socket()

    override fun resolve(host: String): InetAddress = network()?.getByName(host) ?: InetAddress.getByName(host)

    private fun network(): Network? {
        val active = manager.getNetworkCapabilities(manager.activeNetwork)
        return if (active?.hasTransport(NetworkCapabilities.TRANSPORT_VPN) == true) null else wifi
    }
}
