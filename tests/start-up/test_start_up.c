// SPDX-License-Identifier: GPL-2.0-or-later
// Start-up. A test is named t_<Id>; the letter groups cases that belong together. X_ tests cover general rules.
#include <stdio.h>
#include "board.h"
#include "flow2_settings.h"
#include <ch.h>
#include "wireless/lowpower.h"

#define TOUCH_ON "t800065 t800065"
#define TOUCH_OFF "t80FF65 t80FF65"

static uint32_t started;

// ---- The stop itself. tests/sleep has the rest. Here the chip only notes the time and goes straight through. ----
static uint32_t stopped_at;

void lpwr_exti_init(void) {}
void lpwr_clock_enable(void) {}
void matrix_init_pins(void) {}
void chSysDisable(void) {}
void chSysEnable(void) {}
void mcu_stop_mode(void) { if (!stopped_at) stopped_at = now_ms(); }

static void power_on(void) {
    started = now_ms();
    start();
}
// The first 99 ms: only the touch bar's command. Then the step.
static void first_step(const char *touch_bar, const char *radio) {
    power_on();
    run(99);
    GOT(touch_bar);
    CHECK(light_level == 0);
    run(1);
    run(4); // the radio takes a packet per ms or faster
    GOT(radio);
}
static bool light_came_at_the_step(void) { return light_first_on >= started + 100 && light_first_on < started + 105; }

// ---- The step after 100 ms ----
static void t_T1(void) { first_step(TOUCH_ON, "rA655 rA657 rA780"); CHECK(is_saved(0x0B, 0, 1, 1)); }
static void t_T2(void) { power_on(); run(99); CHECK(!strstr(all_radio, "rA655")); run(1); CHECK(strstr(all_radio, "rA655")); run(3000); CHECK(!strstr(strstr(all_radio, "rA655") + 1, "rA655")); }
static void t_T3(void) { power_on(); CHECK(pin_level(C7) == 1); run(700); CHECK(pin_level(C7) == 1); }
static void t_T4(void) { t_T1(); CHECK(light_came_at_the_step()); CHECK(light_level == 3); CHECK(!light_breathing); }
static void t_T5(void) { power_on(); run(3000); CHECK(saved_writes == 0); }
static void t_T6(void) { set_saved(0x0B, 2, 2, 2); first_step(TOUCH_ON, "rA655 rA657 rA611 rA780"); CHECK(is_saved(0x0B, 0, 2, 2)); CHECK(light_came_at_the_step()); }
static void wireless(uint8_t now, uint8_t last_bluetooth, uint8_t last_wireless) {
    set_slider(WIRELESS); set_cable(false);
    set_saved(0x0B, now, last_bluetooth, last_wireless);
}
static void t_T7(void) { wireless(0, 1, 1); first_step(TOUCH_ON, "rA655 rA657 rA631 rA69E rA780"); CHECK(is_saved(0x0B, 1, 1, 1)); CHECK(light_came_at_the_step()); }
static void t_T8(void) { wireless(2, 2, 2); first_step(TOUCH_ON, "rA655 rA657 rA632 rA69E rA780"); CHECK(is_saved(0x0B, 2, 2, 2)); CHECK(light_came_at_the_step()); }
static void t_T9(void) { wireless(0, 2, 6); first_step(TOUCH_ON, "rA655 rA657 rA630 rA6FF rA780"); CHECK(is_saved(0x0B, 6, 2, 6)); CHECK(light_came_at_the_step()); }
static void t_T10(void) { saved_default_layer = 2; first_step(TOUCH_ON, "rA655 rA657 rA781"); CHECK(light_came_at_the_step()); }
static void t_T11(void) { saved_default_layer = 1; first_step(TOUCH_ON, "rA655 rA657 rA780"); CHECK(light_came_at_the_step()); }
static void t_T12(void) { set_slider(SLIDER_AT_OFF); set_saved(0x0B, 2, 2, 2); first_step(TOUCH_ON, "rA655 rA657 rA632 rA69E rA780"); CHECK(is_saved(0x0B, 2, 2, 2)); CHECK(light_first_on == 0); }
static void t_T13(void) {
    set_slider(SLIDER_AT_OFF); set_cable(false); power_on(); run(120); GOT(TOUCH_ON " t800A65 rA655 rA657 rA780"); CHECK(light_came_at_the_step());
    CHECK(saved_backlight == 0x1F); CHECK(saved_writes == 0);
    run(300); CHECK(stopped_at >= started + 249); CHECK(stopped_at <= started + 269); CHECK(lpwr_get_mode() == LPWR_MODE_OFF);
}

// ---- Saved settings ----
static void t_E1_our_part(void) {
    saved_kb = 0; saved_nkro = false; saved_backlight = 0;
    first_step(TOUCH_ON, "rA655 rA657 rA780");
    CHECK(is_saved(0x0B, 0, 1, 1)); CHECK(saved_nkro); CHECK(keymap_config.nkro); CHECK(saved_backlight == 0x1F);
    CHECK(light_level == 3); CHECK(!light_breathing);
}
static void t_E5(void) { saved_kb = 0; saved_nkro = false; first_step(TOUCH_ON, "rA655 rA657 rA780"); CHECK(is_saved(0x0B, 0, 1, 1)); CHECK(saved_nkro); CHECK(keymap_config.nkro); }
static void t_E6(void) { set_saved(0, 0, 1, 1); saved_nkro = false; first_step(TOUCH_OFF, "rA655 rA657 rA780"); CHECK(is_saved(0, 0, 1, 1)); CHECK(!keymap_config.nkro); CHECK(saved_writes == 0); }
static void t_E7(void) { saved_backlight = 0; power_on(); run(105); CHECK(saved_backlight == 0x1F); CHECK(light_level == 3); }
static void t_E8(void) { saved_backlight = 0x04; power_on(); run(99); CHECK(saved_backlight == 0x04); run(5); CHECK(saved_backlight == 0x15); CHECK(light_level == 2); }
static void t_E9(void) { saved_backlight = 0xFD; power_on(); run(3000); CHECK(saved_backlight == 0xFD); CHECK(light_level == 4); }
static void t_E10(void) { saved_backlight = 0x1C; power_on(); run(3000); CHECK(saved_backlight == 0x1C); CHECK(light_first_on == 0); CHECK(saved_writes == 0); }

static void X_saved_breathing(void) { set_saved(0x0D, 0, 1, 1); power_on(); run(105); CHECK(light_level == 3); CHECK(light_breathing); }
// Values that don't exist. Stock takes them as they are, ours takes the factory value and doesn't save it.
static void X_saved_wave(void) { set_saved(0x0F, 0, 1, 1); power_on(); run(105); CHECK(flow2_settings.light_mode == LIGHT_MODE_WAVE); CHECK(light_level == 3); CHECK(light_wave); CHECK(saved_writes == 0); }
static void X_connections_that_dont_exist(void) {
    for (int bad = 0; bad < 256; bad++) {
        set_saved(0x0B, bad, bad, bad);
        flow2_settings_load();
        CHECK(flow2_settings.connection == (bad <= 6 ? bad : 0));
        CHECK(flow2_settings.last_bluetooth == (bad >= 1 && bad <= 5 ? bad : 1));
        CHECK(flow2_settings.last_wireless == (bad >= 1 && bad <= 6 ? bad : 1));
    }
    CHECK(saved_writes == 0);
}
static void X_bad_connection_and_slider_on_wireless(void) { wireless(9, 0, 0); first_step(TOUCH_ON, "rA655 rA657 rA631 rA69E rA780"); CHECK(is_saved(0x0B, 1, 1, 1)); }

// ---- Missing parts ----
static void silent(void) { radio_silent = touch_bar_silent = true; set_cable(false); }
// Only that our set-up waits for nothing. The 124 ms are checked in the emulator.
static void t_M4(void) { silent(); power_on(); CHECK(now_ms() == started); }
static void t_M5(void) {
    silent(); power_on(); run(3000);
    int questions = 0;
    const char *packet = all_radio;
    while (!strncmp(packet, " rA670", 6)) { questions++; packet += 6; }
    CHECK(questions == 41); CHECK(!strncmp(packet, " rA655", 6));
}
static void t_M6(void) { silent(); power_on(); run(99); CHECK(light_level == 0); run(5); CHECK(light_came_at_the_step()); }

// ---- Order and pins ----
// No erase, no write, no restart. Esc itself goes to DFU much earlier, see test_esc.c.
static void t_F1_bootmagic(void) {
    uint32_t before = now_ms();
    bootmagic_scan();
    CHECK(scans() == 2); CHECK(now_ms() - before == 5); CHECK(saved_writes == 0); CHECK(!restarted); GOT("");
}
static void t_P1_our_pins(void) {
    power_on();
    CHECK(pin_level(C7) == 1); CHECK(pin_level(B7) == 0);
    const pin_t inputs[] = {B9, C14, C15, D2};
    for (size_t i = 0; i < ARRAY_SIZE(inputs); i++) CHECK(pin_level(inputs[i]) == -1);
    CHECK(charge_light == 0); CHECK(low_light == 0); CHECK(light_level == 0);
}
static void X_keys_work_before_the_step(void) { power_on(); run(10); GOT(TOUCH_ON); tap(K_A); GOT("00:04 00:"); }

#define T(name) {#name, name}
static const test_t tests[] = {
    T(t_T1), T(t_T2), T(t_T3), T(t_T4), T(t_T5), T(t_T6), T(t_T7), T(t_T8), T(t_T9), T(t_T10), T(t_T11), T(t_T12), T(t_T13),
    T(t_E1_our_part), T(t_E5), T(t_E6), T(t_E7), T(t_E8), T(t_E9), T(t_E10), T(X_saved_breathing), T(X_saved_wave),
    T(X_connections_that_dont_exist), T(X_bad_connection_and_slider_on_wireless), T(t_M4), T(t_M5), T(t_M6), T(t_F1_bootmagic),
    T(t_P1_our_pins), T(X_keys_work_before_the_step),
};

int main(void) { return run_tests(tests, ARRAY_SIZE(tests)); }
