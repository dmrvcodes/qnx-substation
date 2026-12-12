/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Small helpers shared by protd and the simulators: addresses and the demo session key. */
#ifndef RELAY_UTIL_H
#define RELAY_UTIL_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Split "host" or "host:port" in place; the port stays `def_port` when there is none. Returns 0, or -1
 * for a malformed port. */
static inline int util_host_port(char *s, int *port, int def_port)
{
    *port = def_port;
    char *colon = strrchr(s, ':');
    if (colon == NULL) {
        return 0;
    }
    char *end = NULL;
    const long p = strtol(colon + 1, &end, 10);
    if (end == colon + 1 || *end != '\0' || p < 0 || p > 65535) {
        return -1;
    }
    *colon = '\0';
    *port = (int)p;
    return 0;
}

#define UTIL_KEY_LEN 16

/* Key for AES-128-GCM: 16 raw bytes or 32 hex digits in a file. Without a file the demo key of the
 * libiec61850 examples is used, which anybody can read: fine for the stand, not for a substation. */
static inline int util_load_key(const char *path, uint8_t key[UTIL_KEY_LEN])
{
    if (path == NULL) {
        memcpy(key, "0123456789ABCDEF", UTIL_KEY_LEN);
        return 1;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return -1;
    }
    char buf[64];
    const size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    if (n == UTIL_KEY_LEN) {
        memcpy(key, buf, UTIL_KEY_LEN);
        return 0;
    }
    size_t digits = n;
    while (digits > 0 && (buf[digits - 1] == '\n' || buf[digits - 1] == '\r')) {
        digits--;
    }
    if (digits != 2 * UTIL_KEY_LEN) {
        return -1;
    }
    for (int k = 0; k < UTIL_KEY_LEN; k++) {
        char pair[3] = { buf[2 * k], buf[2 * k + 1], '\0' };
        char *end = NULL;
        const long v = strtol(pair, &end, 16);
        if (*end != '\0') {
            return -1;
        }
        key[k] = (uint8_t)v;
    }
    return 0;
}

#endif /* RELAY_UTIL_H */
