package be.rgbclock.remote.net

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class WireTest {
    /** The test values of REMOTE_PROTOCOL.md. */
    @Test
    fun handshake() {
        val handshake = Handshake(
            "correct-horse-battery", "000102030405060708090a0b0c0d0e0f", "f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", "phone-1",
        )
        assertEquals("dd7111f78d1000c6045962a181c0467204f5b1f9419a1165ddb188e837f81165", handshake.loginMac)
        assertEquals("dde0f1a6e8824f7372b0e15ed52c0f80b2d8632d44fb181a0c76971f3f019d9a", handshake.welcomeMac)
        assertEquals("cec568661afab1dfdd74eb6a927bce8804372fe71e5d636adbb406b0b25448d3", handshake.session.toHex())
        assertEquals(
            "4c2a745c5b7f4f3232c75fa9baf5244f7a0d2ee676de1b3b4d9dc726d82dfe4d",
            messageMac(handshake.session, 'C', 0, """{"id":1,"cmd":"ping"}""".toByteArray()),
        )
    }

    /** The example of REMOTE_PROTOCOL.md, with an unknown field. */
    @Test
    fun state() {
        val state = parseState(JSONObject("""
            {"alarmsLocked":false,"new":1,
             "alarms":[{"id":"cfce","enabled":true,"unit":"","hour":6,"minute":59,"type":"weekly","days":["mon","sun"],"volume":50}],
             "units":[
              {"name":"Koen","connected":true,"alarmState":"ringing","nextAlarm":"06:59",
               "radio":{"on":true,"volume":20,"station":"StuBru","text":"Artiest - Titel","signal":80},"light":{"on":false,"brightness":37}},
              {"name":"Unit1","connected":false,"alarmState":"normal","nextAlarm":null,"radio":null,"light":null}]}"""))
        assertEquals(Alarm("cfce", true, "", 6, 59, AlarmType.WEEKLY, setOf(Day.MON, Day.SUN), 50), state.alarms.single())
        assertEquals(AlarmState.RINGING, state.units[0].alarmState)
        assertEquals(Radio(true, 20, "StuBru", "Artiest - Titel", 80), state.units[0].radio)
        assertEquals(ClockUnit("Unit1", false, AlarmState.NORMAL, null, null, null), state.units[1])
        assertNull(state.units[1].nextAlarm)
    }

    /** Volume 0 is only valid from the clock to the app. */
    @Test
    fun onlyChangesAreSent() {
        val old = Alarm("a", true, "", 7, 0, AlarmType.WEEKLY, setOf(Day.MON), 0)
        assertEquals(setOf("id", "hour"), old.copy(hour = 8).changesFrom(old).keySet())
        assertEquals(false, old.toJson().has("volume"))
    }
}
