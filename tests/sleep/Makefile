# SPDX-License-Identifier: GPL-2.0-or-later
# Uses the same stand-ins as ../keys, and a chip that stops.
CC      ?= cc
KEYS     = ../keys
FW       = ../../keyboards/lofree/flow2
INC      = -Ifake -I. -I$(KEYS)/fake -I$(KEYS) -I$(FW) -I$(FW)/wireless -I../radio-link/fake
CFLAGS  += -std=c11 -Wall -Wextra -Werror -g -fshort-enums -DRAW_ENABLE $(INC) -include $(FW)/config.h -DQMK_KEYBOARD_H='"keymap_layout.h"'
.DEFAULT_GOAL := check

# All our code, except the files that only drive pins, timers and serial ports.
PARTS    = flow2 flow2_settings keys long_press settings_reset computer connection sleep sleep_work lights slider battery_light touch_bar
RADIO    = module smsg radio_driver md_raw lowpower lpwr_wb32
SRC      = test_sleep.c chip.c $(KEYS)/fake/fake_qmk.c $(FW)/keymaps/vial/keymap.c $(PARTS:%=$(FW)/%.c) $(RADIO:%=$(FW)/wireless/%.c)
HEADERS  = $(wildcard *.h fake/*.h $(KEYS)/fake/*.h $(FW)/*.h $(FW)/wireless/*.h ../radio-link/fake/*.h)

$(KEYS)/keymap_layout.h: $(FW)/keyboard.json $(KEYS)/layout.py
	$(MAKE) -C $(KEYS) keymap_layout.h

test_sleep: $(SRC) $(HEADERS) $(KEYS)/keymap_layout.h
	$(CC) $(CFLAGS) -o $@ $(SRC)

check: test_sleep
	./test_sleep

# The same tests with address and undefined-behaviour checks.
sanitize: $(SRC) $(HEADERS) $(KEYS)/keymap_layout.h
	$(CC) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined -o test_sleep_san $(SRC)
	./test_sleep_san

all: check

clean:
	rm -rf test_sleep test_sleep_san *.dSYM

.PHONY: all check clean sanitize
