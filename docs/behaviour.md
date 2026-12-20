# What the firmware does

It behaves like Lofree's stock firmware (version 14), with Vial and a touch bar that can be assigned. The [differences](#differences-from-stock) are listed at the end.
Pins are in [hardware.md](hardware.md), packets in [radio.md](radio.md) and [touch-bar.md](touch-bar.md).

## Start-up

1. Esc is checked before anything else. If it is held, the chip goes to DFU.
2. Clock, settings flash, USB, matrix, lights, radio, touch bar. About 0.12 s in all, most of it fixed waits. Nothing waits for a computer, the radio or the touch bar.
3. Keys work. 100 ms later the slider is read for the first time, a saved wireless connection is chosen, and the backlight comes on.

The very first start, or one after a new build id, writes factory settings and takes about a second.

| Saved | Factory value |
|---|---|
| Keymap, macros, Vial's settings | See below |
| Mac or Windows | Mac |
| Connection, last Bluetooth, last wireless | USB, Bluetooth 1, Bluetooth 1 |
| Backlight mode and level | Steady, level 3 of 4 |
| Touch bar | On |
| Number row as F keys, media swap | Both off |
| NKRO | On |

Changes are saved at once. Pairings are kept by the radio. A saved value that doesn't exist counts as the factory value.

## Keys and layers

| Layer | Active |
|---|---|
| 0, 1 | Mac, Mac with Fn |
| 2, 3 | Windows, Windows with Fn |
| 4 | Fn + left Shift |
| 5 | Fn + Backspace |

**Fn must go down before Shift** for layer 4. Shift first gives an ordinary Shift with the Fn layer.

| Keys | Press | Hold |
|---|---|---|
| Fn + Q, W, E | Bluetooth 1, 2, 3 | 3 s: pair |
| Fn + R | 2.4 GHz | 3 s: pair |
| Fn + N, Fn + M | Windows, Mac | |
| Fn + B | NKRO on or off | |
| Fn + Tab | Number row types F1 to F12 | |
| Fn + left Shift + Tab | Media swap, see below | |
| Fn + 3 | Mission Control (Mac), Task View (Windows) | |
| Fn + Delete | Lock the computer | |
| Fn + 5, Fn + 6 | Backlight darker, brighter | |
| Fn + Left, Fn + Right | Next, previous backlight mode: off, steady, breathing, wave | |
| Fn + Space | | 2 s: touch bar on or off |
| Fn + Home, Fn + End | Page Up, Page Down | |
| Fn + right Ctrl (Windows) | Menu | |
| Fn + left Shift + Esc | DFU | |
| Fn + left Shift + Backspace, or Fn + Backspace + left Shift | | 3 s: [erase the settings](#erasing-the-settings) |

Two saved switches decide what the number row sends:

| Number row as F keys | Media swap | Number row | Fn + number row |
|---|---|---|---|
| Off | Off | Digits | Media |
| Off | On | Digits | F1 to F12 |
| On | Off | F1 to F12 | Media |
| On | On | Media | F1 to F12 |

With "number row as F keys" on, the keyboard can't type digits. If digits are missing, press Fn + Tab.

Media, from 1 to `=`: screen darker, brighter; Mission Control; search; backlight darker, brighter; previous, play, next; mute, volume down, up.

Other details:

- The switches look at the key code, not the place. A key that Vial gives `1`, F1 or a media code from this list follows them too.
- The release of a key always ends what its press sent, also if a switch or the system changed in between.
- Print Screen sends Cmd + Shift + 3 on Mac.
- Changing between Mac and Windows drops the Fn layer until Fn is pressed again.
- Up to eight keys, Fn included, can count towards long presses at once.

The default keymap is [keymap.c](../keyboards/lofree/flow2/keymaps/vial/keymap.c). The keyboard's own key codes are `QK_KB_0` to `QK_KB_20` in
[flow2.h](../keyboards/lofree/flow2/flow2.h), and Vial shows their names.

## Connections

The slider decides between cable and wireless. **Plugging the cable in never changes the connection.**

| Slider | Connection |
|---|---|
| Wired | USB |
| Wireless | The last wireless one |
| Off | Stays. Keys are ignored and the lights are off |

- A new position counts after two equal readings, 51 to 102 ms. The slider is compared with the connection all the time, so it also undoes a connection chosen by something else.
- The connection keys work only with the slider on wireless. On wired the slider takes the keyboard back to USB at once.
- USB is off while a wireless connection is in use. The computer sees the keyboard unplugged, even with the cable in. It then only charges.
- Going to USB stops everything for 50 ms. Held keys are released on a connected wireless host and must be pressed again for the computer.
- Going from USB to wireless, a held key is sent to the new host only together with the next key event.

**Connecting.** The connection light blinks:

| Light | Meaning |
|---|---|
| 250 ms on, 250 ms off | Waits for the radio to connect, 10 s at most |
| 500 ms on, 500 ms off | Pairing, 60 s at most |
| 3 s on | Connected |

Each key press or release starts the 10 or 60 s again. If nobody is found, the keyboard goes to sleep and tries again with the next key. If a connection is lost, it is chosen again.

Bluetooth 4 and 5 exist but are on no key. They have no light. While one of them isn't connected, the keyboard asks for it all the time and never sleeps.

## Sleep

| Situation | What happens | What ends it |
|---|---|---|
| Wireless, no cable, 60 s without use | Lights off, the chip stops | Key, touch bar, slider, cable |
| Wireless, cable in, 60 s without use | Lights off, the chip runs on | Key or touch bar |
| Slider off, no cable | Stops after about 0.26 s | Slider or cable, with a full restart |
| Slider off, cable in | Lights off, keys ignored | Slider, with a full restart |
| Battery at 3 % or less, no cable, 10 s without use | Stops | Only the cable |
| Wired, computer awake | Never sleeps. The backlight goes off, see [Lights](#lights) | Any use |
| Wired, computer asleep for 3 s | Lights off | A key or a slide wakes the computer, if it allows that |

- The key that wakes the keyboard is typed. Lights and connection come back after 0.2 s.
- Use is a key going down or up, any touch of the bar, a change of connection, and the time while connecting or pairing. A held key puts sleep off until it is released.
- From the decision to the stop it takes 0.25 s, or 0.65 s if the radio isn't connected. A key pressed in that time is sent, but the keyboard still goes to sleep.
- The radio can wake the stopped chip. It then runs for 0.2 s and stops again, unless the host woke up or VIA data came.
- When a key wakes the computer, the keyboard sends the USB wake signal and stands still for 1 s. Then the key is typed.

**If the keyboard seems dead,** the chip is probably stopped. Slider to off without the cable, wait a second, then slider on: that restarts it.

### For those who change the sleep code

A chip that stops and hears nothing can't be flashed. So:

- Arm both slider pins and the cable before **every** stop, whatever the reason.
- Switch the backlight off right before the stop. Its timer interrupt would keep the chip from stopping, and the edges of slider and cable would get lost.
- Lock interrupts with PRIMASK, not by priority, from before the waiting interrupts are cleared until the clocks run again.
- After the stop, the clocks of all peripherals must be switched on again. ChibiOS settings for a new timer or port do that only if the code in `lpwr_wb32.c` knows it.
- Keep `no_startup_check` in `keyboard.json`. Without it a sleeping computer freezes the main loop.

## Lights

| Light | |
|---|---|
| Backlight | Levels 0 to 4: 0, 4, 18, 48 and 99 % of the time lit. Breathing takes 5.9 s, up to the brightness of the level. The wave is the same breath, rolling from the number row down: each of the three bands is 1.1 s later than the one above |
| Caps Lock | Follows the host. On wireless only while connected |
| Connection | [Above](#connections). Off on USB |
| Charging | Fades slowly while charging, steady when the battery is full |
| Low battery | Without the cable: fades at 6 to 20 %, blinks twice a second at 5 % or less |

**Without use, on USB:** after 1 minute steady light changes to breathing (breathing and the wave go on), after 5 minutes the backlight goes off. Any key or touch brings it back, and the key is typed.
The time is the one that sleep counts on wireless. A held key and the computer waking up count as use. The other lights stay as they are. Vial's **Layout** tab has the choices:

| Backlight without use, wired | Breathing after | Off after |
|---|---|---|
| 1 min breathing, 5 min off (default) | 1 min | 5 min |
| 5 min breathing, 15 min off | 5 min | 15 min |
| 5 min off | | 5 min |
| never | | |

On wireless the backlight goes off with sleep and comes back with the saved level. A saved level of 0 becomes 2 at the next start.

## Battery

The radio reports the level, asked once a second on wireless. On USB the last level stays. Until the first report it counts as 100 %.

After the cable is plugged in without charging, the steady light comes after 2 s. In those 2 s the light that was on before goes on fading, the low battery light too.
After a start, the battery lights stay dark for the first second. The radio is told each change between charging, not charging and full.

## Touch bar

In Vial the bar is a **knob**, with a separate **key for a tap** beside it. Both can be set on every layer.

| Finger | Default | On the Fn layers |
|---|---|---|
| Slide one way | Volume down | Brightness down |
| Slide the other way | Volume up | Brightness up |
| Tap | Nothing | Nothing |

- **Tap:** a press and a release when the finger leaves.
- **Hold:** a finger that rests for 100 ms holds the tap key down until it leaves. So a layer key works there, and so do the "hold" and "tap then hold" of a tap dance. Sliding while
  holding uses the layer that the hold switched on.
- **Double tap:** put a tap dance on the tap key.
- If the tap key has an action, a slide starts only after the finger has moved further than a tap may. With an empty tap key slides work as in stock.
- To prevent accidental slides, set the knob to nothing on the normal layers and to volume on a layer that is held with a key.
- A tap never wakes a sleeping computer. A slide does, unless the knob has no action on that layer. The slide that wakes it isn't typed.
- With the bar switched off, touches do nothing but still count as use.

Vial's **Layout** tab has two settings for the bar:

| Setting | Choices, the first is the default |
|---|---|
| Touch bar: hold after | 100, 50, 75, 150, 200, 300, 500 ms, never |
| Touch bar: tap may move | 7, 3, 5, 10 steps, out of 50 |

Long presses of the keyboard's own keys, such as pairing, don't start from the tap key.

## Vial

- Works over the cable and through the 2.4 GHz dongle. VIA's own program doesn't work with it.
- 6 layers, macros, tap dance, combos, key overrides and Vial's other settings.
- To unlock, hold Esc and Enter.
- Resetting the keymap in Vial also resets NKRO to off and clears the Windows lock.

## Erasing the settings

Hold Fn + left Shift + Backspace for 3 s. The backlight blinks twice, the Bluetooth pairings 1 to 3 are told to be forgotten, the settings are erased, and the keyboard restarts with factory values.
Letting go after the 3 s doesn't stop it. The 2.4 GHz pairing is left alone.

## Ways into DFU

| Way | Needs |
|---|---|
| Fn, then left Shift, then Esc | Working firmware and the default keymap |
| Vial, after unlocking | Working firmware |
| **Esc held while plugging in** | Only the first milliseconds of this firmware, and a chip that really restarts |

Plugging in restarts the chip only if it had no power or was switched off. The sure way: slider on **wired**, unplug, wait 10 s, hold Esc, plug in, keep holding for 2 s.

If that fails there is no known way without opening the case, see [hardware.md](hardware.md#boot-pins-and-dfu).

## Differences from stock

| | Here | Stock |
|---|---|---|
| Program | Vial | VIA |
| Esc while plugging in | DFU | Nothing |
| DFU command from the computer | Only after unlocking | Always |
| Touch bar | Any keys, per layer. Tap and hold | Volume and brightness, fixed |
| Key held while switching system or number row mode | Released properly | Can stay down |
| Long press begun before sleep | Starts again | Can fire too early |
| Reports that don't fit in the radio's queue, or wait for its identity check | Sent later | Lost. A key can stay down |
| Damaged radio packets | Given up after 5 ms | Spoil the next packet |
| Slider off at power-on, no cable | The chip stops | The light can stay on and the slider can't restart it |
| Windows lock | Blocks the Windows key only | Also blocks Menu on Mac |
| Fn + left Shift + W | Nothing | Radio command `62` (effect unknown), held: pair Bluetooth 2 |
| Backlight without use, wired | Breathes, then goes off. Can be set | Stays on |
| Wave mode | Yes | No |
| Breathing light | QMK's curve: dark for longer, rises more steeply. Still 5.9 s | Another curve |
| Battery light | Fades start from dark | Can flicker for minutes |
| Media usages `81` to `83` on wireless | Stay media keys | Become power, sleep, wake |
| Factory tests | None | Some |

## Known weaknesses

Copied from stock, or not solved:

- Slider off and on again within a quarter of a second: the keyboard stops with the slider on and looks dead. Off and on once more helps.
- The cable plugged in right after switching off isn't noticed until it is pulled and plugged in again.
- A key let go at just the wrong moment while waking, within about 5 ms, stays down on the host until the next key.
- Slider to wireless while the computer sleeps: the backlight stays off until the next sleep.
- Change to USB without a computer while the connection light is on: the light stays on.
- Not tried on a keyboard yet: sleep on low battery, battery life, erasing the settings.
