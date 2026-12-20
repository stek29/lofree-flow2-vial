# SPDX-License-Identifier: GPL-2.0-or-later
CC      ?= cc
CFLAGS  += -std=c11 -Wall -Wextra -Werror -g -Ifake -I../../keyboards/lofree/flow2
.DEFAULT_GOAL := check
SRC      = test_battery_light.c fake/fake_hw.c ../../keyboards/lofree/flow2/battery_light.c

test_battery_light: $(SRC) $(wildcard fake/*.h) $(wildcard ../../keyboards/lofree/flow2/*.h)
	$(CC) $(CFLAGS) -o $@ $(SRC)

check: test_battery_light
	./test_battery_light

all: check

clean:
	rm -rf test_battery_light test_battery_light.dSYM

.PHONY: all check clean
