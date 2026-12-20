// SPDX-License-Identifier: GPL-2.0-or-later
#include "quantum.h"
#include "flow2_settings.h"

// First byte. The others are the connection, the last Bluetooth and the last wireless.
#define FLAG_ALWAYS 0x01 // keeps the four bytes from being all zero
#define FLAG_LIGHT_MODE_SHIFT 1
#define FLAG_LIGHT_MODE_MASK 3
#define FLAG_TOUCH_BAR 0x08
#define FLAG_MEDIA_SWAP 0x10
#define FLAG_NUMBER_ROW_F 0x20

flow2_settings_t flow2_settings;

static const flow2_settings_t factory = {
    .light_mode     = LIGHT_MODE_STEADY,
    .touch_bar_on   = true,
    .media_swap     = false,
    .number_row_f   = false,
    .connection     = CONN_USB,
    .last_bluetooth = CONN_BT1,
    .last_wireless  = CONN_BT1,
};

void flow2_settings_save(void) {
    const flow2_settings_t *s     = &flow2_settings;
    uint8_t                 flags = FLAG_ALWAYS | s->light_mode << FLAG_LIGHT_MODE_SHIFT;

    if (s->touch_bar_on) flags |= FLAG_TOUCH_BAR;
    if (s->media_swap) flags |= FLAG_MEDIA_SWAP;
    if (s->number_row_f) flags |= FLAG_NUMBER_ROW_F;
    eeconfig_update_kb(flags | (uint32_t)s->connection << 8 | (uint32_t)s->last_bluetooth << 16 | (uint32_t)s->last_wireless << 24);
}

void flow2_settings_load(void) {
    flow2_settings_t *s   = &flow2_settings;
    uint32_t          raw = eeconfig_read_kb();

    if (raw == 0) {
        *s = factory;
        flow2_settings_save();
        keymap_config.nkro = true;
        eeconfig_update_keymap(&keymap_config);
        return;
    }

    uint8_t mode = (raw >> FLAG_LIGHT_MODE_SHIFT) & FLAG_LIGHT_MODE_MASK;

    s->light_mode     = mode > LIGHT_MODE_BREATHING ? factory.light_mode : (light_mode_t)mode;
    s->touch_bar_on   = raw & FLAG_TOUCH_BAR;
    s->media_swap     = raw & FLAG_MEDIA_SWAP;
    s->number_row_f   = raw & FLAG_NUMBER_ROW_F;
    s->connection     = (uint8_t)(raw >> 8);
    s->last_bluetooth = (uint8_t)(raw >> 16);
    s->last_wireless  = (uint8_t)(raw >> 24);

    if (s->connection >= CONN_COUNT) s->connection = factory.connection;
    if (!conn_is_bluetooth(s->last_bluetooth)) s->last_bluetooth = factory.last_bluetooth;
    if (!conn_is_wireless(s->last_wireless)) s->last_wireless = factory.last_wireless;
}
