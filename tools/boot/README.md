# The firmware in an emulator

`tools/emulate.sh` starts the complete firmware from power-on on a model of the chip and the board, and checks that it starts, types, sleeps,
wakes up and reaches the chip's bootloader (DFU). It never touches a keyboard. A pass doesn't prove that the real chip does the same, see
[what it can't prove](#what-it-cant-prove).

```sh
tools/emulate.sh                        # everything, on the last build
tools/emulate.sh start key              # only these scenarios
tools/emulate.sh esc                    # a group: esc, vial, sleep, all
tools/emulate.sh --elf fw.elf sleep     # another build
tools/emulate.sh --self-test            # puts faults in and checks that they are noticed
tools/emulate.sh --check-cpu            # compares the emulator's processor with Unicorn
```

It needs a C compiler (`clang` or `cc`), and [uv](https://docs.astral.sh/uv/) or a Python 3.10 with `pip install -r tools/boot/requirements.txt`.
The part in C is built by itself at the first run. The exit code is 0 only if every scenario passes.

The first run of a build starts it once with an empty settings flash. What it saves is kept in `build/emulator` for the other scenarios.

## Scenarios

| Name | What must happen |
|---|---|
| `start` | Reaches the main loop and keeps running; the computer can set the USB keyboard up |
| `key`, `key-wireless` | A tap on A reaches the computer over USB, or the radio with the slider on wireless |
| `dfu-keys` | Fn + left Shift, then Esc: restart into the bootloader |
| `flash-empty`, `flash-00`, `flash-ff`, `flash-noise` | Settings flash empty, or broken so that it only reads 0, `FF` or random bytes: still starts, types and enters DFU |
| `silent` | Radio and touch bar never answer: the same |
| `esc-held` | Esc held at power-on goes to the bootloader and leaves the saved settings alone |
| `esc-none`, `esc-key-ROW-COLUMN` | No key, or another key next to Esc: a normal start |
| `esc-hang-STEP`, `esc-crash-STEP` | The firmware hangs or crashes at a step of its start-up: Esc at power-on still reaches the bootloader |
| `esc-flash-ff`, `esc-settings-…` | The same with a broken settings flash, or with saved keymaps without the keys for DFU |
| `dfu-vial`, `dfu-vial-locked` | Vial's own command for the bootloader works after the unlock with Esc + Enter, and only then |
| `sleep-…` | Sleep by idle time, slider or low battery. After every stop each way back is tried: key, touch bar, slider, cable |

Every way into DFU is checked down to the jump: the chip was restarted, the registers are as a reset leaves them, and no clock, pin or USB
register was used in between. A fault, an unexpected restart, a register that isn't modelled or a firmware clock that is off by more than 1 %
fails any scenario.

The start-up steps are found by name in the `.elf` (`STEPS` in `run.py`). If one gets another name or is inlined, the run fails and says which.

The sleep scenarios don't wait a minute of chip time: they move the firmware's clock forward. Only what can be seen from outside is checked.

## What is modelled

| Part | Modelled | Not modelled |
|---|---|---|
| Processor | Cortex-M3 instructions, exceptions, priorities, SysTick | Faults other than HardFault, MPU, bit-banding |
| Clocks | Ready flags, frequency from the registers | Real start-up times |
| Pins and pin interrupts | Modes, pull-ups, the keys between columns and rows, interrupts, stop mode | Voltages, settling times, bouncing keys |
| SPI and settings flash | Read, write, erase, busy time | Time on the bus |
| Serial ports | Speed, byte times, buffers | Noise |
| USB | Set-up, reports, raw HID, suspend and wake as far as the scenarios need them | Signals, bad cables, habits of other computers |
| Radio, touch bar | Answer commands | Everything else they do |

Some values are made up; each run prints the ones it used:

- **The bootloader in the chip's ROM** is an endless loop at a made-up address. The test ends at the jump to it.
- Chip ID, serial number, the regulator's trim value, and the radio's version.
- 1.5 clock cycles for each instruction, so all times are rough.
- Start-up times of the clocks, sizes of buffers, times of the settings flash. Memory starts with random content.
- In `flash-ff` two waits of 1 s run in full and the others are cut short. The output counts them.

## What it can't prove

The model was written from the same public drivers as the firmware. If a driver misunderstands the chip, the model does too. A pass means that
the image is complete, starts in the right order, uses the right pins and protocols, and can always get to the bootloader. It says nothing about
electrical matters, exact timing or power use.

## Files

| File | Holds |
|---|---|
| `run.py`, `sleep.py`, `rig.py` | Scenarios and checks |
| `board.py` | The board: keys, slider, settings flash, radio, touch bar |
| `chip.py`, `usb.py`, `machine.py` | The chip, and a small USB host |
| `native/` | In C: what the firmware uses all the time (processor, memory, pins, timers, SPI) |
| `check_cpu.py` | Compares the processor with Unicorn, for every different instruction of the build |
| `registers.py` | Names of the registers, made by `make_registers.py` from Westberry's public header |
