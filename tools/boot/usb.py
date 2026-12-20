# SPDX-License-Identifier: GPL-2.0-or-later
"""USB device block (Mentor type, as in the public hal_usb_lld.c) and a small host on the other end of the cable."""
from chip import Block

EP0_OUT, EP0_IN, EP0_SENTSTALL, EP0_END, EP0_SETUPEND, EP0_STALL, EP0_SVDOUT, EP0_SVDEND = (1 << b for b in range(8))


class Usb(Block):
    STORED = ("FADDR", "POWER", "INCSR2", "OUTCSR2", "INMAXP")
    CLOCK = ("AHBENR1", 1)
    IRQ = 14

    def __init__(self, m, name, rcc, sfm, port_a):
        self.sfm, self.port_a = sfm, port_a
        super().__init__(m, name, rcc)

    def reset(self):
        super().reset()
        self.r["INDEX"] = 0
        self.csr0 = 0
        self.ended = False
        self.intrusb = self.intrin = self.introut = 0
        self.tx, self.rx = [[] for _ in range(16)], [[] for _ in range(16)]
        self.ready = [None] * 16            # packets the firmware has handed over
        self.out_csr, self.out_max = [0] * 16, [0] * 16
        self.in_stall = [False] * 16
        self._lines()

    def attached(self):
        """Would a host see the keyboard? PHY on, clocks on, A11 and A12 given to the USB block."""
        rcc, port = self.rcc.r, self.port_a
        return bool(self.sfm.r.get("USBPCON", 0) & 2 and rcc.get("USBCLKENR", 0) and rcc.get("USBFIFOCLKENR", 0)
                    and rcc.get("AHBENR1", 0) & 2 and port.moder >> 22 & 15 == 0b1010 and port.afr[1] >> 12 & 0xFF == 0x33
                    and self.r.get("INTRUSBE", 0) & 4)

    def _lines(self):
        self.m.line(self.IRQ, self.intrusb & self.r.get("INTRUSBE", 0) or self.intrin & self.r.get("INTRINE", 0)
                    or self.introut & self.r.get("INTROUTE", 0))

    def raise_(self, usb=0, in_=0, out=0):
        self.intrusb |= usb
        self.intrin |= in_
        self.introut |= out
        self._lines()

    def bus_reset(self):
        self.csr0, self.ended = 0, False
        self.r["FADDR"] = 0
        self.ready = [None] * 16
        self.raise_(usb=4)

    # firmware side: the interrupt registers clear when read
    def get_INTRUSB(self):
        v, self.intrusb = self.intrusb, 0
        self._lines()
        return v

    def get_INTRIN(self):
        v, self.intrin = self.intrin, 0
        self._lines()
        return v

    def get_INTROUT(self):
        v, self.introut = self.introut, 0
        self._lines()
        return v

    def _enable(self, name, v):
        self.r[name] = v
        self._lines()

    def set_INTRUSBE(self, v): self._enable("INTRUSBE", v)
    def set_INTRINE(self, v): self._enable("INTRINE", v)
    def set_INTROUTE(self, v): self._enable("INTROUTE", v)
    def set_INDEX(self, v): self.r["INDEX"] = v & 15
    def set_OUTMAXP(self, v): self.out_max[self.r["INDEX"]] = v * 8
    def get_FRAMEL(self): return int(self.m.ms) & 0xFF
    def get_FRAMEH(self): return int(self.m.ms) >> 8 & 7

    def set_CSR0_INCSR1(self, v):
        ep = self.r["INDEX"]
        if ep:
            if v & 8:                       # FLUSHFIFO
                self.tx[ep], self.ready[ep] = [], None
            self.in_stall[ep] = bool(v & 0x10)
            if v & 1:
                self.ready[ep], self.tx[ep] = bytes(self.tx[ep]), []
            return
        if v & EP0_SVDOUT:
            self.csr0 &= ~EP0_OUT
        if v & EP0_SVDEND:
            self.csr0 &= ~EP0_SETUPEND
        if not v & EP0_SENTSTALL:
            self.csr0 &= ~EP0_SENTSTALL
        if v & EP0_IN:
            self.ready[0], self.tx[0] = bytes(self.tx[0]), []
            self.csr0 |= EP0_IN
        if v & EP0_END:
            self.ended = True
        if v & EP0_STALL:
            self.csr0 |= EP0_STALL

    def get_CSR0_INCSR1(self):
        ep = self.r["INDEX"]
        return self.csr0 if not ep else (self.ready[ep] is not None) | self.in_stall[ep] << 4

    def set_OUTCSR1(self, v):
        ep = self.r["INDEX"]
        if v & 0x10:
            self.rx[ep] = []
        self.out_csr[ep] = v & 0x20 | self.out_csr[ep] & v & 1

    def get_OUTCSR1(self): return self.out_csr[self.r["INDEX"]]
    def get_COUNT0_OUTCOUNTL(self): return len(self.rx[self.r["INDEX"]]) & 0xFF
    def get_OUTCOUNTH(self): return len(self.rx[self.r["INDEX"]]) >> 8

    def read(self, offset, size):
        if 0x20 <= offset < 0x60:
            fifo = self.rx[offset - 0x20 >> 2]
            return fifo.pop(0) if fifo else 0
        return super().read(offset, size)

    def write(self, offset, size, value):
        if 0x20 <= offset < 0x60:
            self.tx[offset - 0x20 >> 2].append(value & 0xFF)
            return
        super().write(offset, size, value)


class Host:
    """A computer: finds the keyboard, sets it up the usual way, then collects what its endpoints send."""
    STEP_US = 125

    def __init__(self, m, usb):
        self.m, self.usb = m, usb
        self.plugged = True
        m.resettable.append(self)

    def reset(self):
        self.configured = False
        self.reports = []           # (ms, endpoint, bytes)
        self.descriptors = {}
        self.ins, self.outs = [], []
        self.failed = None
        self.job = self._enumerate()
        self.queue = []
        self.m.after(self.STEP_US, self._step)

    def _step(self):
        usb = self.usb
        if self.plugged:
            if not usb.attached():
                if self.configured or self.descriptors:
                    self.m.note("USB: keyboard left the bus")
                    self.configured, self.descriptors = False, {}
                self.job = self._enumerate()
            elif self.job:
                try:
                    next(self.job)
                except StopIteration:
                    self.job = None
            elif self.queue:
                self.job = self.queue.pop(0)
            if self.configured:
                for ep in self.ins:
                    if usb.ready[ep] is not None:
                        self.reports.append((self.m.ms, ep, usb.ready[ep]))
                        usb.ready[ep] = None
                        usb.raise_(in_=1 << ep)
        self.m.after(self.STEP_US, self._step)

    def _wait(self, ms):
        end = self.m.ms + ms
        while self.m.ms < end:
            yield

    def _until(self, test, what, ms=500):
        end = self.m.ms + ms
        while not test():
            if self.m.ms > end:
                self.failed = what
                self.m.note(f"USB: no answer, {what}")
                return False
            yield
        return True

    def control(self, setup, data=b"", result=None):
        """One control transfer on endpoint 0."""
        usb, name = self.usb, bytes(setup).hex(" ")
        if usb.csr0 & EP0_OUT:
            usb.csr0 |= EP0_SETUPEND
        usb.ended, usb.ready[0] = False, None
        usb.csr0 = usb.csr0 & ~(EP0_IN | EP0_STALL) | EP0_OUT
        usb.rx[0] = list(setup)
        usb.raise_(in_=1)
        length, answer = setup[6] | setup[7] << 8, b""

        def stalled():
            if usb.csr0 & EP0_STALL:
                usb.csr0 = usb.csr0 & ~EP0_STALL | EP0_SENTSTALL
                usb.raise_(in_=1)
                return True
        if not (yield from self._until(lambda: not usb.csr0 & EP0_OUT, f"setup {name}")):
            return
        if setup[0] & 0x80:
            while len(answer) < length:
                if not (yield from self._until(lambda: usb.csr0 & (EP0_IN | EP0_STALL), f"data for {name}")):
                    return
                if stalled():
                    break
                packet, usb.ready[0] = usb.ready[0], None
                answer += packet
                usb.csr0 &= ~EP0_IN
                usb.raise_(in_=1)
                yield
                if len(packet) < 64:
                    break
        elif data:
            for i in range(0, len(data), 64):
                usb.rx[0] = list(data[i:i + 64])
                usb.csr0 |= EP0_OUT
                usb.raise_(in_=1)
                if not (yield from self._until(lambda: not usb.csr0 & EP0_OUT, f"data of {name}")):
                    return
        if not stalled():
            if not usb.ended:               # the host closes the transfer before the firmware does
                yield
                if not usb.ended:
                    usb.csr0 |= EP0_SETUPEND
            usb.raise_(in_=1)               # status stage done
        yield
        if result is not None:
            result.append(answer)

    def _get(self, kind, index, length, request=0x80, w_index=0):
        box = []
        yield from self.control([request, 6, index, kind, w_index, 0, length & 0xFF, length >> 8], result=box)
        if box:
            self.descriptors[kind, index, w_index if kind == 0x22 else 0] = box[0]
            return box[0]
        return b""

    def _enumerate(self):
        yield from self._wait(100)          # the time a host must wait after plug-in
        self.m.note("USB: host sees the keyboard, resets the bus")
        self.usb.bus_reset()
        yield from self._wait(20)
        yield from self._get(1, 0, 64)
        yield from self.control([0, 5, 7, 0, 0, 0, 0, 0])
        yield from self._wait(2)
        device = yield from self._get(1, 0, 18)
        short = yield from self._get(2, 0, 9)
        if len(device) != 18 or len(short) != 9:
            self.failed = self.failed or "short descriptors"
            self.m.note("USB: the keyboard's descriptors can't be read")
            return
        config = yield from self._get(2, 0, short[2] | short[3] << 8)
        if self.usb.r.get("FADDR") != 7:
            self.m.warnings["USB address not set after SET_ADDRESS"] += 1
        interfaces, i = [], 0
        self.ins, self.outs, self.sizes = [], [], {}
        while i < len(config):
            if config[i + 1] == 4:
                interfaces.append([config[i + 2], 0])
            elif config[i + 1] == 0x21:
                interfaces[-1][1] = config[i + 7] | config[i + 8] << 8
            elif config[i + 1] == 5:
                address = config[i + 2]
                (self.ins if address & 0x80 else self.outs).append(address & 15)
                self.sizes[address] = config[i + 4]
            i += config[i] or 99
        for s in device[14:16]:
            if s:
                yield from self._get(3, s, 255)
        yield from self.control([0, 9, 1, 0, 0, 0, 0, 0])
        for number, size in interfaces:
            yield from self.control([0x21, 10, 0, 0, number, 0, 0, 0])
            yield from self._get(0x22, 0, size, 0x81, number)
        yield from self.control([0x21, 9, 0, 2, 0, 0, 1, 0], data=b"\x02")     # Caps Lock light on
        self.configured = True
        vid, pid = device[8] | device[9] << 8, device[10] | device[11] << 8
        self.m.note(f"USB: {vid:04x}:{pid:04x} set up, {len(interfaces)} interfaces, in {self.ins}, out {self.outs}")

    def send(self, ep, data):
        """Queue one packet for an OUT endpoint."""
        def job():
            usb = self.usb
            if (yield from self._until(lambda: not usb.out_csr[ep] & 1, f"endpoint {ep} busy")):
                usb.rx[ep] = list(data)
                usb.out_csr[ep] |= 1
                usb.raise_(out=1 << ep)
        self.queue.append(job())
