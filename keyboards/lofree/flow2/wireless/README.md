# Radio part

Code for the Bluetooth / 2.4 GHz module. Its protocol is described in [radio.md](../../../../docs/radio.md).
"Public module" is Westberry's `wireless`, "stock" is Lofree's firmware.

| File | What it does |
|---|---|
| `smsg.c` | The send queue (public module, with a lock around every access) |
| `module.c`, `module.h` | Packets to and from the radio: checksum, commands, queue, receiving, radio state, battery and version, identity check |
| `radio_hw.c` | What needs ChibiOS or the chip: the thread, the serial number, stock's random numbers |
| `md_raw.c` | VIA data from the radio, handed to QMK's raw HID |
| `lowpower.c`, `lowpower.h`, `lpwr_wb32.c` | Sleep, see `../sleep.h`. Not a part of the radio code, but from the same public module |
| `radio_driver.c`, `radio_driver.h` | QMK host driver for the radio (key, NKRO, media, system, mouse), `radio_release_all()`, `radio_send_layers()` |

Build: the five `.c` files of the radio, `RAW_ENABLE`, `NKRO_ENABLE`. Call `md_init()` once, after ChibiOS has started and when the functions below can be
called, because it starts the thread. Call `md_main_task()` on every pass of the main loop.
When a wireless connection is chosen, call `md_devs_change(devs, pairing)` after `connection_current()` has changed, and
`host_set_driver(&radio_host_driver)`. Then save the choice and call `md_devs_chosen(devs)`. For USB set USB's own driver again.

## Two threads

| | Radio thread | Main loop |
|---|---|---|
| Runs | `md_thread_pass()`, then sleeps 50 µs, for ever | `md_main_task()` once per pass, and QMK's calls of the host driver |
| Does | Send step, receive, identity check, version question, in this order | VIA data, reports that wait to be sent again, battery question. Queues everything else |
| Priority | `HIGHPRIO` (255): it interrupts the main loop anywhere | Normal. It runs only while the thread sleeps or waits for room in the serial port |

RAM: 4304 bytes for the thread's working area, about 7.1 KB for the whole radio part (the queue takes 2.3 KB).

The lock is QMK's `ATOMIC_BLOCK_RESTORESTATE`, which is ChibiOS's system lock. It is held only while a packet is copied or a few values are changed, never while
sending. Only the radio thread uses the serial port.

Every static variable, after `md_init()`, which sets them before the thread exists:

| File | Variable | Used by | Protected by |
|---|---|---|---|
| `smsg.c` | `smsg_instance`, `smsg_ptr`, `smsg_buffer` | Both | Lock, in every function |
| `module.c` | `via_data`, `via_first`, `via_count` | Thread adds, main loop takes | Lock |
| | `ident_waiting`, `ident_asked` | Both | Lock |
| | `md_info.state`, `.indicator` | Thread and main loop write, main loop reads | One byte each, written at once. Between the thread's check of the connection and its write nothing can run |
| | `md_info.version`, `.bat`, `.bat2` | Thread writes, main loop reads | One byte each |
| | `md_pkt_payload`, `smsg_timer`, `smsg_timeout`, `smsg_sends`, `smsg_max_sends`, `noted_conn`, `version_asks` | Thread | Not shared |
| | `rx_buf`, `rx_count`, `rx_need`, `rx_sum`, `rx_via_ok`, `rx_time` | Thread | Not shared |
| | `ident_due`, `ident_since`, `ident_delay`, `ident_known`, `ident_radio`, `ident_clocks`, `ident_clock_next` | Thread | Not shared |
| | `md_selected_devs`, `md_chosen_devs`, `bat_timer` | Main loop. The thread queues only the version question, which changes no device | Not shared |
| `md_raw.c` | None | | |
| `radio_driver.c` | All: `a1_data`, `a2_data`, `a1_due`, `a2_due`, `extra_pkt`, `extra_len`, `nk_mods`, `nk_places`, `nk_a2` | Main loop | Not shared |
| `lowpower.c` | `lpwr_state`, `lpwr_timestamp` | Both | The thread changes them together, with the lock. The main loop writes one at a time |
| | `lpwr_requested` | Both | One byte each |
| | `lpwr_mode` | Main loop | Not shared |
| | `lpwr_wakeupcd` | Main loop, pin interrupts | One byte |
| `radio_hw.c` | `md_thread_area` | Thread, as its stack | Not shared |

The thread can add a packet of its own between two that the main loop queues one after the other, for example during pairing. Stock does the same.
While the main loop is busy or stopped, the radio is still served, but VIA data, the battery question and waiting reports have to wait.

## Reports that wait

A key, media or system report that doesn't fit in the queue waits in the driver, and `md_main_task()` queues it when there is room. Once `radio_switching_off()` is
true, waiting keys go out as zeros, a waiting press of a media or system key is dropped, and a waiting release is still sent. `radio_release_all()` drops everything
that waits, and so does a pass with USB in use.

## Identity check

Sent 1 to 20.999 s after each "connected", and judged, as in [radio.md](../../../../docs/radio.md#identity-check). If the reply is missing, stock throws one key report away. Here
`md_queue_packet()` refuses that report once, the driver keeps it like one that didn't fit, and `md_main_task()` queues it on the next pass.

## VIA data over the radio

- **In.** The radio's `AF 60 20 <32 bytes> <sum>` packet is answered, and the thread keeps the 32 bytes for the main loop. There
  `md_main_task()` gives them to `raw_hid_receive()`, by way of `md_receive_raw_cb()` in `md_raw.c`. That is the function QMK's USB raw HID calls. In plain QMK it is the one in `quantum/via.c`. In Vial it is the same
  function in Vial's copy of `via.c`, which hands the Vial commands on to `vial_handle_cmd()`. Everything works as over USB, in the main loop.
- **Out.** VIA, and Vial, end by calling `raw_hid_send()`. QMK's `raw_hid_send()` calls the `send_raw_hid` of the active host driver
  (`quantum/raw_hid.c`, `host_raw_hid_send()` in `tmk_core/protocol/host.c`, in qmk_firmware and in vial-qmk). `radio_host_driver`
  has `md_send_raw()` there, which queues `AF 61 20 <32 bytes> <sum>`. USB's driver keeps its own, so USB's VIA works unchanged,
  and the reply goes where the connection in use is: to USB on USB, to the radio on any wireless connection.
- Nothing in QMK is renamed, wrapped or redefined. (The public module redefines `raw_hid_send` by line number in `via.c`, which
  breaks with Vial. That is left out.) This needs the driver to be found by `host_set_driver()`, so `CONNECTION_ENABLE` must stay off.
- `send_raw_hid` in the host driver needs QMK 0.29 or newer. Our base, the current vial-qmk, has it. Stock's QMK 0.28 doesn't.
- Up to 4 packets wait for the main loop. One more is answered and dropped whole.
- Only length 32 is passed on. Other lengths are answered and ignored.

## Functions the other parts must supply

They are declared in `module.h` and `connection.h`. Those called from the radio thread must be short and must not wait. What they change or read together
with the main loop needs a lock.

| Function | Part | Called from | What it should do |
|---|---|---|---|
| `bool radio_awake(void)` | Power | Both | False while the keyboard sleeps, is about to, or is waking up |
| `void radio_host_state(bool awake)` | Power | **Radio thread** | `60 01` is true, anything else false. If true and the keyboard is going to sleep, asleep or waking up: start waking up and count the delay from now. If false and awake: ask for sleep (and drop the request on USB) |
| `void radio_wake_for_data(void)` | Power | **Radio thread** | VIA data came in while `radio_awake()` is false. Start waking up, without restarting the delay |
| `bool radio_switching_off(void)` | Power | Main loop | True once switching off, or sleep on low battery, has begun. Key and mouse reports become zeros, media and system reports are left out |
| `connection_current()` and the others in `connection.h` | Connection | `connection_current()`: both. The others: main loop | As written there. `connection_current()` is used to judge a `5B` packet, so it must be a plain read of one byte |

The other parts call these:

| Function | Who | When |
|---|---|---|
| `md_devs_change(devs, pairing)` | Connection | When a connection is chosen. Sets state "disconnected" and host LEDs 0 if it is another connection or pairing, then queues the commands, except the last one |
| `md_devs_chosen(devs)` | Connection | After saving the choice. Queues the last command: `9E` for Bluetooth, `FF` for 2.4 GHz, none for USB |
| `radio_release_all()` | Connection | When leaving wireless for USB, also when not connected. Drops the reports that wait, then releases all keys if connected |
| `radio_send_layers(mac)` | Layers, sleep | Where stock sends `A7` |
| `md_send_devctrl()`, `md_inquire_bat()` and the others in `module.h` | Power, connection | See [radio.md](../../../../docs/radio.md#commands) |

## Not done here

Choosing a connection again after losing it, the connection light, sleep and waking up, switching off and the sleep commands (`55`, `57`,
`11` before sleep) belong to other parts.
