# SPDX-License-Identifier: GPL-2.0-or-later
# Uses the same stand-ins as ../keys and the sleep part of ../connection, but the real backlight driver, QMK's own from vial-qmk.
QMK_DRIVERS = ../../vial-qmk/platforms/chibios/drivers
CC      ?= cc
KEYS     = ../keys
FW       = ../../keyboards/lofree/flow2
INC      = -I../connection -I$(KEYS)/fake -I$(KEYS) -I$(FW) -I$(FW)/wireless -I../radio-link/fake
NAMES    = $(foreach n,1 2 3,-DMD_BT$(n)_NAME='"Flow2-68@Lofree"')
CFLAGS  += -std=c11 -Wall -Wextra -Werror -g -fshort-enums -DRAW_ENABLE -DREAL_BACKLIGHT_DRIVER -DPROTOCOL_CHIBIOS -DBACKLIGHT_BREATHING -DBACKLIGHT_GPT_DRIVER=GPTD3 $(INC) $(NAMES) -DQMK_KEYBOARD_H='"keymap_layout.h"'
.DEFAULT_GOAL := check

PARTS    = flow2 flow2_settings keys long_press settings_reset computer connection sleep_work lights slider battery_light touch_bar
RADIO    = module smsg radio_driver md_raw
SRC      = test_lights.c ../connection/sleep_fake.c $(KEYS)/fake/fake_qmk.c $(FW)/keymaps/vial/keymap.c $(QMK_DRIVERS)/backlight_timer.c $(PARTS:%=$(FW)/%.c) $(RADIO:%=$(FW)/wireless/%.c)
HEADERS  = $(wildcard *.h ../connection/*.h $(KEYS)/fake/*.h $(FW)/*.h $(FW)/wireless/*.h ../radio-link/fake/*.h)
SANITIZE = -fsanitize=address,undefined -fno-sanitize-recover=undefined

$(KEYS)/keymap_layout.h: $(FW)/keyboard.json $(KEYS)/layout.py
	$(MAKE) -C $(KEYS) keymap_layout.h

test_lights: $(SRC) $(HEADERS) $(KEYS)/keymap_layout.h
	$(CC) $(CFLAGS) -o $@ $(SRC) -lm

check: test_lights
	./test_lights

# The same tests with address and undefined-behaviour checks.
sanitize: $(SRC) $(HEADERS) $(KEYS)/keymap_layout.h
	$(CC) $(CFLAGS) $(SANITIZE) -o test_lights_san $(SRC) -lm
	./test_lights_san

all: check

clean:
	rm -rf test_lights test_lights_san *.dSYM

.PHONY: all check clean sanitize
