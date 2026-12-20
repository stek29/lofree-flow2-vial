# SPDX-License-Identifier: GPL-2.0-or-later
"""Sleep and wake-up of the whole firmware, seen from outside: the chip stopped or running, restarts, pins, the pin interrupts that
are armed, clock registers, packets to the radio and the touch bar, USB. The only thing touched inside is the firmware's clock
(`Rig.warp`). See README.md.

After EVERY stop the ways back in are tried (`ways_back`), each in a copy of the process.
"""
import os
import pickle

import rig as rigs
from rig import A_DOWN, ALL_UP, SELECT, Results, Rig, forked

ON, TEN = "80 00 65", "80 0a 65"
ROWS = {p: "both" for p in ("A1", "A2", "A3", "A4", "C13")}
ALWAYS = {"C11": "falling", "C15": "rising", "B9": "rising", "C14": "rising"}
VIA = [0xAF, 0x60, 32, 1, *[0] * 31]
ALL_PINS = " ".join(p + str(n) for p, ns in (("A", [*range(1, 11)]), ("B", range(16)), ("C", range(16)), ("D", (2,))) for n in ns
                    if p + str(n) not in ("C6", "C9"))
SCANNED = "A5 A6 A7 B0 B1 B2 B8 B10 B11 B12 B13 B14 B15 C0 C1 C2 C3 C4 C5 C8".split()      # matrix columns, backlight, Caps Lock
SCR = 0xE000ED10

# ---- the ways back in, by reason ---------------------------------------------------------------------------------------
# "wakes": runs on and stays awake (a restart is a way back too). "restart": the chip must restart. Others: nothing is wanted.
WAYS = {"idle": {"key": "wakes", "touch": "wakes", "slider": "wakes", "cable": "wakes"},
        "switched off": {"slider": "restart", "cable": "restart"},
        "low battery": {"cable": "wakes"}}


def reason_of(k):
    """What the stop was for, as seen from outside: rows armed means idle; else the slider says off or not."""
    if "A1" in k.edges():
        return "idle"
    return "switched off" if k.b.slider_at == "off" else "low battery"


def way_in(k, way):
    """Do one thing from the world outside."""
    if way == "key":
        k.key(True)
    elif way == "touch":
        k.byte("touch", 0x80)
    elif way == "slider":
        here = k.b.slider_at
        if here != "off":
            k.slider("off")
        k.slider("wireless" if here == "off" else here)
    elif way == "cable":
        if k.ports["C"].drive.get(15):
            k.cable(False)
        k.cable(True)


def outcome(k, way):
    """Try the way in; "restart", "wakes" (still running 300 ms later), or "no" (nothing, or asleep again)."""
    k.on_stop = None
    way_in(k, way)
    result = k.go(300)
    return {"restart": "restart", "awake": "wakes"}.get(result, "no")


def ways_back(k):
    """Called after each stop: every way back from the table is tried in a copy."""
    reason = reason_of(k)
    bar_on = any(True for _ in k.b.touch.packets)
    signature = (reason, k.b.slider_at, bool(k.ports["C"].drive.get(15)), bar_on)
    if signature in k.tried:
        return
    k.tried.add(signature)
    for way in ("key", "touch", "slider", "cable"):
        want = WAYS[reason].get(way)
        if want is None or (way == "touch" and not bar_on):
            continue
        pid, pipe = forked(lambda out, w=way: out.write(pickle.dumps(outcome(k, w))))
        text = pipe.read()
        os.waitpid(pid, 0)
        got = pickle.loads(text) if text else "died"
        if want == "wakes" and got == "restart":
            got = "wakes"
        k.results(f"stopped for {reason}, slider {k.b.slider_at}, cable {'in' if signature[2] else 'out'}: {way}",
                  got, want)


# ---- helpers -------------------------------------------------------------------------------------------------------
def fall_asleep(k, wait=2500):
    if not k.stopped:
        k.quiet()                   # a known last activity
    k.warp_to(59995)
    return k.go(wait)


def woken(k, ex=None):
    """Until the waking work has sent its first packet."""
    return k.go(1500, lambda: k.when(SELECT[0]) is not None)


def steady_pins():
    return " ".join(p for p in ALL_PINS.split() if p not in SCANNED + ["B7"])    # B7: the connection light, on or off


def settle_hook(k):
    k.on_stop, k.tried, k.checks_clocks = ways_back, set(), True
    return k


# ---- scenarios, wireless, cable out, Bluetooth 1, connected ----------------------------------------------------------
def idle(k, ex):
    """60 s without use."""
    k.warp_to(59800)
    k.mark()
    start = k.idle()
    ex("59 800 ms without use: nothing", (k.go(60), k.sent(), k.bar()), ("awake", [], []))
    ex("end", k.go(1500), "stopped")
    ex("value 10 to the touch bar, ms of idle time", None if k.when(TEN) is None else start + k.when(TEN),
       (60030, 60110))
    ex("touch bar packets", k.bar(), [TEN])
    ex("chip stops, ms of idle time", start + k.since(), (60240, 60310))
    ex("packets to the radio", k.sent(), [])
    ex("armed pins", k.edges(), {**ROWS, **ALWAYS, "A10": "falling"})
    ex("pins while stopped", k.pins("A1 A2 A3 A4 C13 A5 B0 C5 B6 B7 A8 A9 A10 C11 B9 C14 C15 D2 C7 C12"),
       [*(f"{p} in up" for p in ("A1", "A2", "A3", "A4", "C13")), *(f"{p} od low" for p in ("A5", "B0", "C5")),
        "B6 in down", "B7 in down", "A8 in down", "A9 in up", "A10 in up", "C11 in up", "B9 in up", "C14 in up", "C15 in",
        "D2 out low", "C7 out high", "C12 out high"])


def key_wakes(k, ex):
    """a key wakes it; the clocks and the radio pin come back."""
    before, regs = k.pins(steady_pins()), k.registers()
    fall_asleep(k)
    k.mark()
    k.key(True)
    k.go(150)
    ex("report of the key, ms after the press", k.when(A_DOWN), (3, 12))
    ex("only this so far", k.sent(), [A_DOWN])
    woken(k)
    k.go(60)
    ex("waking work, ms after the press", k.when(SELECT[0]), (199, 212))
    ex("packets", k.sent(), [A_DOWN, *SELECT, "a7 80 27"])
    ex("touch bar", k.bar(), [ON])
    now = k.registers()
    ex("no clock left off, SLEEPDEEP off, SysTick on",
       (now["APB1ENR"] & regs["APB1ENR"] == regs["APB1ENR"], now["APB2ENR"] & regs["APB2ENR"] == regs["APB2ENR"],
        now["SLEEPDEEP"], now["SysTick"], now["MAINCLKSRC"]), (True, True, 0, 1, regs["MAINCLKSRC"]))
    ex("pins that differ from before (C11 may keep a pull-up)",
       [b for a, b in zip(before, k.pins(steady_pins())) if a != b and b != "C11 af7 up"], [])
    ex("C11 is the serial pin again", k.pins("C11")[0].startswith("C11 af7"), True)
    k.key(False)
    k.go(50)
    ex("release is sent once, no second press", k.reports(), [A_DOWN, ALL_UP])
    k.mark()
    k.radio(0x60, 0)
    ex("the radio is heard after waking: 60 00 sends it to sleep", k.go(900), "stopped")


def second_sleep(k, ex):
    """A second sleep after the first one: the key is typed on the radio both times, then over USB with the cable in."""
    for turn in ("first", "second"):
        ex(f"{turn} sleep", fall_asleep(k), "stopped")
        k.mark()
        k.key(True)
        k.go(150)
        ex(f"{turn} wake-up: the key is typed on the radio", k.sent()[:1], [A_DOWN])
        k.key(False)
        k.go(50)
        woken(k)
        k.go(300)
        ex(f"{turn} wake-up: running, not stopped", k.stopped, False)
    k.cable(True)
    k.slider("wired")
    k.go(600)
    k.b.host.reports = []
    k.key(True)
    k.go(60)
    k.key(False)
    k.go(60)
    ex("after two sleeps: the key is typed over USB (press, release)", len(k.b.host.reports) >= 2, True)


def touch_wakes(k, ex):
    """one byte from the touch bar. It is lost: the pin isn't the serial input yet."""
    fall_asleep(k)
    k.mark()
    lost0, heard0 = k.uart("touch").lost, k.uart("touch").heard
    u = k.byte("touch", 0x80)
    woken(k)
    ex("waking work after a touch, ms", k.when(SELECT[0]), (199, 212))
    ex("the touch bar's byte was lost", (u.lost - lost0, u.heard - heard0), (1, 0))
    k.go(60)
    ex("packets", k.sent(), [*SELECT, "a7 80 27"])


def byte(k, ex):
    """a byte from the radio runs it for 200 ms. The first byte is lost."""
    fall_asleep(k)
    k.mark()
    u = k.uart("radio")
    lost0, heard0 = u.lost, u.heard
    k.byte("radio", 0x60)
    ex("after one byte from the radio", k.go(900), "stopped")
    ex("stopped again after", k.since(), (195, 212))
    ex("packets, and the byte lost", (k.sent(), k.bar(), u.lost - lost0, u.heard - heard0), ([], [], 1, 0))
    k.mark()
    k.byte("radio", 0x60)
    k.go(20)
    k.radio(0x60, 1)
    k.go(1500, lambda: k.when(SELECT[0]) is not None)
    ex("60 01 20 ms after the byte: waking work", k.when(SELECT[0]), (218, 240))
    fall_asleep(k)
    k.mark()
    k.byte("radio", 0x60)
    k.go(20)
    k.radio(*VIA)
    k.go(1500, lambda: k.when(SELECT[0]) is not None)
    ex("VIA question instead: awake", k.when(SELECT[0]), (195, 240))


def cable_wakes(k, ex):
    """the cable wakes it."""
    fall_asleep(k)
    k.mark()
    k.cable(True)
    ex("cable in while asleep", k.go(400), "awake")
    ex("awake, ms after", k.when(SELECT[0]), (199, 225))


def asleep_wired(k, ex):
    """slider to wired while asleep gives no wake-up; the cable does, and the keyboard is on USB."""
    fall_asleep(k)
    k.slider("wired")
    ex("slider to wired while asleep", k.go(5), "stopped")
    k.mark()
    k.cable(True)
    ex("cable in", k.go(1500, lambda: k.b.host.configured), "awake")
    ex("on USB: the host set it up", k.b.host.configured, True)


def dark(k, ex):
    """the cable is in when the time is over; it stays awake. A key is sent; the cable out stops it."""
    k.cable(True)
    k.go(50)
    k.warp_to(59995)
    k.mark()
    ex("wireless, cable in, idle time over", k.go(900), "awake")
    ex("no value 10 to the touch bar; lights' pins", (TEN in k.bar(), k.pins("B6 A8 D2 A10")),
       (False, ["B6 af2", "A8 af1", "D2 in up", "A10 af7 up"]))
    k.mark()
    k.key(True)
    k.go(50)
    k.key(False)
    k.go(50)
    ex("reports", k.reports(), [A_DOWN, ALL_UP])
    k.quiet()
    k.warp_to(59995)
    k.go(300)
    k.mark()
    k.cable(False)
    ex("dark, cable out", k.go(900), "stopped")
    ex("stopped after", k.since(), (195, 225))


def off(k, ex):
    """slider off without the cable."""
    k.mark()
    k.slider("off")
    ex("slider off, no cable", k.go(1500), "stopped")
    ex("stopped", k.since(), (258, 285))
    ex("packets to the radio", k.sent(), [])
    ex("armed pins", k.edges(), ALWAYS)
    ex("rows and columns", k.pins("A1 C13 A5 B0"), ["A1 in up", "C13 in up", "A5 in up", "B0 in up"])
    k.mark()
    u = k.uart("radio")
    lost0 = u.lost
    k.byte("radio", 0x60)
    ex("byte from the radio", k.go(900), "stopped")
    ex("stopped again after", k.since(), (195, 212))
    ex("the byte was lost", u.lost - lost0, 1)
    k.slider("wireless")
    ex("slider on", k.go(5), "restart")


def off_cable(k, ex):
    """off, then the cable: restart. The cable out stops it."""
    k.slider("off")
    k.go(1500)
    k.cable(True)
    ex("off, cable plugged in", k.go(5), "restart")
    k.go(2500, lambda: k.run_.loops > 1)
    ex("starts again and runs", k.go(700), "awake")
    k.mark()
    k.cable(False)
    ex("cable out", k.go(1000), "stopped")
    ex("stopped after", k.since(), (250, 285))


def flick(k, ex):
    """off and quickly on again: stops with the slider on; only a new off and on restarts."""
    k.mark()
    k.slider("off")
    k.go(60)
    k.slider("wireless")
    ex("off, on again after 60 ms", k.go(900), "stopped")
    k.key(True)
    ex("key", k.go(5), "stopped")
    k.key(False)
    k.slider("off")
    ex("slider off", k.go(5), "stopped")
    k.slider("wireless")
    ex("slider on", k.go(5), "restart")


def cable_early(k, ex):
    """the cable comes after slider off, before the stop: stops with the cable in; out and in restarts."""
    k.mark()
    k.slider("off")
    k.go(150)
    k.cable(True)
    ex("cable plugged in 150 ms after slider off", k.go(900), "stopped")
    k.key(True)
    ex("key", k.go(5), "stopped")
    k.cable(False)
    ex("cable out", k.go(5), "stopped")
    k.cable(True)
    ex("cable in again", k.go(5), "restart")


def start_off(k, ex):
    """started with the slider off, no cable, Bluetooth 1 saved: it connects, then stops."""
    k.slider("off")
    k.go(1500)
    k.slider("wireless")
    ex("restart", k.go(5), "restart")
    k.slider("off")
    k.run_.loops = 0
    k.go(2500, lambda: k.run_.loops > 1)
    k.mark()
    ex("start with the slider off, wireless saved", k.go(2500), "stopped")
    ex("it chose its connection", any(p.startswith("a6 31") for p in k.sent()), True)
    ex("stopped after", k.since(), (540, 600))


def waiting(k, ex):
    """an interrupt waits when the chip is told to stop: it goes through once and stops 200 ms later."""
    write, hit = k.m.core_write, []

    def late(a, size, v):
        write(a, size, v)
        if a == SCR and v & 4 and not hit:
            hit.append(1)
            k.m.pending |= 1 << 46
    k.m.core_write = late
    k.warp_to(59990)
    k.mark()
    ex("an interrupt waits when the chip is told to stop", k.go(1500), "stopped")
    ex("passed through once", k.m.through, 1)
    ex("stopped at the second try", k.since(), (455, 490))


def gives_up(k, ex):
    """connecting for 10 s, then idle sleep within half a second."""
    k.b.radio.link = False
    k.radio(0x5B, 0x33)
    k.go(30)
    k.mark()
    k.warp(9850)
    ex("end", k.go(1500), "stopped")
    ex("A6 11 sent", k.when("a6 11") is not None, True)
    ex("stopped after A6 11", None if k.when("a6 11") is None else round(k.since() - k.when("a6 11"), 1), (370, 440))
    ex("A6 11 ms after the 10 s were over", k.when("a6 11"), (200, 900))


def lit(k, ex):
    """lights' pins while stopped for 'switched off'."""
    fall_asleep(k)
    k.key(True)
    k.go(50)
    k.key(False)
    k.go(450)
    k.slider("off")
    ex("slider off now", k.go(1500), "stopped")
    ex("backlight and Caps Lock pins while stopped", k.pins("A6 A7 C8 B8"),
       ["A6 out low", "A7 out low", "C8 out low", "B8 out low"])


def plug_in(k, ex):
    """What plugging in the cable does, with the battery in: a restart after 'switched off', a wake-up after idle."""
    fall_asleep(k)
    k.cable(True)
    ex("after idle sleep: cable in only wakes", k.go(400), "awake")
    k.cable(False)


def plug_in_off(k, ex):
    k.slider("off")
    k.go(1500)
    k.cable(True)
    ex("after 'switched off': cable in restarts the chip", k.go(5), "restart")


def serial_loss(k, ex):
    """Bytes are lost while a serial pin is a plain input, for both ports. Model check."""
    for name, part, port, pin in (("radio", k.b.radio, "C", 11), ("touch bar", k.b.touch, "A", 10)):
        uart, gpio = part.uart, k.ports[port]
        heard, lost = uart.heard, uart.lost
        uart.send_in(b"\x00")
        k.go(5)
        ex(f"{name}: a byte while the pin is serial arrives", (uart.heard - heard, uart.lost - lost), (1, 0))
        kept = gpio.moder
        gpio.moder = kept & ~(3 << 2 * pin)
        gpio._update()
        uart.send_in(b"\x00")
        k.go(5)
        ex(f"{name}: a byte while the pin is a plain input is lost", (uart.heard - heard, uart.lost - lost), (1, 1))
        gpio.moder = kept
        gpio._update()


# ---- wired, cable in, computer awake ---------------------------------------------------------------------------------
def usb_idle(k, ex):
    """70 s without use on USB: stays awake, with the cable in and out."""
    k.mark()
    k.warp_to(70000)
    ex("USB, 70 s without use", (k.go(300), k.bar()), ("awake", []))
    k.cable(False)
    k.warp(70000)
    ex("cable out as well", (k.go(400), k.bar()), ("awake", []))


def usb_off(k, ex):
    """slider off with the cable in: awake, keys ignored. Cable out: stops."""
    k.mark()
    k.slider("off")
    ex("slider off with the cable in", k.go(400), "awake")
    k.key(True)
    k.go(50)
    ex("key: nothing to the computer", k.b.host.reports, [])
    k.key(False)
    k.go(50)
    k.mark()
    k.cable(False)
    ex("cable out", k.go(900), "stopped")
    ex("stopped after", k.since(), (249, 285))
    ex("packets", k.sent(), [])


def usb_off_on(k, ex):
    """slider off for 5 ms: nothing; for 100 ms: a restart when it is on again."""
    k.slider("off")
    k.go(5)
    k.slider("wired")
    ex("slider off for 5 ms, cable in", k.go(60), "awake")
    k.slider("off")
    k.go(100)
    k.slider("wired")
    ex("off for 100 ms, on again", k.go(60), "restart")


def suspend(k, ago=2900):
    k.b.usb.raise_(usb=1)
    k.go(10)
    k.warp(ago)


def signals(k):
    log, write, names = [], k.b.usb.write, k.b.usb.names

    def logged(o, s, v):
        if names.get(o) == "POWER":
            log.append((k.since(), v & 4))
        write(o, s, v)
    k.b.usb.write = logged
    return log


def usb_sleep(k, ex):
    """the computer sleeps; after 3 s the lights go and the work of going to sleep is done, running on."""
    k.b.host.queue.append(k.b.host.control([0, 3, 1, 0, 0, 0, 0, 0]))       # computer allows waking
    k.go(30)
    k.mark()
    suspend(k)
    k.go(300)
    ex("3000 ms: touch bar", k.bar(), [TEN])
    ex("pins", k.pins("A9 A10 B6 A8 D2"), ["A9 af7 up", "A10 af7 up", "B6 in down", "A8 in down", "D2 out low"])
    k.warp(2900)
    k.go(300)
    ex("again 3000 ms later: more of them, all value 10", (len(k.bar()) >= 2, set(k.bar())), (True, {TEN}))
    k.mark()
    log = signals(k)
    k.key(True)
    k.go(20)
    ex("key: resume signal", [v for _, v in log], [4, 0])
    ex("its length", round(log[1][0] - log[0][0], 1) if len(log) > 1 else None, (1.9, 2.3))
    k.b.usb.raise_(usb=2)
    k.go(600)
    ex("no report during the pause", k.b.host.reports, [])
    k.go(500)
    k.key(False)
    k.go(50)
    ex("report after the pause", [x[2][:4].hex(" ") for x in k.b.host.reports][:2], ["06 00 10 00", "06 00 00 00"])
    ex("computer awake: packets", (k.sent(), k.bar()[-1:]), (["a6 11 b7"], [ON]))
    ex("pins back", k.pins("B6 A8 D2"), ["B6 af2", "A8 af1", "D2 in up"])


# ---- low battery: the radio says 3 % -----------------------------------------------------------------------------------
def low(k, ex):
    """low battery: A6 11 and then stop; only the cable wakes it, without a restart."""
    k.go(1200)                      # the battery light sees the tap and starts its 10 s
    k.mark()
    k.warp(10600)
    ex("low battery sleep", k.go(3000), "stopped")
    ex("packets", k.sent(), ["a6 11 b7"])
    ex("stopped after A6 11", None if k.when("a6 11") is None else round(k.since() - k.when("a6 11"), 1), (370, 440))
    ex("armed pins", k.edges(), ALWAYS)
    k.key(True)
    ex("key", k.go(5), "stopped")
    k.key(False)
    k.mark()
    k.cable(True)
    ex("cable in: awake, no restart", k.go(400), "awake")


def usb_low(k, ex):
    """wired, cable out, low battery: stops. Cable in: USB again, A6 11 and A7. The level (3 %) was read while it was
    wireless: the battery question is asked only then."""
    k.cable(True)
    k.slider("wired")
    k.go(1000)
    k.cable(False)
    k.go(1500)
    k.mark()
    k.warp(10600)
    ex("wired, no cable, low battery", k.go(2500), "stopped")
    k.mark()
    k.cable(True)
    ex("cable in", k.go(900), "awake")
    ex("A7 after the cable, ms", k.when("a7 80 27"), (50, 90))
    ex("packets", k.sent(), ["a6 11 b7", "a7 80 27"])


def backlight_on(k, ex):
    """power-on with the slider off, no cable, USB saved, backlight on. It stops at the first try, with
    A6, A7 and C8 low."""
    k.mark()
    k.go(1500)
    ex("stops", k.stopped, True)
    ex("backlight and Caps Lock pins low while stopped", k.pins("A6 A7 C8"), ["A6 out low", "A7 out low", "C8 out low"])
    for what, do in (("slider to wired", lambda: k.slider("wired")), ("slider to wireless", lambda: k.slider("wireless")),
                     ("cable in", lambda: k.cable(True))):
        pid, pipe = forked(lambda out, d=do: out.write(pickle.dumps((d(), k.go(300))[1])))
        text = pipe.read()
        os.waitpid(pid, 0)
        ex(what, pickle.loads(text) if text else "died", "restart")
    pid, pipe = forked(lambda out: out.write(pickle.dumps((k.b.pressed.add((0, 0)), k.cable(True), k.go(1500), k.go(1500), k.m.ended)[4])))
    text = pipe.read()
    os.waitpid(pid, 0)
    ex("Esc held while the cable goes in: the ROM bootloader", (pickle.loads(text) or "")[:10] if text else "died",
       "in the ROM")


GROUPS = {
    "wireless": [idle, key_wakes, second_sleep, touch_wakes, byte, cable_wakes, asleep_wired, dark, off, off_cable, flick, cable_early,
                 start_off, waiting, gives_up, lit, plug_in, plug_in_off, serial_loss],
    "wired": [usb_idle, usb_off, usb_off_on, usb_sleep],
    "wireless-low": [low, usb_low],
    "backlight": [backlight_on],
}
MAKERS = {"wireless": dict(), "wired": dict(position="wired", cable=True), "wireless-low": dict(battery=3),
          "backlight": dict(position="off")}
NAMES = {f.__name__.replace("_", "-"): (g, f) for g, fs in GROUPS.items() for f in fs}


class SleepRig(Rig):
    def settle(self, wait=1500):
        super().settle(wait)
        return settle_hook(self)


class OffRig(SleepRig):
    """Powered on with the slider off: it may stop before it has settled."""

    def settle(self, wait=1500):
        self.on_stop, self.tried, self.checks_clocks = ways_back, set(), True
        return self


def spec(image, symbols, settings, wanted=None):
    """{group: (make, functions)} for rig.run_groups. `wanted`: scenario names (as `sleep-NAME`) or None for all."""
    out = {}
    for group, functions in GROUPS.items():
        chosen = [f for f in functions if wanted is None or "sleep-" + f.__name__.replace("_", "-") in wanted]

        def make(g=group):
            return (OffRig if g == "backlight" else SleepRig)(image, symbols, settings, **MAKERS[g])
        out[group] = make, chosen
    return out


# ---- faults for the self-test: each must be noticed by the scenario named with it --------------------------------------
def _mask_lines(k, lines):
    exti = k.m.exti
    write = exti.write
    mask = sum(1 << n for n in lines)

    def masked(offset, size, value):
        if exti.names.get(offset) in ("IMR", "RTSR", "FTSR"):
            value &= ~mask
        write(offset, size, value)
    exti.write = masked


def fault_slider(k):
    _mask_lines(k, (9, 14))


def fault_cable(k):
    _mask_lines(k, (15,))


def fault_rows(k):
    _mask_lines(k, (1, 2, 3, 4, 13))


def fault_sleepdeep(k):
    write = k.m.core_write

    def sticky(a, size, v):
        if a == SCR and k.m.stops:
            v |= 4
        write(a, size, v)
    k.m.core_write = sticky


def fault_clock(k):
    rcc = k.m.blocks[0x40010C00 >> 10]
    write = rcc.write

    def lost(offset, size, value):
        if rcc.names.get(offset) == "APB2ENR" and k.m.stops:
            value &= ~8                 # UART3, the radio's, isn't switched on again
        write(offset, size, value)
    rcc.write = lost


def fault_radio_pin(k):
    gpio = k.ports["C"]
    write = gpio.write

    def kept(offset, size, value):
        if k.m.stops and gpio.names.get(offset) == "MODER":
            value = value & ~(3 << 22) | gpio.moder & 3 << 22
        write(offset, size, value)
    gpio.write = kept


def fault_c7(k):
    def touched(_):
        k.ports["C"].odr &= ~(1 << 7)
    k.on_stop = lambda r, was=k.on_stop: (touched(r), was(r))


FAULTS = {"slider not armed": (fault_slider, off), "cable not armed": (fault_cable, cable_wakes)}


def run_faults(image, symbols, settings, workers=2):
    """Each fault is put in a settled keyboard and its scenario run; it must report at least one FAIL. Returns the lines
    and whether all were noticed."""
    k = SleepRig(image, symbols, settings).settle()
    out, running, lines, noticed = list(FAULTS), {}, [], []

    def work(name):
        def go(pipe):
            fault, function = FAULTS[name]
            fault(k)
            results = Results(False)
            k.results = results
            try:
                function(k, results)
            except Exception as error:
                results.bad += 1
                results.lines.append(f"{error!r}")
            pipe.write(pickle.dumps((results.bad, results.lines[:2])))
        return go
    while out or running:
        if out and len(running) < workers:
            name = out.pop(0)
            pid, pipe = forked(work(name))
            running[pid] = name, pipe
            continue
        pid, _ = os.wait()
        name, pipe = running.pop(pid)
        text = pipe.read()
        bad, first = pickle.loads(text) if text else (0, ["died"])
        good = bad > 0
        noticed.append(good)
        lines.append(f"== {name}: {'noticed' if good else 'NOT NOTICED'} ==   " + " | ".join(l.splitlines()[0] for l in first))
    return lines, all(noticed)
