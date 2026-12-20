# Slider tests

`make -C tests/slider` builds with `-Wall -Wextra -Werror` and runs everything on this computer.
`fake/` holds small stand-ins for the pins, the clock and the activity call (a `quantum.h`);
the connection part is faked inside `test_slider.c`.

Each test is named `t_<Id>`. The letter groups cases that belong together, the number has no meaning.
Tests starting with `X_` and the three unnamed ones (`t_F_timing`, `no_check_before_start`, `pins_setup`) cover general rules.

The slider's off position in the main loop is tested in `tests/sleep`.
