# SPDX-License-Identifier: GPL-2.0-or-later
# QMK's names come from the stand-ins of ../keys, the defaults of the knob from the real keymap.
FW   := ../../keyboards/lofree/flow2
KEYS := ../keys
CFLAGS := -std=c11 -Wall -Wextra -Werror -g -I. -I$(KEYS)/fake -I$(KEYS) -I../radio-link/fake -I$(FW) -DQMK_KEYBOARD_H='"keymap_layout.h"'
SRC    := tests.c fake.c $(FW)/touch_bar.c $(FW)/keymaps/vial/keymap.c
DEPS   := $(SRC) fake.h $(KEYS)/fake/quantum.h $(KEYS)/keymap_layout.h $(FW)/touch_bar.h $(FW)/touch_bar_hw.h $(FW)/flow2.h

test: touch_bar_test
	./touch_bar_test

touch_bar_test: $(DEPS)
	$(CC) $(CFLAGS) -o $@ $(SRC)

# The same tests with address and undefined-behaviour checks.
sanitize: $(DEPS)
	$(CC) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined -o touch_bar_test_san $(SRC)
	./touch_bar_test_san

$(KEYS)/keymap_layout.h: $(FW)/keyboard.json $(KEYS)/layout.py
	$(MAKE) -C $(KEYS) keymap_layout.h

clean:
	rm -rf touch_bar_test touch_bar_test_san *.dSYM

.PHONY: test clean sanitize
