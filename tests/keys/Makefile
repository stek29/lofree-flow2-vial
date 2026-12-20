# SPDX-License-Identifier: GPL-2.0-or-later
CC      ?= cc
FW       = ../../keyboards/lofree/flow2
INC      = -Ifake -I. -I$(FW) -I$(FW)/wireless -I../radio-link/fake
NAMES    = $(foreach n,1 2 3,-DMD_BT$(n)_NAME='"Flow2-68@Lofree"')
CFLAGS  += -std=c11 -Wall -Wextra -Werror -g -fshort-enums -DRAW_ENABLE $(INC) $(NAMES) -DQMK_KEYBOARD_H='"keymap_layout.h"'
.DEFAULT_GOAL := check

# All our code, except the sleep part (the tests have their own) and the files that need the chip.
PARTS    = flow2 flow2_settings keys long_press settings_reset computer connection sleep_work lights slider battery_light touch_bar
RADIO    = module smsg radio_driver md_raw
SRC      = test_keys.c fake/fake_qmk.c sleep_rest.c $(FW)/keymaps/vial/keymap.c $(PARTS:%=$(FW)/%.c) $(RADIO:%=$(FW)/wireless/%.c)
HEADERS  = $(wildcard *.h fake/*.h $(FW)/*.h $(FW)/wireless/*.h ../radio-link/fake/*.h)

keymap_layout.h: $(FW)/keyboard.json layout.py
	{ echo '#include "flow2.h"'; python3 layout.py $(FW)/keyboard.json; } > $@

test_keys: $(SRC) $(HEADERS) keymap_layout.h
	$(CC) $(CFLAGS) -o $@ $(SRC)

check: test_keys
	./test_keys

# The same tests with address and undefined-behaviour checks.
sanitize: $(SRC) $(HEADERS) keymap_layout.h
	$(CC) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined -o test_keys_san $(SRC)
	./test_keys_san

all: check

clean:
	rm -rf test_keys test_keys_san *.dSYM keymap_layout.h

.PHONY: all check clean sanitize
