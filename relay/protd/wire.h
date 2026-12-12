/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * What goes over the process bus between the measuring unit, the relay and the breaker. Shared by
 * protd and the simulators so that the two sides cannot disagree.
 *
 * Sampled values (R-SV, one sample per message, 80 samples per cycle, smpCnt wraps at the sample rate)
 * follow the 9-2LE current set: IA, IB, IC, IN as INT32 in milliamperes (primary), then one quality.
 *   data offset  0  IA   4  IB   8  IC   12  IN   16  quality (BITSTRING 4 bytes)
 *
 * Trip (R-GOOSE from the relay to the breaker), data set:
 *   [0] trip  [1] breaker failure  [2] close command  [3] auto-reclose lockout   (BOOLEAN)
 *   [4] cause bits (RELAY_CAUSE_*)  [5] number of trips since start               (UNSIGNED)
 *
 * Breaker position (R-GOOSE from the breaker to the relay), data set:
 *   [0] position (INTEGER): 1 = open, 2 = closed, as relay_breaker_t
 */
#ifndef PROTD_WIRE_H
#define PROTD_WIRE_H

#define WIRE_SV_APPID 0x4000
#define WIRE_TRIP_APPID 0x4001
#define WIRE_POS_APPID 0x4002

/* 4000 samples per second at 50 Hz (80 samples per cycle). */
#define WIRE_SV_RATE 4000
#define WIRE_SV_ID "protdMU01"
#define WIRE_SV_NCH 4
#define WIRE_SV_QUALITY_OFFSET 16
#define WIRE_SV_DATA_SIZE 20

#define WIRE_TRIP_GOCBREF "protdGenericIO/LLN0$GO$gcbTrip"
#define WIRE_TRIP_DATASET "protdGenericIO/LLN0$TripData"
#define WIRE_POS_GOCBREF "breakerGenericIO/LLN0$GO$gcbPos"
#define WIRE_POS_DATASET "breakerGenericIO/LLN0$PosData"

#define WIRE_TRIP_N 6

/* Default UDP ports. Both services use 102 in IEC 61850-90-5; the relay receives two streams on one
 * address here, so the breaker's position goes to its own port. */
#define WIRE_PORT_SV 102
#define WIRE_PORT_TRIP 102
#define WIRE_PORT_POS 103

/* GOOSE timing: retransmit after 2 ms, doubling up to the 1 s heartbeat; time allowed to live 3 s. */
#define WIRE_GOOSE_T1_MS 2
#define WIRE_GOOSE_T0_MS 1000
#define WIRE_GOOSE_TAL_MS 3000

#endif /* PROTD_WIRE_H */
