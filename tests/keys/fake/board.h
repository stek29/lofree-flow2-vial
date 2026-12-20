// SPDX-License-Identifier: GPL-2.0-or-later
// A keyboard to test on: all our C files, the keymap, and stand-ins for QMK, the pins, the radio and the touch bar.
// Every test runs in a process of its own, so all variables have their start values.
#pragma once

#include "quantum.h"
#include "flow2.h"
#include "touch_bar.h"

// ---- Before the start ----
typedef enum { WIRED, WIRELESS, SLIDER_AT_OFF, UNKNOWN } slider_place_t;

extern uint32_t saved_kb;            // Lofree's four bytes. Start value: factory
extern bool     saved_nkro;          // factory: on
extern uint8_t  saved_backlight;     // factory: 1F
extern uint8_t  saved_default_layer; // factory: 0
extern int      saved_writes;        // how often something different was written
extern bool     radio_silent, touch_bar_silent;

void set_saved(uint8_t flags, uint8_t now, uint8_t last_bluetooth, uint8_t last_wireless);
bool is_saved(uint8_t flags, uint8_t now, uint8_t last_bluetooth, uint8_t last_wireless);
void set_slider(slider_place_t place);
void set_cable(bool in);
void set_clock(uint32_t ms); // ms that the keyboard has been on

// ---- Running ----
void start(void);     // QMK's start-up and the first pass of the main loop
void run(uint32_t ms); // passes of the main loop, one each ms
void settle(void);    // start(), 200 ms, and forget what was sent
void forget(void);    // what was sent
uint32_t now_ms(void);

// ---- Keys, by their place in the matrix. Each is one pass of the main loop. ----
typedef struct { uint8_t row, col; } place_t;
void down(place_t key);
void up(place_t key);
void tap(place_t key);
void put(place_t key, uint16_t keycode); // like VIA, on all layers
void contact(place_t key, bool closed); // the switch itself. Found by the scans of run(), 5 ms later like QMK's debounce
void put_on_knob(uint16_t keycode);      // both directions, on all layers
uint16_t keymap_at(uint8_t layer, uint8_t row, uint8_t col);
void combo(uint16_t keycode, bool pressed); // a key without a place in the matrix

#define K_ESC ((place_t){0, 0})
#define K_1 ((place_t){0, 1})
#define K_3 ((place_t){0, 3})
#define K_7 ((place_t){0, 7})
#define K_8 ((place_t){0, 8})
#define K_BSPC ((place_t){0, 13})
#define K_TAB ((place_t){1, 0})
#define K_Q ((place_t){1, 1})
#define K_W ((place_t){1, 2})
#define K_E ((place_t){1, 3})
#define K_R ((place_t){1, 4})
#define K_T ((place_t){1, 5})
#define K_Y ((place_t){1, 6})
#define K_A ((place_t){2, 1})
#define K_S ((place_t){2, 2})
#define K_D ((place_t){2, 3})
#define K_F ((place_t){2, 4})
#define K_G ((place_t){2, 5})
#define K_H ((place_t){2, 6})
#define K_J ((place_t){2, 7})
#define K_HOME ((place_t){2, 14})
#define K_LSFT ((place_t){3, 0})
#define K_N ((place_t){3, 7})
#define K_M ((place_t){3, 8})
#define K_FN ((place_t){4, 10})
#define K_SPC ((place_t){4, 6})
#define K_TAP ((place_t){TOUCH_BAR_TAP_ROW, TOUCH_BAR_TAP_COL}) // a tap on the touch bar
// Places that tests put other keys on
#define K_X1 ((place_t){1, 9})
#define K_X2 ((place_t){1, 10})

// ---- What came out since the last got() ----
//   02:04.05  key report over USB: modifiers, keys       m0070  media     s0081  system
//   rA631     packet to the radio, without its sum        rNAME  the Bluetooth name packet
//   t80FF65   command to the touch bar                    DFU, RESTART, ERASE, WAKE
//   mouse01   mouse report over USB: buttons
//   L4, L0    backlight, P1 all its pins on, and a95 low battery light: only with log_lights
//   u-up      a report "all keys up" that the connection part gives to USB: only with log_usb
//   u-stop    USB stopped and off the bus, u-start: on the bus again: only with log_usb
// Left out: battery and version questions, battery light messages, identity checks, answers.
//   SAVE      Lofree's four bytes are saved, changed or not: only with log_saves
extern bool log_lights, log_usb, log_saves;
bool got_is(const char *expected, const char *file, int line);
#define GOT(expected) do { if (!got_is(expected, __FILE__, __LINE__)) failures++; } while (0)
extern char all_radio[]; // every packet, also those left out above

// ---- Other things to look at ----
extern int  failures;
extern int  light_level;     // of the backlight, as shown
extern bool light_breathing;
extern uint32_t light_first_on; // when it was first on, 0 if never
extern uint8_t  low_light, charge_light;
extern bool restarted;
typedef enum { PIN_IN, PIN_IN_UP, PIN_IN_DOWN, PIN_OUT, PIN_OPEN_DRAIN, PIN_FUNCTION } pin_mode_t;
extern pin_mode_t pin_modes[];
extern int high_writes[]; // how often each pin was written high, also for a moment
int      pin_level(pin_t pin); // as output: 0 or 1. -1 if not an output
int      scans(void);
uint32_t activity(void);

// ---- The computer ----
void computer_sleeps(bool may_wake);
void computer_wakes(void);
extern int      wakes;
extern bool     computer_there; // sets the keyboard up 100 ms after USB starts. Start value: no
extern uint8_t  computer_leds;  // what it sent last
extern bool     bus_low;        // A12 held low: the computer sees nothing
extern int      protocol;       // the last one set, -1 if none
extern report_mouse_t mouse;    // what QMK would send next
extern int      usb_stops;      // also when USB was stopped already
extern uint32_t prepared_at[];  // when sleep was prepared because the computer sleeps
extern int      prepared;
extern bool     typing_nkro;    // keys are sent as NKRO reports, as QMK does by default

#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

typedef struct { const char *name; void (*run)(void); } test_t;
int run_tests(const test_t *tests, size_t count);
bool in_own_process(const char *name, void (*run)(void)); // inside a test. True if it failed. The name is shown only then

void touch(uint8_t position); // a finger on the touch bar
void rest_finger(uint32_t ms); // it rests there, reported every 10 ms. The answers to the bar are left out of what came out

// ---- The radio ----
void radio_connects(void); // says "connected"
void radio_loses(void);    // says "disconnected"
void radio_leds(uint8_t leds);
void radio_version(uint8_t version);
void radio_value(uint8_t packet, uint8_t value);
void radio_says(const uint8_t *data, int length); // raw bytes, read when its thread runs next
void radio_passes(void); // its thread alone, until the queue is empty
extern bool radio_hides_version;
extern int  radio_connects_to; // if not 0: says "connected" as soon as this command (31 to 35, 30) comes
