# Build, test, flash

| To do this | Run |
|---|---|
| [Build](#build) | `tools/build.sh` |
| [Test](#test) | `tools/test.sh` and `tools/emulate.sh` |
| [Save the stock firmware](#flash) | `tools/backup.sh` |
| [Flash](#flash) | `tools/flash.sh build/flow2_68_vial.bin --write` |
| [Go back to the stock firmware](#go-back) | `tools/restore.sh --write` |
| [Move to a newer Vial](#update-vial) | `tools/update-vial.sh` |

You need git, Python 3 and Docker to build, a C compiler and `make` for the tests, and
[wb32-dfu-updater_cli](https://github.com/WestberryTech/wb32-dfu-updater) to flash (on a Mac `brew install wb32-dfu-updater_cli`). The scripts
are for macOS and Linux.

## Build

```sh
tools/build.sh
```

The first run downloads Vial (the submodule `vial-qmk`) and makes a Docker image with the compiler. The result is in `build/`:

| File | What it is |
|---|---|
| `flow2_68_vial.bin` | The firmware |
| `flow2_68_vial.elf` | The same with names, for the emulator and a debugger |
| `SHA256SUMS` | Checksums; the flash script wants this file beside the `.bin` |
| `build.txt` | Our commit, the Vial commit and the settings version |

The same sources always give the same bytes. The versions are fixed in two places: the submodule's commit for Vial, and `tools/build/Dockerfile`
for the compiler. Don't edit in `vial-qmk`, the build stops if something is changed there. Our files are joined with it in `build/work`.

### Settings version

Keymap, macros and the other Vial settings stay in the keyboard over an update. Each has a fixed place there. If a change moves one, for example
another number of layers, a new firmware would read the old data wrongly. So every build compares the places with the list in
`tools/settings/places.txt` and fails if one moved; the files are then in `build/checks-failed/`.

If the change is wanted, raise the number in `tools/settings/version` and run `tools/build.sh --save-settings`, then commit both files. The new
number makes the keyboard start once with the default settings, so **everyone's Vial setup is reset**. Say so in the release, and that Vial can
save a setup to a file first.

## Test

```sh
tools/test.sh                # all unit tests, plain and with address and undefined-behaviour checks
tools/test.sh keys sleep     # only these folders of tests/
tools/emulate.sh             # the complete firmware in an emulator
```

Use clang if you have it: `tests/radio-link` then tries more places for its two threads than with gcc. The emulator also needs
[uv](https://docs.astral.sh/uv/) or the Python module `unicorn`; see [boot/README.md](boot/README.md).

## Flash

**Only for the Flow2 with 68 keys.** Do it in this order, and don't skip the backup: nobody else can give you your stock firmware.

1. Put the slider on wired and connect the cable straight to the computer, without a hub.
2. Get into DFU mode: hold Fn and left Shift, then press Esc. This works with the stock firmware and with this one. With this one there is a second
   way that works even if the rest of the firmware hangs: slider on wired, unplug, wait 10 s, hold Esc, plug in, hold Esc for 2 s more.
3. `tools/backup.sh` reads everything twice and saves it as `backup/stock.bin`. Keep a copy somewhere else. It is never overwritten; for a second
   keyboard give a name: `tools/backup.sh second`.
4. `tools/flash.sh build/flow2_68_vial.bin` checks everything and writes nothing.
5. `tools/flash.sh build/flow2_68_vial.bin --write` writes, reads all of it back, and restarts the keyboard only if every byte is right.

If a write fails, the keyboard stays in DFU mode. **Don't unplug it**; run the same command again, or go back.

A downloaded firmware works the same way: unpack it and give the path of its `.bin`, with `SHA256SUMS` beside it. Every run of the GitHub workflow
keeps its files for 90 days; don't flash one whose name ends in `-checks-failed`.

For a backup with another name add `--backup backup/second.bin`.

### How the scripts know the model

The tool for DFU can't tell keyboards apart: every keyboard with this chip looks the same to it. So the scripts read the flash and look at two marks
in it, the USB product id and the Bluetooth name:

| Keys | USB id | Bluetooth name |
|---|---|---|
| 68 | 388D:0001 | `Flow2-68@Lofree` |
| 84 | 388D:0002 | `Flow2-84@Lofree` |
| 100 | 388D:0003 | `Flow2-100@Lofree` |

Both must say 68, in the backup, in the image and on the keyboard. Another model is always refused. If the flash has neither mark, it may still be
an interrupted write, which the scripts recognise from the files. Anything else is refused as unknown. Only if you are sure that it is a Flow2
with 68 keys, add `--unknown-content`.

### What they also check

- Exactly one device is in DFU mode.
- The chip isn't read-protected: a tiny read goes first and is stopped after 10 s. **Never use the tool's option `-t`**: it removes the protection and
  erases the flash. The tool also does that by itself if it is left waiting on a protected chip.
- The backup is complete, undamaged, and the stock firmware of this keyboard.
- Nothing above 128 KiB is in use. The scripts write exactly the first 128 KiB, because the tool would go past the end of the flash otherwise.

## Go back

```sh
tools/restore.sh             # only checks
tools/restore.sh --write     # writes your backup
```

Get into DFU mode first, as above. If you may want your Vial setup again later, save it to a file in Vial before.

## Update Vial

```sh
tools/update-vial.sh             # the newest commit
tools/update-vial.sh COMMIT      # this one, all 40 digits
```

It moves the submodule, builds, runs all tests and prints a report: the size, whether the settings need a new version, and which of the Vial files
that we adapted were changed there. Those are listed in `tools/vial/adapted.txt`; if one changed, look whether our copy needs the same change, then
put the new commit in the list. Nothing is committed; the last lines say how to keep or undo it.

On GitHub, Dependabot looks for a newer Vial once a week and opens a pull request. Its run has the same report in the summary. Nothing is merged by
itself.

## Releases

`.github/workflows/build.yml` runs the build, the settings check, the tests and the emulator for every push to `main` and every pull request. A tag
`v…` does the same and then makes a release with the files of that run.
