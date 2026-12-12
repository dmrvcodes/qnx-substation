/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * mu_sim: a measuring unit, a feeder and a breaker in one process, to drive protd in a closed loop.
 *
 *   - sends the feeder's three phase currents as R-SV, 80 samples per cycle (4000 samples/s at 50 Hz);
 *   - every --interval-ms it puts a short circuit on the line, for --fault-ms while the breaker is closed;
 *   - receives the relay's R-GOOSE; on a trip the breaker opens after --open-ms, on a close command it
 *     closes after --close-ms, and every change is reported back as R-GOOSE;
 *   - measures, on its own clock, the time from the first sample with the fault to the first trip message.
 *
 * It is a first version of the feeder simulator: one process, a plain sine wave, no DC offset.
 * Run protd with --no-ar for fast repeated faults, or give --interval-ms above the reclaim time.
 */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "goose_publisher.h"
#include "goose_receiver.h"
#include "goose_subscriber.h"
#include "hal_socket.h"
#include "linked_list.h"
#include "mms_value.h"
#include "r_session.h"
#include "r_session_internal.h" /* RSession_getSocket(): the one thing the public API lacks for a poll loop */
#include "sv_publisher.h"

#include "platform.h"
#include "relay/relay_config.h"
#include "util.h"
#include "wire.h"

#define MAX_FAULTS 2000000
#define MLOG_CAP 65536u /* result rows between two writes of the file: a ring the writer thread empties */

/* One result row. The measuring thread only fills it in memory; a second thread writes the file and the
 * progress line, because a write to a file inside the sample loop costs hundreds of microseconds (and,
 * now and then, milliseconds) that would land in the measured latency. */
typedef struct {
    uint64_t ns;  /* monotonic time of the first sample with the fault */
    float us;     /* latency in microseconds, negative: no trip message came */
    int32_t fault; /* fault number; for a late-sample row: the sample number */
    bool late;     /* a late-sample row: `us` is how late the sample was */
    float sect_us[3]; /* late rows: how long the previous round spent in the SV send, the relay's messages, the position send */
} mrec_t;

typedef struct {
    const char *bind;
    char relay_host[64];
    int relay_port;
    int pos_port;
    int trip_port; /* where this program listens for the relay's GOOSE */
    const char *key_file;
    const char *csv;
    int faults;
    int interval_ms;
    int fault_ms;
    int start_ms;
    int open_ms;
    int close_ms;
    int reclose_ms;
    double load_a;
    double fault_a;
    int duration_s;
    int priority;
    int cpu;
} args_t;

typedef struct {
    args_t a;
    uint32_t n; /* next sample number */
    uint64_t period_ns;

    SVPublisher sv;
    SVPublisher_ASDU asdu;
    RSession sv_sess;
    RSession pos_sess;
    GoosePublisher pos_pub;
    LinkedList pos_ds;
    MmsValue *pos_v;
    RSession trip_sess;
    GooseReceiver trip_rx;
    GooseSubscriber trip_sub;
    HandleSet handles;

    /* feeder and breaker */
    int pos;                 /* 1 open, 2 closed */
    int64_t open_at;         /* sample number at which the breaker opens, -1: not scheduled */
    int64_t close_at;
    int64_t opened_at;       /* sample number of the last opening */
    bool trip_seen;          /* the current trip state has been handled */
    int64_t fault_from;      /* first sample of the present fault, -1: none */
    int64_t fault_to;
    int64_t fault_start_n;   /* first sample of the fault whose trip is awaited */
    int next_fault;
    int cur_fault; /* number of the fault whose trip is awaited */
    int64_t next_fault_at;

    /* position GOOSE schedule */
    uint64_t rt_due;
    uint64_t rt_interval;

    /* measurement */
    uint64_t fault_sent_ns; /* time of the first sample of the present fault */
    bool awaiting_trip;
    double latency_us[MAX_FAULTS];
    int n_latency;
    int n_missed;
    uint64_t n_late;
    uint64_t n_sent;
    uint32_t trips_rx, closes_rx;
    FILE *csv;
    FILE *late_csv; /* <csv>.late: one row per sample that came more than a period late */

    mrec_t log[MLOG_CAP];
    _Atomic uint64_t log_head; /* rows written so far; row k lives in log[k % MLOG_CAP] */
    _Atomic uint64_t st_faults, st_trips, st_missed, st_late; /* for the progress line */
    _Atomic bool writer_stop;
} sim_t;

static volatile sig_atomic_t g_stop;

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

static void log_row(sim_t *s, int fault, uint64_t ns, double us)
{
    const uint64_t head = atomic_load_explicit(&s->log_head, memory_order_relaxed);
    mrec_t *r = &s->log[head % MLOG_CAP];
    r->fault = fault;
    r->late = false;
    r->ns = ns;
    r->us = (float)us;
    atomic_store_explicit(&s->log_head, head + 1, memory_order_release);
}

static void log_late(sim_t *s, uint32_t sample, uint64_t ns, double late_us, const uint64_t sect_ticks[3])
{
    const uint64_t head = atomic_load_explicit(&s->log_head, memory_order_relaxed);
    mrec_t *r = &s->log[head % MLOG_CAP];
    r->fault = (int32_t)sample;
    r->late = true;
    r->ns = ns;
    r->us = (float)late_us;
    for (int k = 0; k < 3; k++) {
        r->sect_us[k] = (float)((double)plat_ticks_to_ns(sect_ticks[k]) / 1000.0);
    }
    atomic_store_explicit(&s->log_head, head + 1, memory_order_release);
}

static void miss(sim_t *s)
{
    s->awaiting_trip = false;
    s->n_missed++;
    atomic_store_explicit(&s->st_missed, (uint64_t)s->n_missed, memory_order_relaxed);
    log_row(s, s->cur_fault, s->fault_sent_ns, -1.0);
}

/* The writer thread: the result file once every 200 ms, a progress line every 10 s. */
static void *writer_main(void *arg)
{
    sim_t *s = arg;
    uint64_t written = 0;
    unsigned rounds = 0;
    for (;;) {
        const bool last = atomic_load(&s->writer_stop);
        const uint64_t head = atomic_load_explicit(&s->log_head, memory_order_acquire);
        if (s->csv) {
            for (; written < head; written++) {
                const mrec_t *r = &s->log[written % MLOG_CAP];
                if (r->late) {
                    if (s->late_csv) {
                        fprintf(s->late_csv, "%d,%llu,%.0f,%.0f,%.0f,%.0f\n", r->fault, (unsigned long long)r->ns, (double)r->us,
                                (double)r->sect_us[0], (double)r->sect_us[1], (double)r->sect_us[2]);
                    }
                } else if (r->us < 0.0f) {
                    fprintf(s->csv, "%d,%llu,missed\n", r->fault, (unsigned long long)r->ns);
                } else {
                    fprintf(s->csv, "%d,%llu,%.1f\n", r->fault, (unsigned long long)r->ns, (double)r->us);
                }
            }
            fflush(s->csv);
        }
        if (s->late_csv) {
            fflush(s->late_csv);
        }
        if (last) {
            return NULL;
        }
        if (++rounds % 50 == 0) {
            fprintf(stderr, "mu_sim: %llu faults, %llu trips measured, %llu missed, %llu late samples\n",
                    (unsigned long long)atomic_load(&s->st_faults), (unsigned long long)atomic_load(&s->st_trips),
                    (unsigned long long)atomic_load(&s->st_missed), (unsigned long long)atomic_load(&s->st_late));
        }
        const struct timespec nap = { 0, 200000000L };
        nanosleep(&nap, NULL);
    }
}

static void publish_pos(sim_t *s, bool changed)
{
    MmsValue_setInt32(s->pos_v, s->pos);
    if (changed) {
        GoosePublisher_increaseStNum(s->pos_pub);
        s->rt_interval = (uint64_t)WIRE_GOOSE_T1_MS * 1000000u;
    } else {
        s->rt_interval = s->rt_interval * 2 < (uint64_t)WIRE_GOOSE_T0_MS * 1000000u
                             ? s->rt_interval * 2
                             : (uint64_t)WIRE_GOOSE_T0_MS * 1000000u;
    }
    GoosePublisher_publish(s->pos_pub, s->pos_ds);
    s->rt_due = plat_now_ns() + s->rt_interval;
}

static void trip_listener(GooseSubscriber subscriber, void *parameter)
{
    sim_t *s = parameter;
    if (!GooseSubscriber_isValid(subscriber)) {
        return;
    }
    const MmsValue *v = GooseSubscriber_getDataSetValues(subscriber);
    if (v == NULL || MmsValue_getArraySize(v) < WIRE_TRIP_N) {
        return;
    }
    const bool trip = MmsValue_getBoolean(MmsValue_getElement(v, 0));
    const bool close_cmd = MmsValue_getBoolean(MmsValue_getElement(v, 2));

    if (trip) {
        if (!s->trip_seen) {
            s->trip_seen = true;
            s->trips_rx++;
            if (s->awaiting_trip) {
                const uint64_t now = plat_now_ns();
                const double us = (double)(now - s->fault_sent_ns) / 1000.0;
                if (s->n_latency < MAX_FAULTS) {
                    s->latency_us[s->n_latency++] = us;
                }
                s->awaiting_trip = false;
                atomic_store_explicit(&s->st_trips, (uint64_t)s->n_latency, memory_order_relaxed);
                log_row(s, s->cur_fault, s->fault_sent_ns, us);
            }
        }
        if (s->pos == 2 && s->open_at < 0) {
            s->open_at = (int64_t)s->n + (int64_t)(s->a.open_ms * (int64_t)WIRE_SV_RATE / 1000);
        }
    } else {
        s->trip_seen = false;
    }
    if (close_cmd && s->pos == 1 && s->close_at < 0) {
        s->closes_rx++;
        s->close_at = (int64_t)s->n + (int64_t)(s->a.close_ms * (int64_t)WIRE_SV_RATE / 1000);
    }
}

static int setup(sim_t *s, const args_t *a)
{
    uint8_t key[UTIL_KEY_LEN];
    if (util_load_key(a->key_file, key) < 0) {
        fprintf(stderr, "mu_sim: cannot read the key from %s\n", a->key_file);
        return -1;
    }

    /* sampled values out */
    s->sv_sess = RSession_create();
    RSession_setRemoteAddress(s->sv_sess, a->relay_host, a->relay_port);
    RSession_setLocalAddress(s->sv_sess, a->bind, 0); /* 0: any free port; each socket needs its own */
    RSession_addKey(s->sv_sess, 1, key, UTIL_KEY_LEN, R_SESSION_SEC_ALGO_AES_128_GCM, R_SESSION_SIG_ALGO_NONE);
    RSession_setActiveKey(s->sv_sess, 1);
    s->sv = SVPublisher_createRemote(s->sv_sess, WIRE_SV_APPID);
    if (!s->sv) {
        return -1;
    }
    s->asdu = SVPublisher_addASDU(s->sv, WIRE_SV_ID, NULL, 1);
    for (int k = 0; k < WIRE_SV_NCH; k++) {
        SVPublisher_ASDU_addINT32(s->asdu);
    }
    SVPublisher_ASDU_addQuality(s->asdu);
    SVPublisher_ASDU_setSmpCntWrap(s->asdu, WIRE_SV_RATE);
    SVPublisher_setupComplete(s->sv);
    if (RSession_start(s->sv_sess) != R_SESSION_ERROR_OK) {
        fprintf(stderr, "mu_sim: cannot open the sampled-value socket on %s\n", a->bind);
        return -1;
    }

    /* breaker position out */
    s->pos_sess = RSession_create();
    RSession_setRemoteAddress(s->pos_sess, a->relay_host, a->pos_port);
    RSession_setLocalAddress(s->pos_sess, a->bind, 0); /* 0: any free port; each socket needs its own */
    RSession_addKey(s->pos_sess, 1, key, UTIL_KEY_LEN, R_SESSION_SEC_ALGO_AES_128_GCM, R_SESSION_SIG_ALGO_NONE);
    RSession_setActiveKey(s->pos_sess, 1);
    s->pos_pub = GoosePublisher_createRemote(s->pos_sess, WIRE_POS_APPID);
    if (!s->pos_pub) {
        return -1;
    }
    GoosePublisher_setGoCbRef(s->pos_pub, WIRE_POS_GOCBREF);
    GoosePublisher_setDataSetRef(s->pos_pub, WIRE_POS_DATASET);
    GoosePublisher_setConfRev(s->pos_pub, 1);
    GoosePublisher_setTimeAllowedToLive(s->pos_pub, WIRE_GOOSE_TAL_MS);
    s->pos_ds = LinkedList_create();
    s->pos_v = MmsValue_newIntegerFromInt32(2);
    LinkedList_add(s->pos_ds, s->pos_v);
    if (RSession_start(s->pos_sess) != R_SESSION_ERROR_OK) {
        fprintf(stderr, "mu_sim: cannot open the position socket on %s\n", a->bind);
        return -1;
    }

    /* trip in */
    s->trip_sess = RSession_create();
    RSession_setLocalAddress(s->trip_sess, a->bind, a->trip_port);
    RSession_addKey(s->trip_sess, 1, key, UTIL_KEY_LEN, R_SESSION_SEC_ALGO_AES_128_GCM, R_SESSION_SIG_ALGO_NONE);
    s->trip_rx = GooseReceiver_createRemote(s->trip_sess);
    s->trip_sub = GooseSubscriber_create(WIRE_TRIP_GOCBREF, NULL);
    if (!s->trip_rx || !s->trip_sub) {
        return -1;
    }
    GooseSubscriber_setAppId(s->trip_sub, WIRE_TRIP_APPID);
    GooseSubscriber_setListener(s->trip_sub, trip_listener, s);
    GooseReceiver_addSubscriber(s->trip_rx, s->trip_sub);
    if (!GooseReceiver_startThreadless(s->trip_rx)) {
        fprintf(stderr, "mu_sim: cannot listen for the trip on %s:%d\n", a->bind, a->trip_port);
        return -1;
    }
    s->handles = Handleset_new();
    Handleset_addSocket(s->handles, RSession_getSocket(s->trip_sess));

    s->pos = 2;
    s->open_at = s->close_at = s->opened_at = -1;
    s->fault_from = s->fault_to = -1;
    s->next_fault = 0;
    s->period_ns = 1000000000u / WIRE_SV_RATE;
    s->next_fault_at = (int64_t)a->start_ms * WIRE_SV_RATE / 1000;
    s->rt_interval = (uint64_t)WIRE_GOOSE_T1_MS * 1000000u / 2;
    publish_pos(s, true);
    return 0;
}

static void currents(const sim_t *s, double out[4])
{
    const bool fault = s->fault_from >= 0 && (int64_t)s->n >= s->fault_from && (int64_t)s->n < s->fault_to;
    const double rms = s->pos != 2 ? 0.0 : (fault ? s->a.fault_a : s->a.load_a);
    const double two_pi = 6.283185307179586;
    double sum = 0.0;
    for (int p = 0; p < 3; p++) {
        out[p] = rms * 1.4142135623730951 * sin(two_pi * (double)(s->n % RELAY_SPC) / (double)RELAY_SPC - p * two_pi / 3.0);
        sum += out[p];
    }
    out[3] = sum;
}

static int cmp_double(const void *x, const void *y)
{
    const double a = *(const double *)x, b = *(const double *)y;
    return (a > b) - (a < b);
}

static void summary(sim_t *s)
{
    printf("mu_sim summary (relay host measured from %s): %d faults injected, %d trips measured, %d missed, "
           "%llu samples sent, %llu late\n",
           plat_name(), s->next_fault, s->n_latency, s->n_missed, (unsigned long long)s->n_sent,
           (unsigned long long)s->n_late);
    if (s->n_latency == 0) {
        return;
    }
    qsort(s->latency_us, (size_t)s->n_latency, sizeof(double), cmp_double);
    const int n = s->n_latency;
    printf("  fault inception to first trip message (includes the 1 ms detection window), microseconds:\n");
    printf("  min %.0f  p50 %.0f  p99 %.0f  max %.0f\n", s->latency_us[0], s->latency_us[n / 2],
           s->latency_us[(int)((double)(n - 1) * 0.99)], s->latency_us[n - 1]);
}

/* The sample clock needs better than the timer tick of the system (1 ms on a stock QNX): sleep while the
 * time is far, and spin for the last stretch. The simulator takes one CPU for it. */
#define SPIN_NS 400000u

static void wait_until(uint64_t deadline)
{
    if (deadline > plat_now_ns() + SPIN_NS) {
        plat_sleep_until_ns(deadline - SPIN_NS);
    }
    while (plat_now_ns() < deadline) {
    }
}

static int run(sim_t *s)
{
    const uint64_t t0 = plat_now_ns() + 100000000u; /* start in 100 ms */
    const uint64_t end_ns = s->a.duration_s > 0 ? t0 + (uint64_t)s->a.duration_s * 1000000000u : UINT64_MAX;
    uint64_t deadline = t0;
    const int64_t fault_len = (int64_t)s->a.fault_ms * WIRE_SV_RATE / 1000;
    const int64_t interval = (int64_t)s->a.interval_ms * WIRE_SV_RATE / 1000;
    const int64_t miss_after = WIRE_SV_RATE / 5; /* a trip that has not come in 200 ms is missed */
    int64_t done_at = -1;
    uint64_t sect[3] = { 0, 0, 0 }; /* time spent in the three parts of the previous round, in ticks */

    char err[160] = "";
    if (plat_rt_setup(s->a.priority, s->a.cpu, err, sizeof err) != 0) {
        fprintf(stderr, "mu_sim: warning: %s (running without it)\n", err);
    }

    while (!g_stop) {
        wait_until(deadline);
        const uint64_t now = plat_now_ns();
        if (now > end_ns) {
            break;
        }
        if (now > deadline + s->period_ns) {
            s->n_late++;
            log_late(s, s->n, now, (double)(now - deadline) / 1000.0, sect);
            atomic_store_explicit(&s->st_late, s->n_late, memory_order_relaxed);
        }

        /* the schedule: faults, breaker */
        if (s->next_fault < s->a.faults && (int64_t)s->n >= s->next_fault_at && s->fault_from < 0 && s->pos == 2) {
            if (s->awaiting_trip) {
                miss(s); /* the previous fault got no trip and the breaker is still closed */
            }
            s->cur_fault = s->next_fault;
            s->fault_from = (int64_t)s->n;
            s->fault_start_n = s->fault_from;
            s->fault_to = s->fault_from + fault_len;
            s->fault_sent_ns = now;
            s->awaiting_trip = true;
        }
        if (s->fault_from >= 0 && (int64_t)s->n >= s->fault_to) {
            s->fault_from = -1;
            s->next_fault++;
            atomic_store_explicit(&s->st_faults, (uint64_t)s->next_fault, memory_order_relaxed);
            s->next_fault_at = (int64_t)s->n + interval;
        }
        if (s->awaiting_trip && (int64_t)s->n > s->fault_start_n + miss_after) {
            miss(s);
        }
        if (s->open_at >= 0 && (int64_t)s->n >= s->open_at) {
            s->pos = 1;
            s->open_at = -1;
            s->opened_at = (int64_t)s->n;
            publish_pos(s, true);
        }
        if (s->pos == 1 && s->a.reclose_ms > 0 && s->close_at < 0 && s->opened_at >= 0 &&
            (int64_t)s->n >= s->opened_at + (int64_t)s->a.reclose_ms * WIRE_SV_RATE / 1000 &&
            !(s->fault_from >= 0)) {
            s->close_at = (int64_t)s->n; /* the operator closes it by hand */
        }
        if (s->close_at >= 0 && (int64_t)s->n >= s->close_at) {
            s->pos = 2;
            s->close_at = -1;
            publish_pos(s, true);
        }

        if (s->next_fault >= s->a.faults && s->fault_from < 0 && !s->awaiting_trip) {
            if (done_at < 0) {
                done_at = (int64_t)s->n + WIRE_SV_RATE; /* one more second: the last position and trip messages */
            } else if ((int64_t)s->n >= done_at) {
                break;
            }
        }
        /* one sample */
        double i[4];
        currents(s, i);
        for (int k = 0; k < WIRE_SV_NCH; k++) {
            SVPublisher_ASDU_setINT32(s->asdu, 4 * k, (int32_t)lround(i[k] * 1000.0));
        }
        SVPublisher_ASDU_setQuality(s->asdu, WIRE_SV_QUALITY_OFFSET, 0);
        SVPublisher_ASDU_setSmpCnt(s->asdu, (uint16_t)(s->n % WIRE_SV_RATE));
        const uint64_t t_a = plat_ticks();
        SVPublisher_publish(s->sv);
        const uint64_t t_b = plat_ticks();
        s->n_sent++;
        s->n++;

        /* the relay's messages, the position heartbeat */
        if (Handleset_waitReady(s->handles, 0) > 0) {
            GooseReceiver_tick(s->trip_rx);
        }
        const uint64_t t_c = plat_ticks();
        if (plat_now_ns() >= s->rt_due) {
            publish_pos(s, false);
        }
        const uint64_t t_d = plat_ticks();
        sect[0] = t_b - t_a;
        sect[1] = t_c - t_b;
        sect[2] = t_d - t_c;
        deadline += s->period_ns;
    }
    return 0;
}

static void usage(const char *argv0)
{
    fprintf(stderr,
            "usage: %s --bind ADDR --relay HOST[:PORT] [options]\n"
            "  --bind ADDR         local address (source of SV and position, listens for the trip)\n"
            "  --relay HOST:PORT   protd; SV go to this port (default %d), the position to --pos-port\n"
            "  --pos-port N        relay port for the breaker position (default %d)\n"
            "  --trip-port N       local port for the relay's trip GOOSE (default %d)\n"
            "  --faults N          short circuits to inject (default 10)\n"
            "  --interval-ms N     time between faults (default 2000)\n"
            "  --fault-ms N        duration of a fault while the breaker is closed (default 300)\n"
            "  --start-ms N        quiet time before the first fault (default 1500)\n"
            "  --load-a A / --fault-a A   RMS current of the load and of the fault (default 200, 6000)\n"
            "  --open-ms N / --close-ms N  breaker operating times (default 40, 60)\n"
            "  --reclose-ms N      the operator closes by hand this long after an opening; 0: only the relay may close (default 800)\n"
            "  --priority N        SCHED_FIFO priority of the sample loop, 0: leave the scheduler alone (default 50)\n"
            "  --cpu N             run the sample loop on this CPU only (default: any); it spins, so give it one\n"
            "  --duration S        stop after S seconds\n"
            "  --key-file FILE     AES-128 key as for protd\n"
            "  --csv FILE          one row per fault: number, time, latency in microseconds (or \"missed\")\n",
            argv0, WIRE_PORT_SV, WIRE_PORT_POS, WIRE_PORT_TRIP);
}

static int parse_args(int argc, char **argv, args_t *a)
{
    memset(a, 0, sizeof *a);
    a->pos_port = WIRE_PORT_POS;
    a->trip_port = WIRE_PORT_TRIP;
    a->faults = 10;
    a->interval_ms = 2000;
    a->fault_ms = 300;
    a->start_ms = 1500;
    a->open_ms = 40;
    a->close_ms = 60;
    a->reclose_ms = 800;
    a->priority = 50;
    a->cpu = -1;
    a->load_a = 200.0;
    a->fault_a = 6000.0;
    bool have_relay = false;
    for (int k = 1; k < argc; k++) {
        const char *o = argv[k];
        if (k + 1 >= argc) {
            return -1;
        }
        const char *v = argv[k + 1];
        if (strcmp(o, "--bind") == 0) {
            a->bind = v;
        } else if (strcmp(o, "--relay") == 0) {
            snprintf(a->relay_host, sizeof a->relay_host, "%s", v);
            if (util_host_port(a->relay_host, &a->relay_port, WIRE_PORT_SV) != 0) {
                return -1;
            }
            have_relay = true;
        } else if (strcmp(o, "--pos-port") == 0) {
            a->pos_port = atoi(v);
        } else if (strcmp(o, "--trip-port") == 0) {
            a->trip_port = atoi(v);
        } else if (strcmp(o, "--faults") == 0) {
            a->faults = atoi(v);
        } else if (strcmp(o, "--interval-ms") == 0) {
            a->interval_ms = atoi(v);
        } else if (strcmp(o, "--fault-ms") == 0) {
            a->fault_ms = atoi(v);
        } else if (strcmp(o, "--start-ms") == 0) {
            a->start_ms = atoi(v);
        } else if (strcmp(o, "--load-a") == 0) {
            a->load_a = atof(v);
        } else if (strcmp(o, "--fault-a") == 0) {
            a->fault_a = atof(v);
        } else if (strcmp(o, "--open-ms") == 0) {
            a->open_ms = atoi(v);
        } else if (strcmp(o, "--close-ms") == 0) {
            a->close_ms = atoi(v);
        } else if (strcmp(o, "--reclose-ms") == 0) {
            a->reclose_ms = atoi(v);
        } else if (strcmp(o, "--priority") == 0) {
            a->priority = atoi(v);
        } else if (strcmp(o, "--cpu") == 0) {
            a->cpu = atoi(v);
        } else if (strcmp(o, "--duration") == 0) {
            a->duration_s = atoi(v);
        } else if (strcmp(o, "--key-file") == 0) {
            a->key_file = v;
        } else if (strcmp(o, "--csv") == 0) {
            a->csv = v;
        } else {
            return -1;
        }
        k++;
    }
    return a->bind != NULL && have_relay && a->faults <= MAX_FAULTS ? 0 : -1;
}

int main(int argc, char **argv)
{
    static sim_t s;
    if (parse_args(argc, argv, &s.a) != 0) {
        usage(argv[0]);
        return 2;
    }
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    if (setup(&s, &s.a) != 0) {
        return 1;
    }
    if (s.a.csv) {
        s.csv = fopen(s.a.csv, "w");
        if (s.csv) {
            fputs("fault,inception_monotonic_ns,latency_us\n", s.csv);
        }
        char late_path[300];
        snprintf(late_path, sizeof late_path, "%s.late", s.a.csv);
        s.late_csv = fopen(late_path, "w");
        if (s.late_csv) {
            fputs("sample,monotonic_ns,late_us,prev_sv_send_us,prev_relay_msgs_us,prev_pos_send_us\n", s.late_csv);
        }
    }
    fprintf(stderr, "mu_sim: %s, %d faults of %.0f A every %d ms, SV to %s:%d\n", plat_name(), s.a.faults, s.a.fault_a,
            s.a.interval_ms, s.a.relay_host, s.a.relay_port);
    /* started before the sample loop takes its real-time priority and CPU, so that it does not inherit them */
    pthread_t writer;
    const bool have_writer = pthread_create(&writer, NULL, writer_main, &s) == 0;
    run(&s);
    atomic_store(&s.writer_stop, true);
    if (have_writer) {
        pthread_join(writer, NULL);
    }
    if (s.csv) {
        fclose(s.csv);
    }
    if (s.late_csv) {
        fclose(s.late_csv);
    }
    summary(&s);
    return 0;
}
