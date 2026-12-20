# Lofree Flow2, 68 keys

Firmware for the wireless keyboard, with Vial. What it does is described in [behaviour.md](../../../docs/behaviour.md), the board in [hardware.md](../../../docs/hardware.md).

| File | What |
|---|---|
| `keyboard.json`, `config.h`, `halconf.h`, `mcuconf.h`, `rules.mk` | Board settings |
| `flow2.c` | Start-up and main loop |
| `esc_at_start.c` | Esc held while plugging in starts DFU |
| `flow2_settings.c` | The keyboard's own saved settings |
| `keys.c`, `long_press.c`, `settings_reset.c`, `computer.c` | Keys, long presses, reset of all settings, waking the computer |
| `slider.c`, `battery_light.c`, `touch_bar.c`, `wireless/` | One part each |
| `connection.c` | Change between USB, Bluetooth and 2.4 GHz, connecting again, a sleeping computer |
| `lights.c` | Backlight, connection light and Caps Lock |
| `backlight_flow2.c` | The backlight's driver: QMK's `timer` driver with a brightness for each band, for the wave |
| `wireless/lowpower.c`, `wireless/lpwr_wb32.c` | The steps of sleep, and stopping the chip. Westberry's public files, changed as they say at the top |
| `sleep.c`, `sleep_work.c` | When the keyboard is dark, the slider's off position, and the work before a sleep and after waking up |

Ways into DFU: Esc held while plugging in, Fn + left Shift and then Esc with Fn released, or the Vial program after unlocking.
To unlock, hold Esc and Enter.

Vial shows the touch bar at the top right: a knob for slides, and beside it a key for a tap, empty by default. A finger that rests on the bar holds that key
down, so a layer key or the "hold" of a tap dance works there. Vial's Layout tab has two settings for it: after how long the hold starts, or never, and how far a
finger may move in a tap. The keyboard's own long presses, such as `Touch bar` held for 2 s or pairing, don't start from this key.

An image that changes the number of layers, knobs or Vial's lists moves the places of the saved data. The build notices that and asks for a new
[settings version](../../../tools/README.md#settings-version), which resets the keymap, the macros and all Vial settings.

A stopped chip can't be flashed. The surest way to start it again: slider to off without the cable, wait a second, then move the slider or plug the
cable in. Hold Esc while plugging in to get into DFU.
