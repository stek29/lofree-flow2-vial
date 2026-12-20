# Battery light tests

`make -C tests/battery-light` builds with `-Wall -Wextra -Werror` and runs everything on this computer.
`fake/` holds stand-ins for the QMK pin and timer calls, the PWM part (`battery_light_hw.h`) and the functions
the keyboard code supplies. The main loop is run one pass per millisecond from time 0, except in 22, 23 and the clock tests, which set pass length and start time.

Each test is named `t_<number>`; the number has no meaning. Tests starting with `X_` cover general rules.
`t_14` and `t_20` check that a fade starts at the first step (1, 3, 5 ...), unlike stock. `X_*_clock_0_and_wrap` run the blink, the 2 s wait,
the inactivity timer and the fade at clock value 0 and just before the wrap of the 32-bit clock.

## Not tested

- `battery_light_hw.c` (needs ChibiOS and the board). It is not compiled here.
- How often the inputs are read while asleep. Only whether the lights are on or off is tested.
- The charger pin in sleep is simulated with D2 reading low, not through the pin driver.
