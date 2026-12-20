# SPDX-License-Identifier: GPL-2.0-or-later
CC      ?= cc
FW       = ../../keyboards/lofree/flow2
INC      = -Ifake -I$(FW) -I$(FW)/wireless
CFLAGS  += -std=c11 -g $(INC)
STRICT   = -Wall -Wextra -Werror
.DEFAULT_GOAL := check

QUEUE    = $(FW)/wireless/smsg.c
OURS     = test_radio.c fake/fake_hw.c

test_radio: $(OURS) $(FW)/wireless/module.c $(QUEUE) $(wildcard fake/*.h) $(wildcard $(FW)/*.h $(FW)/wireless/*.h)
	$(CC) $(CFLAGS) $(STRICT) -c test_radio.c -o test_radio.o
	$(CC) $(CFLAGS) $(STRICT) -c fake/fake_hw.c -o fake_hw.o
	$(CC) $(CFLAGS) $(STRICT) -c $(FW)/wireless/module.c -o module.o
	$(CC) $(CFLAGS) $(STRICT) -c $(QUEUE) -o smsg.o
	$(CC) -o $@ test_radio.o fake_hw.o module.o smsg.o

check: test_radio
	./test_radio

all: check

# The same tests with address and undefined-behaviour checks.
sanitize:
	$(CC) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(CFLAGS) $(OURS) \
	  $(FW)/wireless/module.c $(QUEUE) -o test_radio_san
	./test_radio_san

clean:
	rm -rf test_radio test_radio_san *.dSYM *.o

.PHONY: all check clean sanitize
