package pl.kovoiler.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import pl.kovoiler.app.link.Message
import pl.kovoiler.app.link.OilerStatus
import pl.kovoiler.app.link.PidResult
import pl.kovoiler.app.link.Protocol
import pl.kovoiler.app.obd.ObdPids
import pl.kovoiler.app.ui.doseDistanceM

/** Linie skopiowane z testu firmware app_link.c na komputerze. */
class ProtocolTest {
    @Test fun hello() {
        val m = Protocol.parse("HELLO kovoiler 2 Dec 25 2026\r") as Message.Hello
        assertEquals(Protocol.VERSION, m.protocol)
        assertEquals("Dec 25 2026", m.build)
    }

    @Test fun param() {
        val m = Protocol.parse("PRM pulse_ms 300 20 3000 300 ms") as Message.Param
        assertEquals(300, m.param.value)
        assertEquals(3000, m.param.max)
        assertEquals("ms", m.param.unit)
        val noUnit = Protocol.parse("PRM log_level 1 0 2 1 -") as Message.Param
        assertEquals("", noUnit.param.unit)
        assertEquals(Message.ParamsEnd(false), Protocol.parse("END PARAMS 0"))
    }

    @Test fun status() {
        val line = "STA t=12345 spd=52 spd_age=120 spd_sim=0 tmp=215 tmp_sim=0 bat=138 odo=- dist=420 dose=1000 " +
            "run=1 doses=2 pulse=300 valve=1 pulses=102 left=7 oil=2244 obd_req=10 obd_resp=0 obd_to=0 can=ok saved=0"
        val s = OilerStatus.from((Protocol.parse(line) as Message.Status).fields)
        assertEquals(52, s.speedKmh)
        assertEquals(21.5, s.temperatureC!!, 0.001)
        assertEquals(13.8, s.batteryV!!, 0.001)
        assertEquals(null, s.odometerKm)
        assertEquals(580, s.metersToDose)
        assertEquals(300, s.pulseMs)
        assertTrue(s.pumpOn)
        assertEquals(102, s.pumpStrokes)
        assertEquals(7, s.seriesLeft)
        assertEquals(2.244, s.oilUsedMl!!, 0.0001)
        assertEquals("ok", s.can)
        assertTrue(s.counting)
        assertEquals(false, s.configSaved)
    }

    @Test fun pid() {
        val m = Protocol.parse("PID 0C 1A F8") as Message.Pid
        assertEquals(0x0C, m.pid)
        val bytes = (m.result as PidResult.Data).bytes
        assertEquals(1726.0, ObdPids.info(0x0C).decode(bytes)!!, 0.001)
        assertEquals(PidResult.NoResponse, (Protocol.parse("PID 5C NR") as Message.Pid).result)
        assertEquals(PidResult.Refused(0x12), (Protocol.parse("PID 99 NEG 12") as Message.Pid).result)
    }

    @Test fun okErr() {
        assertEquals(Message.Ok("SET", listOf("oil_ml_1000km", "15")), Protocol.parse("OK SET oil_ml_1000km 15"))
        assertEquals(Message.Err("SET", "foo unknown parameter"), Protocol.parse("ERR SET foo unknown parameter"))
    }

    @Test fun commands() {
        assertEquals("OBD 0C,05,11 1000", Protocol.obd(listOf(0x0C, 0x05, 0x11), 1000))
        assertEquals("SIM SPEED OFF", Protocol.simSpeed(null))
        assertEquals("PUMP 100", Protocol.pump(100))
    }

    /** Te same wartości co w teście firmware oiler_dose_distance_m(). */
    @Test fun doseDistance() {
        assertEquals(1000, doseDistanceM(22, 22))
        assertEquals(2000, doseDistanceM(22, 11))
        assertEquals(200000, doseDistanceM(200, 1))
    }

    @Test fun supportMap() {
        // BE 1F A8 13: typowa odpowiedź na PID 00
        val s = ObdPids.decodeSupport(0x00, listOf(0xBE, 0x1F, 0xA8, 0x13))
        assertTrue(0x01 in s && 0x0C in s && 0x0D in s && 0x20 in s)
        assertTrue(0x02 !in s)
    }
}
