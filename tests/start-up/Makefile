# SPDX-License-Identifier: GPL-2.0-or-later
# Uses the same stand-ins as ../keys, and our real sleep part up to the stop itself.
CC      ?= cc
KEYS     = ../keys
FW       = ../../keyboards/lofree/flow2
INC      = -I$(KEYS)/fake -I$(KEYS) -I$(FW) -I$(FW)/wireless -I../radio-link/fake
CFLAGS  += -std=c11 -Wall -Wextra -Werror -g -fshort-enums -DRAW_ENABLE $(INC) -include $(FW)/config.h -DQMK_KEYBOARD_H='"keymap_layout.h"'
.DEFAULT_GOAL := check

PARTS    = flow2 flow2_settings keys long_press settings_reset computer connection sleep_work lights sleep slider battery_light touch_bar
RADIO    = module smsg radio_driver md_raw lowpower
SRC      = test_start_up.c $(KEYS)/fake/fake_qmk.c $(FW)/keymaps/vial/keymap.c $(PARTS:%=$(FW)/%.c) $(RADIO:%=$(FW)/wireless/%.c)
ESC      = test_esc.c $(FW)/esc_at_start.c
HEADERS  = $(wildcard $(KEYS)/fake/*.h $(FW)/*.h $(FW)/wireless/*.h ../radio-link/fake/*.h)

$(KEYS)/keymap_layout.h: $(FW)/keyboard.json $(KEYS)/layout.py
	$(MAKE) -C $(KEYS) keymap_layout.h

test_start_up: $(SRC) $(HEADERS) $(KEYS)/keymap_layout.h
	$(CC) $(CFLAGS) -o $@ $(SRC)

test_esc: $(ESC) $(HEADERS)
	$(CC) $(CFLAGS) -std=gnu11 -o $@ $(ESC)

check: test_start_up test_esc
	./test_start_up
	./test_esc

# The same tests with address and undefined-behaviour checks.
sanitize: $(SRC) $(ESC) $(HEADERS) $(KEYS)/keymap_layout.h
	$(CC) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined -o test_start_up_san $(SRC)
	./test_start_up_san
	$(CC) $(CFLAGS) -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o test_esc_san $(ESC)
	./test_esc_san

all: check

clean:
	rm -rf test_start_up test_start_up_san test_esc test_esc_san *.dSYM

.PHONY: all check clean sanitize
