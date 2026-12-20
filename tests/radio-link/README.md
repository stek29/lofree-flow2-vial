# Radio link tests

`make -C tests/radio-link` builds with `-Wall -Wextra -Werror` and runs everything on this computer (the default
target is `check`). `make sanitize` runs the same tests with address and undefined-behaviour checks.
`make qmk-syntax QMK_DIR=<qmk_firmware or vial-qmk>` compiles all but `radio_hw.c` against QMK's
own `report.h`, `host_driver.h`, `raw_hid.h`, `sync_timer.h` and `uart.h` (three layouts of the report structs); it needs a
checkout and is not part of `check`. It passes on our vial-qmk.
`radio_hw.c` and QMK's real lock need ChibiOS on ARM, so only a firmware build compiles them.

`fake/` holds the clock and the serial port as in `tests/radio-commands`, plus copies of QMK's report, host driver and raw HID
headers (declarations only, as QMK has them), and `host_set_driver`, `host_get_driver` and `raw_hid_send` written as QMK writes them
(`raw_hid_send` calls the active driver's `send_raw_hid`). Nothing that QMK doesn't declare publicly is declared in a fake header.
The other parts (connection, power: `radio_awake`, `radio_host_state`, `radio_wake_for_data`, `radio_switching_off`) and VIA's
`raw_hid_receive` are faked in `test_link.c`.

Each test is named `t_<Id>`. The letter groups cases that belong together, the number has no meaning.
Tests starting with `X_` cover general rules (the 5 ms limit, the length limit, `AF` only with `60`, an `AA`
packet read whole, a report that didn't fit being sent again, and so on). 166 tests in `test_link.c`, 9 in `test_threads.c`.

A "pass" is one pass of the radio thread (`md_thread_pass()`), then one of the main loop (`md_main_task()`). `radio_hw.c` is built with its functions renamed, so that
the tests can bring their own serial number and random numbers, and still test the random numbers (I8) and the thread's loop. Reading the serial number at its real address
isn't tested.

## Both threads at once

`test_threads.c` stops one side at a point, runs the other side there, and lets the first go on. It does that for every point, so the result is always the same.
With clang a point is every read and write of memory that isn't on the stack. gcc can't do that, so there only the places around the lock and while sending are points.

| Stopped | Runs meanwhile |
|---|---|
| The main loop, while it queues one or three packets, pairs, reports seven keys, or asks for the battery | 1 to 3 passes of the thread that send, read an answer, pop, give up, ask for the version, or queue the identity check, with 0 to 39 packets waiting |
| The thread, in the same passes | The same steps of the main loop |
| Sending waiting reports again | The thread, making room |
| Taking VIA data, and receiving it | The other of the two, with 0 to 4 waiting |
| A key report after the reply is missing | The reply, or the next check |
| Changing the connection | A "connected" of the connection before |

Each time everything that went out is compared: nothing lost, doubled, damaged or in another order, each question and check once, the queue never touched without
the lock, and nothing sent with the lock taken.

## Where the tests expect something else than stock does

| Tests | Here |
|---|---|
| I13 to I15, I21, I23 to I25, I27 to I29 | The key report that stock loses after an identity check without a reply goes out once, on the next pass |
| K7, K31 | A report that didn't fit in the queue goes out later, as soon as there is room, and only once. Nothing waiting is sent once USB is in use |
| K22 | Nothing changed, so no `A1` |
| R11 | Half a packet is given up when a pass finds no byte waiting and the last byte was more than 5 ms ago |
| V4 to V7 | VIA data with another length than 32 is answered and ignored |
| V16 | `AF 71` isn't a packet |
| M4 | Media usages `81` and `83` stay media packets |

## Not tested here

- Choosing a connection again after losing it, the steps of sleep, when `A7` is sent, and the voice key. Here only `radio_awake()` and the calls to the other parts are seen.
- VIA's own work: a fake answers.
- `t_K34` makes 3000 random reports and checks that no released key stays, none is listed twice, and every key down is listed.
