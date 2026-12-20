# SPDX-License-Identifier: GPL-2.0-or-later
# Uses the same stand-ins as ../keys.
CC      ?= cc
KEYS     = ../keys
FW       = ../../keyboards/lofree/flow2
INC      = -I. -I$(KEYS)/fake -I$(KEYS) -I$(FW) -I$(FW)/wireless -I../radio-link/fake
NAMES    = $(foreach n,1 2 3,-DMD_BT$(n)_NAME='"Flow2-68@Lofree"')
CFLAGS  += -std=c11 -Wall -Wextra -Werror -g -fshort-enums -DRAW_ENABLE $(INC) $(NAMES) -DQMK_KEYBOARD_H='"keymap_layout.h"'
.DEFAULT_GOAL := check

PARTS    = flow2 flow2_settings keys long_press settings_reset computer connection sleep_work lights slider battery_light touch_bar
RADIO    = module smsg radio_driver md_raw
SRC      = test_connection.c sleep_fake.c $(KEYS)/fake/fake_qmk.c $(FW)/keymaps/vial/keymap.c $(PARTS:%=$(FW)/%.c) $(RADIO:%=$(FW)/wireless/%.c)
LOOP     = test_main_loop.c $(FW)/flow2.c
HEADERS  = $(wildcard *.h ../connection/*.h $(KEYS)/fake/*.h $(FW)/*.h $(FW)/wireless/*.h ../radio-link/fake/*.h)
SANITIZE = -fsanitize=address,undefined -fno-sanitize-recover=undefined

$(KEYS)/keymap_layout.h: $(FW)/keyboard.json $(KEYS)/layout.py
	$(MAKE) -C $(KEYS) keymap_layout.h

test_connection: $(SRC) $(HEADERS) $(KEYS)/keymap_layout.h
	$(CC) $(CFLAGS) -o $@ $(SRC)

test_main_loop: $(LOOP) $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(LOOP)

check: test_connection test_main_loop
	./test_connection
	./test_main_loop

# The same tests with address and undefined-behaviour checks.
sanitize: $(SRC) $(HEADERS) $(KEYS)/keymap_layout.h
	$(CC) $(CFLAGS) $(SANITIZE) -o test_connection_san $(SRC)
	./test_connection_san
	$(CC) $(CFLAGS) $(SANITIZE) -o test_main_loop_san $(LOOP)
	./test_main_loop_san

all: check

clean:
	rm -rf test_connection test_connection_san test_main_loop test_main_loop_san *.dSYM

.PHONY: all check clean sanitize
