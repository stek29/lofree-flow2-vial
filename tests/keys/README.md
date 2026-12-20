# Key tests

`make -C tests/keys` builds with `-Wall -Wextra -Werror` and runs everything on this computer. `make -C tests/keys sanitize`
does the same with address and undefined-behaviour checks.

All our C files run together with the Vial keymap, except the sleep part, which the tests replace, and the files that need
the chip. `fake/` holds the rest of the keyboard: what we use of QMK, the pins, the radio and the touch bar. `board.h`
says how a test presses keys and looks at what came out. `layout.py` makes the layout macro from `keyboard.json`.

Each test is named `t_<Id>`. The letter groups cases that belong together, the number has no meaning. Where the keyboard differs from stock on
purpose the name ends in `_ours`. Tests starting with `X_` cover general rules. `keymap_table.h` has the default keymap as numbers.

QMK itself isn't tested here. Its handling of plain keys, layers and media keys is a short copy in `fake/fake_qmk.c`, so tests
with plain keys only show that our code lets them through.

## Not tested

- VIA and Vial commands, macros, reports with more than six keys, and the Windows lock on the Windows keys: public code.
- What happens in DFU and after it.
- How long the keyboard waits for a connection: `tests/connection` and `tests/lights`.
- What the start after erasing the settings finds: `tests/start-up`.
