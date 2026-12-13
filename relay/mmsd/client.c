/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "iec61850_client.h"
#include "static_model.h"

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "usage: %s HOST PORT PICKUP_A\n", argv[0]);
        return 2;
    }
    char *end = NULL;
    const long port = strtol(argv[2], &end, 10);
    if (*argv[2] == '\0' || *end != '\0' || port < 1 || port > 65535) {
        fprintf(stderr, "mmsd_client: invalid TCP port\n");
        return 2;
    }
    end = NULL;
    const float pickup_a = strtof(argv[3], &end);
    if (*argv[3] == '\0' || *end != '\0' || !isfinite(pickup_a)) {
        fprintf(stderr, "mmsd_client: pickup must be a finite number\n");
        return 2;
    }

    IedConnection connection = IedConnection_create();
    IedClientError error = IED_ERROR_OK;
    IedConnection_connect(connection, &error, argv[1], (int)port);
    if (error != IED_ERROR_OK) {
        fprintf(stderr, "mmsd_client: MMS connect failed (error %d)\n", error);
        IedConnection_destroy(connection);
        return 1;
    }
    IedConnection_writeFloatValue(connection, &error, RELAY_MODEL_TIMED_PICKUP_REF,
                                  IEC61850_FC_SP, pickup_a);
    IedConnection_close(connection);
    IedConnection_destroy(connection);
    if (error != IED_ERROR_OK) {
        fprintf(stderr, "mmsd_client: MMS write rejected (error %d)\n", error);
        return 1;
    }
    printf("MMS write accepted: %s = %.1f A\n", RELAY_MODEL_TIMED_PICKUP_REF, pickup_a);
    return 0;
}
