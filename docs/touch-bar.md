# Touch bar

The touch bar has a chip of its own. It reports where the finger is, over a serial line. Turning that into slides, taps and holds is the keyboard's work.
Bytes are hexadecimal, positions and times decimal.

## Serial line

UART1, A9 to the bar, A10 from it, function 7 with pull-up, 9600 baud, 8 data bits, no parity, 1 stop bit, no flow control.

Every frame has 3 bytes. There is no checksum. The end byte is `65`; accept `0A` too.

## From the bar

| Frame | Meaning | Answer |
|---|---|---|
| `66` position `65` | The finger is here. 1 to 50 | `61 0D 0A` |
| `80` value `65` | Not known, not seen so far | `61 0D 0A` |
| `61 0D 0A` | The bar has taken our command | None |

- Answer every position, also when you don't use it.
- Skip bytes that can't start a frame. If the third byte is wrong, drop all three.
- **There is no frame for "finger down" or "finger up".** A touch is over when no position has come for 50 ms.

Example, a finger at position 20 that moves to 24:

```
bar       66 14 65
keyboard  61 0D 0A
bar       66 18 65
keyboard  61 0D 0A
```

## To the bar

| Command | Bytes | When |
|---|---|---|
| On | `80 00 65` | At start and after waking |
| Off | `80 FF 65` | When the user switches the bar off |
| Saving | `80 0A 65` | Before sleep |

The value may be a brightness or a saving level from `00` to `F0`, with `FF` for off. That is a guess. Only these three are used.

- The bar confirms a command with `61 0D 0A`. Until then, send it again every 50 ms. Only the newest command counts.
- When switching on or off, our firmware waits up to 1 s for the answer and then sends the command a second time, as stock does. Whether the bar needs that isn't known.
- Before sleep it waits up to 1 s for the answer to "saving". At start and after waking it doesn't wait.

**Waking by touch.** A byte from the bar is a falling edge on A10, which can wake the stopped chip. That message is lost, and so is what comes in the next 200 ms or so.

## From positions to steps

These are stock's rules, and slides feel the same with them. Remember three things for each touch: the last position (0 at the start), a direction count and a doubt count (both 0).
For each new position:

1. **Same as the last:** nothing.
2. **In line with the direction, or none yet:** the direction count goes one further that way (rising is negative, falling positive). Doubt becomes 0.
3. **Against the direction:** the direction count stays, doubt goes one further the new way. When doubt reaches ±4, the direction count becomes ±4 the new way. Doubt is kept.
4. **Step:** if the direction count is now 4 or more in the way the finger moves, *and* the position differs from the last by 2 or more, send one step.
5. A difference of exactly 1 counts in 2 and 3 but leaves the last position as it was. Otherwise the new position becomes the last one.

One report gives at most one step, however far the finger jumped. A rising position is volume down, a falling one volume up.

| Positions | Steps |
|---|---|
| 25 | None |
| 10 12 14 16 18 20 | Down at the 4th, 5th and 6th |
| 40 38 36 34 32 30 28 | Up at the 5th, 6th and 7th |
| 10 11 12 13 14 15 16 17 18 | Down at the 5th, 7th and 9th |
| 10 12 14 16 18 16 14 12 10 8 | Down at the 4th and 5th, up at the 9th and 10th |
| 10 12 14 16 18 20 with 50 ms between them | None: each is a new touch |

Falling slides need one report more, because the first position is compared with 0 and so counts as rising.

## Tap and hold

This is our own addition. The numbers for a tap come from [Flow2Studio](credits.md).

| | |
|---|---|
| Tap | 20 to 650 ms from first to last position, highest minus lowest position at most 7, no step sent |
| Hold | The touch has lasted for the hold time (100 ms unless changed) and has moved no further than a tap may |
| Not a tap or hold | A position outside 1 to 50; a touch already going in the first 500 ms after power-on |

Both limits can be changed in Vial. What taps and holds do is in [behaviour.md](behaviour.md#touch-bar).

## Not known

- How often the bar reports. A slide gives reports less than 50 ms apart, or stock's rules wouldn't work.
- What the bar does if an answer is missing.
- What values other than `00` and `FF` do in the bar.
- Which end of the bar is position 1. By the rules above it is the "louder" end.
