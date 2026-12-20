# SPDX-License-Identifier: GPL-2.0-or-later
CC      ?= cc
CFLAGS  += -std=c11 -Wall -Wextra -Werror -g -Ifake -I../../keyboards/lofree/flow2
.DEFAULT_GOAL := check
SRC      = test_slider.c fake/fake_hw.c ../../keyboards/lofree/flow2/slider.c

test_slider: $(SRC) $(wildcard fake/*.h) $(wildcard ../../keyboards/lofree/flow2/*.h)
	$(CC) $(CFLAGS) -o $@ $(SRC)

check: test_slider
	./test_slider

all: check

clean:
	rm -rf test_slider test_slider.dSYM

.PHONY: all check clean
