# How it was made

The goal was firmware that behaves like Lofree's version 14, without any of Lofree's code in it. The work was split between AI agents that read
the stock firmware and others that wrote this one. It follows the idea of a clean room, but **it isn't a strict one**, see [the limits](#the-limits).

## Who did what

| Step | Done by | Result |
|---|---|---|
| 1. Read | An agent with the decompiled stock firmware | A description in words and tables: inputs, outputs, timing, bytes on the wire, odd cases. No code |
| 2. Check | The coordinating agent | Only the description goes to the writers |
| 3. Write | Another agent, told not to open the stock firmware or its decompiled code | The code, from the description and public sources. Questions were answered in the description |
| 4. Compare | Another agent | Our code and stock's run in an emulator with the same inputs. Each difference was fixed or kept on purpose |
| 5. Compare with others | Another agent, last | Other public Flow2 firmware, so that its choices didn't steer ours |

Claude did most of it, and Codex some of the comparing. A person decided what it should do and which differences to keep, and tried it on the keyboard.

What stock shares with public code wasn't written again. QMK, Vial and Westberry's public wireless code are used directly or adapted;
[credits.md](credits.md) lists every such file.

The [differences from stock](behaviour.md#differences-from-stock) are there because they were wanted, or because stock has a bug there.

## The limits

- The separation was a rule given to the agents, not a technical barrier.
- The coordinating agent had seen stock's code. It checked the descriptions and reviewed the code, but didn't write firmware code.
- Readers and writers were often the same AI model, in separate sessions.
- The descriptions hold exact values where the behaviour depends on them: times, pins, packets, the default keymap.
- The descriptions and the scripts for the comparison with stock aren't published, because they quote addresses and details of Lofree's firmware. So
  this page can't be checked from this repository alone.
- None of this is legal advice.

## The tools

| For | Used |
|---|---|
| Getting the stock firmware | Read from our own keyboard through the chip's DFU bootloader |
| Reading it | [Ghidra](https://github.com/NationalSecurityAgency/ghidra) without its window, with small scripts. QMK built with the same compiler gave the names of the public functions in it |
| Comparing single parts | [Unicorn](https://www.unicorn-engine.org/), running stock's functions and ours side by side |
| Running whole images | Our own emulator of the chip and the board, in [tools/boot](../tools/boot/README.md). Stock ran in it too |
| Unit tests | Plain C in `tests/`, run on the computer |

The emulator was written from public drivers and the chip's public register header. Its processor is compared with Unicorn.
How to build, test and flash is in [tools/README.md](../tools/README.md).
