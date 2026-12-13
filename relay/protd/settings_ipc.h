/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PROTD_SETTINGS_IPC_H
#define PROTD_SETTINGS_IPC_H

#include <stdint.h>

#define PROTD_SETTINGS_SERVICE "protd-settings"
#define PROTD_SETTINGS_VERSION 1u
#define PROTD_SETTINGS_SET_TIMED_PHASE_PICKUP 1u

typedef struct {
    uint32_t version;
    uint32_t command;
    float value_a;
} protd_settings_request_t;

typedef struct {
    float applied_value_a;
} protd_settings_response_t;

#endif
