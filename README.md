# lofree-flow2-vial

Open firmware for the **68-key Lofree Flow2**, with [Vial](https://get.vial.today) and a touch bar you can assign. Otherwise it behaves like Lofree's own firmware.

## What is different from stock

| | Stock | This firmware |
|---|---|---|
| **Touch bar** | Volume, or brightness with Fn. Fixed | A real knob in Vial: any key for each slide direction, separately on every layer |
| **Tap and hold on the touch bar** | Do nothing | A key of their own in Vial. With a tap dance: tap, double tap, hold, tap then hold |
| **Touch bar timing** | Fixed | Set in Vial, no flashing needed |
| **App** | VIA, which needs Lofree's layout file | Vial, which reads the layout from the keyboard |
| **Key features** | Keymap and macros | Also tap dance, combos, key overrides, caps word, layer lock, and settings for tap-hold keys |
| **Rescue** | Shortcut or VIA, both need firmware that runs | Also: hold Esc while plugging in |
| **Getting into DFU from the computer** | Any program can do it | Only after unlocking on the keyboard |
| **Stuck keys and lost key reports** | Possible in some rare cases | Several causes fixed |
| **Source** | Not published | Here |

The same as before: cable, Bluetooth 1 to 3, 2.4 GHz, sleep, backlight, battery light and the Fn shortcuts. Vial works over the cable **and the 2.4 GHz dongle**; stock handles VIA there too.

What you lose: VIA's own program doesn't work with this firmware, and the factory test modes are gone. The [full list](docs/behaviour.md#differences-from-stock) has the details.

> **Unofficial, and at your own risk.** Lofree has nothing to do with this. It was tried on **one** keyboard, a 68-key ANSI Flow2 (model OE928) that came with firmware version 14.
> Don't flash it on the 84- or 100-key models: their pins are different. A firmware that doesn't start can make it necessary to open the case.

> **Written mostly by AI.** Claude and, for some of the checking, Codex wrote nearly all of the code, tools and texts here, directed and tried on the keyboard by a person.
> It was checked with unit tests, by comparing its behaviour with the stock firmware, and by running the whole image in an emulator. See [what was tested](#what-was-tested).

## Install

You need the keyboard, its cable, and a second keyboard at hand.

1. Get an image from the [releases](../../releases), or [build it](tools/README.md).
2. Slider on **wired**, cable straight into the computer. Press **Fn, then left Shift, then Esc**. The keyboard stops typing: it is in DFU.
3. **Make a backup of the stock firmware.** It is your way back to exactly what you had. The flash script refuses to work without it.
4. Flash the image.
5. Open [Vial](https://get.vial.today). VIA's own program doesn't work with this firmware.

The commands, and the way back to stock, are in [tools/README.md](tools/README.md). The first start resets the keymap and settings.

**Never use the flashing tool's `-t` option.** It can erase the whole chip.

## Touch bar

In Vial the bar is the knob at the top right, with the tap key beside it. Some ideas:

| Wanted | Set |
|---|---|
| Double tap for mute | Tap dance 0: "On double tap" = `KC_MUTE`. Tap key = `TD(0)` |
| Play and pause by resting a finger | The same tap dance: "On hold" = `KC_MPLY` |
| No accidental volume changes | Two key overrides, trigger `KC_VOLD` and `KC_VOLU`, replacement `KC_NO`, negative mod right Shift, on layers 0 and 2. Then a slide changes the volume only with right Shift held |

How long a hold takes and how far a tap may move are in Vial's Layout tab, the time between two taps is in the tap dance. More in [behaviour.md](docs/behaviour.md#touch-bar).

## What was tested

| On the keyboard | |
|---|---|
| Typing, media and light keys, Vial over cable and 2.4 GHz | Works |
| Bluetooth and 2.4 GHz: pairing, switching, sleep and waking without lost letters | Works |
| Touch bar: slides, double tap, hold | Works |
| Both ways into DFU, and flashing back and forth | Works |
| Sleep on low battery, battery life, erasing the settings | Not tried |

## More

- [What the firmware does](docs/behaviour.md): keys, lights, sleep, differences from stock, known weaknesses
- [Hardware](docs/hardware.md): pins, key matrix, light bands, boot pads
- Protocols of the [radio](docs/radio.md) and the [touch bar](docs/touch-bar.md)
- [Building, testing, flashing, updating Vial](tools/README.md)
- [How it was made](docs/how-it-was-made.md): how the stock firmware was studied, and with which tools
- [Credits](docs/credits.md)

## Licence

GPL-2.0-or-later, like QMK and Vial. See [LICENSE](LICENSE).
