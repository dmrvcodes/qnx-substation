// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * udpflood: UDP datagrams as fast as the sender can push them, to load the receiving network stack.
 *
 *   udpflood --target 10.61.1.65 [--port 9] [--threads 2] [--size 1400] [--seconds 60]
 *
 * One socket per thread. Nobody has to listen: the packets still travel the whole receive path of the
 * target (interrupt, driver, IP, UDP lookup) and are dropped at the end. Used on the station-bus address
 * of a relay while the protection runs on the process bus.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    struct sockaddr_in to;
    size_t size;
    time_t end;
    uint64_t sent;
    uint64_t errors;
} flood_t;

static void *run(void *arg)
{
    flood_t *f = arg;
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        perror("socket");
        return NULL;
    }
    char *payload = calloc(1, f->size);
    memset(payload, 0x5a, f->size);
    uint64_t n = 0;
    while (1) {
        if (sendto(fd, payload, f->size, 0, (struct sockaddr *)&f->to, sizeof f->to) < 0) {
            f->errors++;
        } else {
            f->sent++;
        }
        if ((++n & 0x3ff) == 0 && time(NULL) >= f->end) {
            break;
        }
    }
    free(payload);
    close(fd);
    return NULL;
}

int main(int argc, char **argv)
{
    const char *target = NULL;
    int port = 9;
    int threads = 2;
    int seconds = 60;
    size_t size = 1400;
    for (int k = 1; k + 1 < argc; k += 2) {
        if (strcmp(argv[k], "--target") == 0) {
            target = argv[k + 1];
        } else if (strcmp(argv[k], "--port") == 0) {
            port = atoi(argv[k + 1]);
        } else if (strcmp(argv[k], "--threads") == 0) {
            threads = atoi(argv[k + 1]);
        } else if (strcmp(argv[k], "--seconds") == 0) {
            seconds = atoi(argv[k + 1]);
        } else if (strcmp(argv[k], "--size") == 0) {
            size = (size_t)atoi(argv[k + 1]);
        } else {
            target = NULL;
            break;
        }
    }
    if (target == NULL || threads < 1 || threads > 64 || size < 1 || size > 60000) {
        fprintf(stderr, "usage: %s --target IP [--port 9] [--threads 2] [--size 1400] [--seconds 60]\n", argv[0]);
        return 2;
    }
    flood_t fl[64];
    pthread_t th[64];
    const time_t end = time(NULL) + seconds;
    for (int i = 0; i < threads; i++) {
        memset(&fl[i], 0, sizeof fl[i]);
        fl[i].to.sin_family = AF_INET;
        fl[i].to.sin_port = htons((uint16_t)port);
        if (inet_pton(AF_INET, target, &fl[i].to.sin_addr) != 1) {
            fprintf(stderr, "udpflood: %s is not an IPv4 address\n", target);
            return 2;
        }
        fl[i].size = size;
        fl[i].end = end;
        pthread_create(&th[i], NULL, run, &fl[i]);
    }
    uint64_t sent = 0;
    uint64_t errors = 0;
    for (int i = 0; i < threads; i++) {
        pthread_join(th[i], NULL);
        sent += fl[i].sent;
        errors += fl[i].errors;
    }
    fprintf(stderr, "udpflood: %llu datagrams of %zu bytes in %d s (%.0f per second, %.2f Gbit/s), %llu send errors\n",
            (unsigned long long)sent, size, seconds, (double)sent / seconds, (double)sent * (double)size * 8.0 / seconds / 1e9,
            (unsigned long long)errors);
    return 0;
}
