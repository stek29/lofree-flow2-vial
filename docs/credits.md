# Credits

This firmware stands on other people's work. Our own code is under GPL-2.0-or-later, see [LICENSE](../LICENSE).
No code in it is copied from Lofree's firmware. How that firmware behaves was studied, so that this one can behave the same:
see [how it was made](how-it-was-made.md).

## Built with

| Project | Used for | Licence |
|---|---|---|
| [vial-qmk](https://github.com/vial-kb/vial-qmk), a fork of [QMK](https://github.com/qmk/qmk_firmware) | The base of the firmware. Fetched when building, not in this repository | GPL-2.0-or-later, with parts under other licences |
| [ChibiOS](https://github.com/qmk/ChibiOS) and [ChibiOS-Contrib](https://github.com/qmk/ChibiOS-Contrib) | System and chip drivers, fetched with it | Kernel GPL-3.0, drivers Apache-2.0 |
| [qmk_westberry](https://github.com/WestberryTech/qmk_westberry), branch `tri-mode` | Radio and sleep code, see below | GPL-2.0-or-later |
| Westberry's register header `wb32fq95xx.h`, in ChibiOS-Contrib | Register names and offsets in `tools/boot/registers.py`, for the emulator | Apache-2.0 |
| [wb32-dfu-updater](https://github.com/WestberryTech/wb32-dfu-updater) | Flashing. A separate program, not in this repository | Apache-2.0 |

## Files copied or adapted

All paths are under `keyboards/lofree/flow2/`. Each file says at its top what it comes from or who holds the copyright.

| File | From |
|---|---|
| `wireless/smsg.c`, `smsg.h` | Westberry's `wireless/smsg.c`, `smsg.h`. Added: locks, because the main loop and the radio thread both use the queue |
| `wireless/module.c`, `module.h` | Westberry's `module.c`, `module.h`. Much changed: it runs in a thread of its own, damaged or overlong packets can't overwrite memory or spoil the next one, the radio's identity is checked, and VIA data is handed to the main loop |
| `wireless/md_raw.c` | Westberry's `md_raw.c`. Rewritten except for the function's name and notice. The public one redefines `raw_hid_send` by line number in `via.c`, which breaks with Vial |
| `wireless/lowpower.c`, `lowpower.h` | Westberry's `lowpower.c`, `lowpower.h`. Added: more reasons to sleep. This keyboard also sleeps for "slider off" and "low battery", and what a wake-up means depends on the reason |
| `wireless/lpwr_wb32.c` | Westberry's `lpwr_wb32.c`. Changed: which pins wake the chip, and the clock before the stop. Cable, slider and touch bar must wake the chip too, or it can't be reached any more; the way back to the normal clock must not run the Esc check, or waking with Esc would start DFU |
| `backlight_flow2.c` | QMK's backlight driver `platforms/chibios/drivers/backlight_timer.c`, from vial-qmk. Changed: each of the three bands has a brightness of its own, for the wave. Steady light and breathing are unchanged |
| `connection.c` | Parts of Westberry's `transport.c` and `wireless.c`. Changed: this board has no power switch for the USB pull-up, it has our own radio driver and a newer QMK, and a sleeping computer counts only with the cable in |

QMK's file is under GPL-2.0-or-later, as all of QMK. Westberry's files are Copyright 2024 Su (@isuua), except `md_raw.c`, which is Copyright 2024 QMK. They were taken at commit `a59fa7e7ff43`.

Some headers in `tests/*/fake/` repeat declarations from QMK so that the tests run without it.

## Read, not copied

| Source | What it gave | Licence |
|---|---|---|
| [Flow2Studio](https://github.com/BagaT2K/Flow2Studio) | The times and the movement that make a tap on the touch bar | MIT, images not covered |
| [lofree-flow2-vial](https://github.com/eric435/lofree-flow2-vial) by eric435 | Another Vial firmware, made for the 100-key model. Compared with ours at the end; measurements on that model | GPL-2.0, its tools MIT |
| [VIAL_QMK](https://github.com/gskycraig/VIAL_QMK) by gskycraig | A later public copy of Westberry's module, for comparison | GPL-2.0 |
| [samkey84](https://github.com/sameid/samkey84) | Wired firmware for the 84-key model. Its pins, for comparison | None given |
| [WB32FQ95 datasheet and manual](https://github.com/emolitor/WestberryTech-WB32/tree/main/vendor-docs), copies collected by emolitor | Package, boot pins | Westberry's documents |
| [FCC filing 2AC59-OE928](https://fccid.io/2AC59-OE928) | Photos of the board and its pads | Public record |

Thanks to all of them. Lofree and Westberry have nothing to do with this project. "Lofree" and "Flow" are names of their owner.
