# SPDX-License-Identifier: GPL-2.0-or-later
RAW_ENABLE = yes
UART_DRIVER_REQUIRED = yes

# The touch bar is a knob. touch_bar.c sends its steps itself, so the driver has nothing to do.
ENCODER_ENABLE = yes
ENCODER_DRIVER = custom
ENCODER_MAP_ENABLE = yes

# connection.h here is ours. QMK's own connection feature must stay off.
CONNECTION_ENABLE = no

SRC += esc_at_start.c flow2_settings.c
SRC += keys.c long_press.c settings_reset.c computer.c
SRC += slider.c connection.c
SRC += sleep.c sleep_work.c wireless/lowpower.c wireless/lpwr_wb32.c
SRC += lights.c backlight_flow2.c backlight_driver_common.c
SRC += battery_light.c battery_light_hw.c
SRC += touch_bar.c touch_bar_hw.c
SRC += wireless/module.c wireless/smsg.c wireless/radio_driver.c wireless/radio_hw.c wireless/md_raw.c
