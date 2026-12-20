# SPDX-License-Identifier: GPL-2.0-or-later
CC      ?= cc
FW       = ../../keyboards/lofree/flow2
INC      = -Ifake -I$(FW) -I$(FW)/wireless
CFLAGS  += -std=c11 -g -DRAW_ENABLE $(INC)
STRICT   = -Wall -Wextra -Werror
.DEFAULT_GOAL := check

WIRELESS = $(FW)/wireless
MODULES  = module md_raw radio_driver smsg
SOURCES  = $(addprefix $(WIRELESS)/,$(addsuffix .c,$(MODULES)))
HEADERS  = $(wildcard fake/*.h) $(wildcard $(FW)/*.h $(WIRELESS)/*.h)
# radio_hw.c is built too, with its functions named real_..., because the tests bring their own.
HW       = -Dmd_thread_start=real_thread_start -Dmd_read_serial=real_read_serial -Dmd_ident_random=real_ident_random
SAN      = -fsanitize=address,undefined -fno-sanitize-recover=undefined
# test_threads.c stops the main loop before every read and write of memory. clang can do that, gcc can't: there it stops
# only around the lock and while sending.
POINTS  := $(shell $(CC) -fsanitize-coverage=edge,trace-loads,trace-stores -x c -fsyntax-only /dev/null 2>/dev/null && echo -fsanitize-coverage=edge,trace-loads,trace-stores)

test_link: test_link.c fake/fake_hw.c $(SOURCES) $(WIRELESS)/radio_hw.c $(HEADERS)
	$(CC) $(CFLAGS) $(STRICT) $(HW) -c $(WIRELESS)/radio_hw.c -o radio_hw.o
	$(CC) $(CFLAGS) $(STRICT) test_link.c fake/fake_hw.c $(SOURCES) radio_hw.o -o $@

# The queue's own file is part of test_threads.c, so that the test knows where the queue lies in memory.
THREADS  = $(filter-out %/smsg.c,$(SOURCES))
test_threads: test_threads.c fake/fake_hw.c $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) $(STRICT) -c fake/fake_hw.c -o threads_fake_hw.o
	$(CC) $(CFLAGS) $(STRICT) $(POINTS) $(if $(POINTS),-DEVERY_ACCESS) test_threads.c $(THREADS) threads_fake_hw.o -o $@

check: test_link test_threads
	./test_link
	./test_threads

all: check

# The same files, without radio_hw.c, against QMK's own headers. QMK_DIR is a checkout of qmk_firmware or vial-qmk.
# module.c asks for quantum.h, which can't be used without a keyboard; a one-line stand-in made here gives
# it the real timer and uart headers instead. The lock is the fake one, because QMK's needs ChibiOS on ARM.
# Everything else is QMK's.
STUB = qmk-stub
qmk-syntax:
	test -n "$(QMK_DIR)" || { echo "set QMK_DIR"; exit 1; }
	mkdir -p $(STUB)
	printf '#include <string.h>\n#include "sync_timer.h"\n#include "uart.h"\n' > $(STUB)/quantum.h
	cp fake/atomic_util.h $(STUB)/atomic_util.h
	for c in "" "-DMOUSE_EXTENDED_REPORT -DWHEEL_EXTENDED_REPORT" "-DKEYBOARD_SHARED_EP -DMOUSE_SHARED_EP"; do \
	  for f in $(MODULES); do \
	    $(CC) -std=c11 -fsyntax-only -Wall -Wextra -Werror -DRAW_ENABLE -DNKRO_ENABLE $$c \
	      -I$(STUB) -I$(QMK_DIR)/tmk_core/protocol -I$(QMK_DIR)/quantum -I$(QMK_DIR)/drivers -I$(QMK_DIR)/platforms \
	      -I$(FW) -I$(WIRELESS) $(WIRELESS)/$$f.c || exit 1; \
	  done; done
	rm -rf $(STUB)

# The same tests with address and undefined-behaviour checks.
sanitize: test_link.c test_threads.c
	$(CC) $(SAN) $(CFLAGS) $(HW) -c $(WIRELESS)/radio_hw.c -o radio_hw_san.o
	$(CC) $(SAN) $(CFLAGS) test_link.c fake/fake_hw.c $(SOURCES) radio_hw_san.o -o test_link_san
	$(CC) $(SAN) $(CFLAGS) -c fake/fake_hw.c -o threads_fake_hw_san.o
	$(CC) $(SAN) $(CFLAGS) $(POINTS) $(if $(POINTS),-DEVERY_ACCESS) test_threads.c $(THREADS) threads_fake_hw_san.o -o test_threads_san
	./test_link_san
	./test_threads_san

clean:
	rm -rf test_link test_threads test_link_san test_threads_san *.dSYM *.o qmk-stub

.PHONY: all check clean qmk-syntax sanitize
