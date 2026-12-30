package be.rgbclock.remote.net

import org.json.JSONObject
import java.io.BufferedInputStream
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.net.Socket
import java.security.MessageDigest
import java.security.SecureRandom
import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

fun hmac(key: ByteArray, text: ByteArray): ByteArray =
    Mac.getInstance("HmacSHA256").run {
        init(SecretKeySpec(key, "HmacSHA256"))
        doFinal(text)
    }

fun ByteArray.toHex(): String = joinToString("") { "%02x".format(it) }

/** The keys of one connection, see "Aanmelden" in REMOTE_PROTOCOL.md. */
class Handshake(password: String, clockNonce: String, appNonce: String, clientId: String) {
    private val key = password.toByteArray()
    private val both = ":$clockNonce:$appNonce:$clientId"

    val loginMac = hmac(key, "client$both".toByteArray()).toHex()
    val welcomeMac = hmac(key, "server$both".toByteArray()).toHex()
    val session = hmac(key, "session$both".toByteArray())
}

fun messageMac(session: ByteArray, direction: Char, number: Long, body: ByteArray): String =
    hmac(session, "$direction$number:".toByteArray() + body).toHex()

/** Trying again without a change by the user makes no sense. */
class RefusedException(val problem: Problem) : IOException(problem.name)

/** The clock reported an error, or broke the rules of the protocol. */
class ProtocolException(message: String) : IOException(message)

/**
 * The signed lines on one socket. All functions block.
 * One thread at a time may read, and one (other) thread at a time may write.
 */
class Wire private constructor(private val socket: Socket) {
    private val input = BufferedInputStream(socket.getInputStream(), 16 * 1024)
    private val output = socket.getOutputStream()
    private lateinit var session: ByteArray
    private var sent = 0L
    private var received = 0L

    fun write(body: String) {
        val bytes = body.toByteArray()
        writeLine(messageMac(session, 'C', sent++, bytes).toByteArray() + ' '.code.toByte() + bytes)
    }

    /** Checks the bytes as received, before anything is done with the JSON. */
    fun read(): JSONObject {
        val line = readLine()
        if (line.size <= MAC_LENGTH || line[MAC_LENGTH] != ' '.code.toByte()) throw ProtocolException("invalid line")
        val body = line.copyOfRange(MAC_LENGTH + 1, line.size)
        val expected = messageMac(session, 'S', received, body).toByteArray()
        if (!MessageDigest.isEqual(expected, line.copyOf(MAC_LENGTH))) throw ProtocolException("invalid mac")
        received++
        return JSONObject(String(body, Charsets.UTF_8))
    }

    private fun login(password: String, clientId: String) {
        val hello = readPlain("hello")
        if (hello.optInt("protocol") != 1) throw RefusedException(Problem.OTHER_VERSION)

        val nonce = ByteArray(16).also { SecureRandom().nextBytes(it) }.toHex()
        val handshake = Handshake(password, hello.getString("nonce"), nonce, clientId)
        val login = JSONObject().put("type", "login").put("clientId", clientId).put("nonce", nonce).put("mac", handshake.loginMac)
        writeLine(login.toString().toByteArray())

        val welcome = readPlain("welcome")
        if (!MessageDigest.isEqual(handshake.welcomeMac.toByteArray(), welcome.getString("mac").toByteArray())) {
            throw RefusedException(Problem.NOT_THE_CLOCK)
        }
        session = handshake.session
    }

    private fun readPlain(type: String): JSONObject {
        val json = JSONObject(String(readLine(), Charsets.UTF_8))
        if (json.optString("type") == "error") {
            val code = json.optString("code")
            if (code == "wrong_password") throw RefusedException(Problem.WRONG_PASSWORD)
            throw ProtocolException(code)
        }
        if (json.optString("type") != type) throw ProtocolException("no $type")
        return json
    }

    private fun writeLine(line: ByteArray) {
        output.write(line + '\n'.code.toByte())
        output.flush()
    }

    private fun readLine(): ByteArray {
        val line = ByteArrayOutputStream()
        while (true) {
            val byte = input.read()
            if (byte < 0) throw IOException("closed")
            if (byte == '\n'.code) return line.toByteArray()
            if (line.size() >= MAX_LINE) throw ProtocolException("line too long")
            line.write(byte)
        }
    }

    companion object {
        private const val MAC_LENGTH = 64
        private const val MAX_LINE = 1024 * 1024

        /** Logs in on a connected socket. */
        fun open(socket: Socket, password: String, clientId: String, timeoutMs: Int): Wire {
            socket.tcpNoDelay = true
            socket.soTimeout = timeoutMs
            val wire = Wire(socket)
            wire.login(password, clientId)
            return wire
        }
    }
}
