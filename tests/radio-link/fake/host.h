// SPDX-License-Identifier: GPL-2.0-or-later
// The two calls of QMK's tmk_core/protocol/host.h that the tests use.
#pragma once

#include "host_driver.h"

void           host_set_driver(host_driver_t *driver);
host_driver_t *host_get_driver(void);
