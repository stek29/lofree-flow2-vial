# Lights tests

`make -C tests/lights` builds with `-Wall -Wextra -Werror` and runs everything on this computer.
`make -C tests/lights sanitize` does the same with address and undefined-behaviour checks.

All our C files run together on the stand-ins of `tests/keys/fake`, with `sleep_fake.c` of `tests/connection` as the sleep part and
the real backlight driver. The test moves the driver's timer by hand and counts the steps of 256 in which the pins are high. So
the time of the main loop and that of the backlight are separate here.

Each test is named `t_<Id>`. The letter groups cases that belong together, the number has no meaning. Tests starting with `X_` cover
general rules.

## Not tested here

- When the keyboard goes dark and wakes up: `tests/sleep`. Tests ending in `_our_part` check what the lights do then.
- The lights in a change to USB: `tests/connection`.
