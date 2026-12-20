# Sleep tests

`make -C tests/sleep` builds with `-Wall -Wextra -Werror` and runs everything on this computer. `make -C tests/sleep sanitize`
does the same with address and undefined-behaviour checks.

All our C files run together on the stand-ins of `tests/keys/fake`, also the two that stop the chip. `chip.c` is the chip: registers in memory,
pin interrupts with their edges, and a stop that really stops. The firmware runs in a thread and takes turns with the test. Inside the stop it waits,
and no time passes, until a pin that is armed gets an edge of the right kind. After it the clock switches are gone, as in the chip.

At **every** stop in every test `chip.c` checks that the cable and both slider pins are armed, that interrupts are locked, C7 is high, the backlight
is off and USB is stopped. After it, that the clocks are back before interrupts are allowed. With the backlight on the chip would go straight
through, as its timer's interrupt waits.

Each test is named `t_<Id>`. The letter groups cases that belong together, the number has no meaning. Tests starting with `X_` cover
general rules. Those starting with `W_` are the ways back in: for every reason to sleep, every position of the slider and cable in or out, they
try what wakes the chip.

One pass of the main loop takes 1 ms here, and the radio answers at once. So times differ from the real ones by a few ms.

## What these tests can't show

The order of single register writes, and how many interrupts a held key makes.
Current, the crystal, and whether timers and serial ports keep their settings in a real stop. The stand-in for the touch bar's and the battery
light's pins is a copy of what `touch_bar_hw.c` and `battery_light_hw.c` do, not those files.
