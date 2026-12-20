// Copyright 2024 Su (@isuua)
// SPDX-License-Identifier: GPL-2.0-or-later

// The send queue. Both the main loop and the radio thread add packets, so every function here takes the lock:
// interrupts and thread switches are off, only while a packet is copied. Nothing here waits or sends.

#include "smsg.h"
#include <string.h>
#include "atomic_util.h"

#ifndef SMSG_NUM
#    define SMSG_NUM 40
#endif

#ifndef SMSG_PAYLOAD_LEN
#    define SMSG_PAYLOAD_LEN 50
#endif

#define SMSG_BUF_SIZE (SMSG_NUM * SMSG_PAYLOAD_LEN)
#define END_PTR ((smsg_ptr_t *)&smsg_instance.ptr[SMSG_NUM - 1])
#define FREE_SPACE ((uint32_t)(&smsg_buffer[SMSG_BUF_SIZE - 1] - smsg_instance.buffer))

typedef struct {
    uint8_t *head;
    uint8_t *tail;
} smsg_ptr_t;

typedef struct {
    smsg_states_t state;
    smsg_ptr_t *ptr;
    smsg_ptr_t *in_ptr;
    smsg_ptr_t *out_ptr;
    uint8_t *buffer;
} smsg_t;

static smsg_ptr_t smsg_ptr[SMSG_NUM];
static uint8_t smsg_buffer[SMSG_BUF_SIZE];
static smsg_t smsg_instance;

void smsg_init(void) {

    ATOMIC_BLOCK_RESTORESTATE {
        smsg_instance.buffer    = smsg_buffer;
        smsg_instance.ptr       = smsg_ptr;
        smsg_instance.ptr->head = smsg_instance.buffer;
        smsg_instance.ptr->tail = smsg_instance.buffer;
        smsg_instance.in_ptr    = smsg_instance.ptr;
        smsg_instance.out_ptr   = smsg_instance.ptr;
        smsg_instance.state     = smsg_state_free;
    }
}

// Called with the lock taken.
static bool push_locked(uint8_t *buf, uint32_t size) {

    if (smsg_instance.in_ptr == END_PTR) {
        if (smsg_instance.ptr == smsg_instance.out_ptr) {
            return false;
        }
    } else {
        if ((smsg_instance.in_ptr + 1) == smsg_instance.out_ptr) {
            return false;
        }
    }

    if (FREE_SPACE < SMSG_PAYLOAD_LEN) {
        smsg_instance.buffer = smsg_buffer;
    }

    if (size > SMSG_PAYLOAD_LEN) {
        return false;
    }

    memcpy(smsg_instance.buffer, buf, size);
    smsg_instance.in_ptr->head = smsg_instance.buffer;
    smsg_instance.buffer += size;
    smsg_instance.in_ptr->tail = smsg_instance.buffer;
    if (smsg_instance.in_ptr == END_PTR) {
        smsg_instance.in_ptr = smsg_instance.ptr;
    } else {
        smsg_instance.in_ptr++;
    }

    return true;
}

bool smsg_push(uint8_t *buf, uint32_t size) {
    bool queued = false;

    ATOMIC_BLOCK_RESTORESTATE {
        queued = push_locked(buf, size);
    }
    return queued;
}

uint32_t smsg_peek(uint8_t *buf) {
    uint32_t size = 0;

    ATOMIC_BLOCK_RESTORESTATE {
        if (smsg_instance.out_ptr != smsg_instance.in_ptr) {
            size = smsg_instance.out_ptr->tail - smsg_instance.out_ptr->head;
            memcpy(buf, smsg_instance.out_ptr->head, size);
        }
    }
    return size;
}

void smsg_pop(void) {

    ATOMIC_BLOCK_RESTORESTATE {
        if (smsg_instance.out_ptr != smsg_instance.in_ptr) {
            if (smsg_instance.out_ptr == END_PTR) {
                smsg_instance.out_ptr = smsg_instance.ptr;
            } else {
                smsg_instance.out_ptr++;
            }
        }
    }
}

smsg_states_t smsg_get_state(void) {
    smsg_states_t state = smsg_state_free;

    ATOMIC_BLOCK_RESTORESTATE {
        state = smsg_instance.state;
    }
    return state;
}

void smsg_set_state(smsg_states_t state) {

    ATOMIC_BLOCK_RESTORESTATE {
        smsg_instance.state = state;
    }
}

bool smsg_is_busy(void) {
    bool busy = false;

    ATOMIC_BLOCK_RESTORESTATE {
        busy = smsg_instance.out_ptr != smsg_instance.in_ptr;
    }
    return busy;
}
