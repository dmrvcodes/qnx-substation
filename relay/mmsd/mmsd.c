/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>

#include "iec61850_server.h"
#include "static_model.h"
#include "../protd/settings_ipc.h"

#define PICKUP_MIN_A 480.0f
#define PICKUP_MAX_A 4000.0f

static volatile sig_atomic_t running = 1;

static void stop_server(int signal_number)
{
    (void)signal_number;
    running = 0;
}

static MmsDataAccessError write_pickup(DataAttribute *attribute, MmsValue *value,
                                       ClientConnection connection, void *parameter)
{
    (void)connection;
    (void)parameter;
    if (attribute != RELAY_MODEL_TIMED_PICKUP || MmsValue_getType(value) != MMS_FLOAT) {
        return DATA_ACCESS_ERROR_OBJECT_ACCESS_DENIED;
    }

    const float requested = MmsValue_toFloat(value);
    if (!isfinite(requested) || requested < PICKUP_MIN_A || requested > PICKUP_MAX_A) {
        return DATA_ACCESS_ERROR_OBJECT_VALUE_INVALID;
    }

    const int coid = name_open(PROTD_SETTINGS_SERVICE, 0);
    if (coid == -1) {
        fprintf(stderr, "mmsd: cannot connect to relay settings IPC: %s\n", strerror(errno));
        return DATA_ACCESS_ERROR_TEMPORARILY_UNAVAILABLE;
    }

    const protd_settings_request_t request = {
        .version = PROTD_SETTINGS_VERSION,
        .command = PROTD_SETTINGS_SET_TIMED_PHASE_PICKUP,
        .value_a = requested
    };
    protd_settings_response_t response;
    const int rc = MsgSend(coid, &request, sizeof request, &response, sizeof response);
    const int saved_errno = errno;
    name_close(coid);
    if (rc == -1) {
        fprintf(stderr, "mmsd: relay rejected pickup write: %s\n", strerror(saved_errno));
        return saved_errno == EBUSY ? DATA_ACCESS_ERROR_TEMPORARILY_UNAVAILABLE
                                    : DATA_ACCESS_ERROR_OBJECT_VALUE_INVALID;
    }
    if (fabsf(response.applied_value_a - requested) > 0.01f) {
        fprintf(stderr, "mmsd: relay acknowledged an unexpected pickup value\n");
        return DATA_ACCESS_ERROR_TEMPORARILY_UNAVAILABLE;
    }

    fprintf(stderr, "mmsd: relay applied timed phase pickup %.1f A via MsgSend\n", requested);
    return DATA_ACCESS_ERROR_SUCCESS;
}

int main(int argc, char **argv)
{
    int port = 8102;
    if (argc == 2 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        printf("usage: %s [port]\nServes one protected IEC 61850 setting and forwards writes to protd over QNX MsgSend.\n",
               argv[0]);
        return 0;
    }
    if (argc > 2 || (argc == 2 && ((port = atoi(argv[1])) < 1024 || port > 65535))) {
        fprintf(stderr, "usage: %s [port >= 1024]\n", argv[0]);
        return 2;
    }

    struct sigaction action;
    memset(&action, 0, sizeof action);
    action.sa_handler = stop_server;
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);

    IedServer server = IedServer_create(&iedModel);
    if (server == NULL) {
        fprintf(stderr, "mmsd: cannot create the IEC 61850 server\n");
        return 1;
    }
    IedServer_setServerIdentity(server, "QNX Substation", "MMS setting service", "1.0");
    IedServer_setWriteAccessPolicy(server, IEC61850_FC_SP, ACCESS_POLICY_DENY);
    IedServer_handleWriteAccess(server, RELAY_MODEL_TIMED_PICKUP, write_pickup, NULL);
    IedServer_start(server, port);
    if (!IedServer_isRunning(server)) {
        fprintf(stderr, "mmsd: cannot listen on TCP port %d\n", port);
        IedServer_destroy(server);
        return 1;
    }
    fprintf(stderr, "mmsd: listening on station bus TCP %d; writable object %s (%.0f..%.0f A)\n",
            port, RELAY_MODEL_TIMED_PICKUP_REF, PICKUP_MIN_A, PICKUP_MAX_A);

    while (running) {
        const struct timespec wait = { .tv_sec = 0, .tv_nsec = 100000000 };
        nanosleep(&wait, NULL);
    }

    IedServer_stop(server);
    IedServer_destroy(server);
    return 0;
}
