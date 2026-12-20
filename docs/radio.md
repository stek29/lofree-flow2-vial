# Radio module

How the keyboard talks to its Bluetooth / 2.4 GHz module. The module has firmware of its own: it pairs, connects, and measures the battery.
The main chip only sends it packets. Enough is here to write another firmware from.

Bytes are hexadecimal, times decimal. What the firmware does with all this is in [behaviour.md](behaviour.md).
The packet names come from Westberry's public [`wireless`](https://github.com/WestberryTech/qmk_westberry/tree/tri-mode/keyboards/westberry/wireless)
module, the basis of our code.

## Serial line

UART3, C10 to the radio, C11 from it, 115200 baud, 8 data bits, no parity, 1 stop bit, no flow control.

## Packets and answers

- A packet ends with a checksum: the sum of all bytes before it, lowest 8 bits.
- The receiver answers each good packet with `61 0D 0A`. The answer has no checksum and is never answered.
- A packet with a wrong checksum gets no answer.

| Example | Bytes |
|---|---|
| Choose Bluetooth 1 | `A6 31 D7` |
| The answer | `61 0D 0A` |
| Battery at 80 % | `5C 50 AC` |

**Sending.** One packet at a time: send, wait for the answer, then send the next.

| Packet | Sent again after more than | Times in all |
|---|---|---|
| Reports: `A1` to `A4`, `A8` | 5 ms | 41 |
| Battery question `A6 53` | 10 ms | 2 |
| All others | 10 ms | 41 |

After the last try the packet is dropped. Our queue holds 39 packets of at most 50 bytes. A silent radio holds it up for about 450 ms per command, so don't
queue without limit.

**Receiving.** The first byte gives the length, see [below](#from-the-radio). Answer at once, before acting on the packet and past the queue. Skip bytes that can't start a packet.
Give up half a packet when no byte is waiting and the last came more than 5 ms ago.

Our firmware does all this in a thread that runs every 50 µs, so that the radio is served while the main loop is busy.

## To the radio

| Packet | Meaning |
|---|---|
| `A1` modifiers `00` k1 k2 k3 k4 k5 k6 sum | Up to six keys |
| `A2`, 14 bytes, sum | More keys, one bit per key code |
| `A3` low high sum | Media key, consumer usage. `A3 00 00 A3` releases media **and** system keys |
| `A4` n sum | System key: `01` power, `02` sleep, `04` wake |
| `A6` command sum | [Command](#commands) |
| `A7 80 27`, `A7 81 28` | Mac layers, Windows layers in use. What the radio does with it is unknown |
| `A8` buttons x y sideways vertical sum | Mouse. The last four are signed |
| `A9` length name sum | Bluetooth name, for pairing |
| `AA`, 16 bytes, sum | [Identity check](#identity-check) |
| `AB`, `AC`, `AD` length data sum | Maker, product name and USB numbers of the 2.4 GHz dongle, for pairing |
| `AF 61 20`, 32 bytes, sum | [VIA data](#via-data) |

### Commands

| Command | Packet | Meaning |
|---|---|---|
| `11` | `A6 11 B7` | Use USB |
| `30` | `A6 30 D6` | Choose 2.4 GHz |
| `31` to `35` | `A6 31 D7` to `A6 35 DB` | Choose Bluetooth 1 to 5 |
| `51` | `A6 51 F7` | Pair |
| `52` | `A6 52 F8` | Forget the pairing |
| `53` | `A6 53 F9` | Ask for the battery level |
| `55`, `57` | `A6 55 FB`, `A6 57 FD` | The radio may sleep by itself on Bluetooth, on 2.4 GHz |
| `56`, `58` | `A6 56 FC`, `A6 58 FE` | It may not |
| `62` | `A6 62 08` | Forced pairing, by its public name. Effect unknown |
| `64`, `65`, `66` | `A6 64 0A`, `A6 65 0B`, `A6 66 0C` | Charging, not charging, full |
| `70` | `A6 70 16` | Ask for the radio's version |
| `9E`, `FF` | `A6 9E 44`, `A6 FF A5` | Last packet after choosing Bluetooth, 2.4 GHz. Meaning unknown |

## From the radio

| Packet | Length | Meaning |
|---|---|---|
| `5A` value sum | 3 | The host's keyboard LEDs. Bit 1 is Caps Lock |
| `5B` value sum | 3 | [State](#state) |
| `5C` value sum | 3 | Battery, percent |
| `5D` value sum | 3 | Radio version |
| `5E` value sum | 3 | A second battery value. Answer it, ignore it |
| `60` value sum | 3 | Host: `01` awake, anything else asleep |
| `61 0D 0A` | 3 | The answer to our packet |
| `AA`, 16 bytes, sum | 18 | Reply to the identity check |
| `AF 60` length, data, sum | length + 4 | VIA data |

### State

| `5B` value | Meaning |
|---|---|
| `31` | Pairing |
| `32` | Connected |
| `33` | Disconnected |
| `35` | Reconnecting. Seen on a 100-key model. Ignored |
| `36` | Rejected |
| `37` | Not paired |

The packet doesn't say which connection it means. So note the connection in use each time one of `30` to `35`, `51` or `52` goes out on the wire, and believe a `5B` only
while that is still the connection in use. Otherwise a late "connected" of the old host counts for the new one.

Treat host LEDs as 0 unless the state is "connected".

## Choosing and pairing

Reports go to whatever was chosen last.

| Do | Packets, in order |
|---|---|
| Bluetooth 2 | `A6 32`, `A6 9E` |
| 2.4 GHz | `A6 30`, `A6 FF` |
| USB | `A6 11` |
| Pair Bluetooth 2 | `A6 32`, `A6 52`, name, `A6 51`, `A6 9E` |
| Pair 2.4 GHz | `A6 30`, `AB`, `AC`, `AD`, `A6 52`, `A6 51`, `A6 FF` |

(Commands without their checksum.) In full:

| Packet | Bytes |
|---|---|
| Name `Flow2-68@Lofree` | `A9 0F 46 6C 6F 77 32 2D 36 38 40 4C 6F 66 72 65 65 BA` |
| Maker, one space | `AB 02 20 00 CD` |
| Product `Flow2@Lofree` | `AC 18 46 00 6C 00 6F 00 77 00 32 00 40 00 4C 00 6F 00 66 00 72 00 65 00 65 00 2B` |
| USB `388D:0001` | `AD 8D 38 01 00 73` |

The maker and product texts have 16 bits per character, low byte first, with no zero at the end. The name has 8 bits.

The radio keeps the pairings. They aren't in the keyboard's settings.

## Questions

- **Version:** asked once at start. Asked again while it is unknown and the queue is empty, at most 10 more times.
- **Battery:** once a second, only while awake and on a wireless connection, and only once the version is known.

```
keyboard  A6 70 16        version?
radio     61 0D 0A        received
radio     5D 30 8D        version 30
keyboard  61 0D 0A
keyboard  A6 53 F9        battery?
radio     61 0D 0A
radio     5C 50 AC        80 %
keyboard  61 0D 0A
```

## Start and sleep

| When | Send |
|---|---|
| At start | `A6 70` |
| 100 ms later | `A6 55`, `A6 57`, then the saved connection if it is wireless, then `A7` |
| Cable or charging changes | `A6 64`, `65` or `66`, once for each change |
| Before the chip stops, if a wireless connection is chosen but not connected, or if the battery is low | `A6 11`, then about 400 ms for the radio to finish |
| Before the chip stops, if connected | Nothing |
| After waking | The connection in use again, then `A7 80` on Mac layers |

A byte from the radio wakes the stopped chip by the falling edge on C11. **That byte is lost**, as the pin isn't the serial port at that moment. Stay awake for about 200 ms
to catch what follows. `60 01 61` or VIA data then mean: wake up. After anything else the chip can stop again.

## Key reports

Up to six keys:

| Keys | Packet |
|---|---|
| A | `A1 00 00 04 00 00 00 00 00 A5` |
| Shift, A, B | `A1 02 00 04 05 00 00 00 00 AC` |
| None | `A1 00 00 00 00 00 00 00 00 A1` |

With NKRO, six keys go into `A1` and the rest into `A2`. Key code *n* is bit *n* modulo 8 of byte *n* / 8, for codes up to `6F`. The rules we use:

1. A key keeps its place among the six while it is down.
2. A new key takes the first empty place, else goes into `A2`. From `70` on it is left out if there is no place.
3. Places of released keys become empty **after** that. The other keys don't move up.
4. Send `A1` if it changed, then `A2` if it changed.

| Keys down, one after the other | Packets |
|---|---|
| A to F | Last: `A1 00 00 04 05 06 07 08 09 C8` |
| G too | `A2 00 04 00 00 00 00 00 00 00 00 00 00 00 00 A6` |
| A released | `A1 00 00 00 05 06 07 08 09 C4` |
| All released | `A1 00 00 00 00 00 00 00 00 A1`, `A2`, 14 zeros, `A2` |

Others:

| | Press | Release |
|---|---|---|
| Volume up | `A3 E9 00 8C` | `A3 00 00 A3` |
| Sleep | `A4 02 A6` | `A3 00 00 A3` |
| Mouse button 1, x 5, y −3, wheel 1, sideways −1 | `A8 01 05 FD FF 01 AB` | `A8 00 00 00 00 00 A8` |

A report that finds the queue full must be sent later, with the keys as they are then. If a release gets lost, the key stays down on the host.
Before leaving a connected host, send "no keys" or the host keeps them down.

## VIA data

The radio passes VIA's 32-byte packets on. Vial over the 2.4 GHz dongle works this way. Over Bluetooth it hasn't been tried with this firmware.

| | Bytes |
|---|---|
| Question, "which protocol version" | `AF 60 20 01`, 31 zeros, `30` |
| Vial's reply, version 9 | `AF 61 20 01 00 09`, 29 zeros, `3A` |

Give the 32 bytes to VIA's ordinary handler and send its 32 bytes back. Ignore other lengths and check the length before storing anything.
Our firmware hands the data to the main loop, because the radio thread must not change the keymap while the main loop uses it. Up to 4 packets wait.

## Identity check

Stock sends this, and so do we. Nothing is known to depend on it: the radio pairs and passes keys before it, and on a 100-key model the radio never replied.

| Byte | 1 | 2 to 13 | 14 to 17 | 18 |
|---|---|---|---|---|
| | `AA` | Serial number, hidden | Clock in ms since start, lowest byte first | Sum |

To hide the serial number, add one and the same byte to each of its 12 bytes: the CRC-8 of the four clock bytes (polynomial `19`, start 0, highest bit first) plus `19`.
The 12 bytes come from the chip's information page at `1FFFF204`.

Serial number `01` to `0C`, clock 5000: `AA 11 12 13 14 15 16 17 18 19 1A 1B 1C 88 13 00 00 53`.

It is sent once after each "connected", after a random 1 to 21 s. The reply has the same form, with the radio's own 12 bytes. The first 12 bytes after start count as right, whatever they are.
Replies with the clock of one of the last 20 replies are ignored.
If the radio's version is `37` or higher and no good reply came within 1 s, stock throws the next key report away. We only send it a moment later.

## Not known

- What `62`, `9E`, `FF` and `A7` do in the radio.
- What the radio does with reports while it isn't connected. We send them anyway.
- Whether it sends a packet again when it gets no answer, and whether a host sees `A3 00 00` as the release of a system key.
- Whether VIA data arrives over Bluetooth.
