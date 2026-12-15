/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * protd: the protection process. Sampled values come in as R-SV, go through the protection core one
 * sample at a time, and a trip, breaker-failure or close command goes out as R-GOOSE. The breaker's
 * position comes back as R-GOOSE.
 *
 * One real-time thread does everything on the sample path (receive, decrypt, protect, send), so that
 * the time from a packet arriving to the trip leaving is one thread running to completion: no queue,
 * no lock, no allocation. The main thread only reports (statistics and the event log) and never
 * touches the protection state.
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
#include "sv_subscriber.h"

#include "platform.h"
#include "relay/relay_core.h"
#include "util.h"
#include "wire.h"
#ifdef __QNXNTO__
#include <sys/dispatch.h>
#include <sys/neutrino.h>

#include "settings_ipc.h"
#endif

#define LOG_CAP 65536u    /* event records between two reports: a ring, the reporting thread empties it every second */
#define HIST_US 16384u    /* latency histogram: 1 us buckets, the last one counts everything above */
#define STALL_NS 1000000u /* a gap of this size between two samples is logged (the sample period is 250 us) */
#define SLOW_NS 200000u   /* so is a sample that takes this long from pick-up to done */

/* Event bits that protd adds to the relay core's RELAY_EV_* bits in the log. */
#define PROTD_EV_STALL (1u << 16) /* long wait for this sample: the thread or the network stack was away */
#define PROTD_EV_SLOW  (1u << 17) /* this sample took long from pick-up to done */
#define PROTD_EV_CONCEALED (1u << 18) /* this sample was made up from its neighbours (lost on the wire) */

typedef struct {
    uint64_t sample_index;
    uint64_t rx_ticks;
    uint64_t step_ticks;
    uint64_t publish_start_ticks;
    uint64_t publish_done_ticks;
    uint64_t sent_ticks;
    uint64_t gap_ticks; /* time since the previous sample was picked up */
    uint32_t events;
    uint32_t cause;
    uint16_t smp_cnt;
} event_rec_t;

typedef struct {
    relay_config_t cfg;
    relay_core_t core;
#ifdef __QNXNTO__
    _Atomic unsigned settings_state; /* 0 idle, 1 request pending, 2 applied */
    float settings_request;
    float settings_applied;
    int settings_result;
#endif
    uint32_t wrap; /* samples per second: smpCnt wraps here */

    RSession sv_sess;
    SVReceiver sv_rx;
    SVSubscriber sv_sub;
    RSession pos_sess;
    GooseReceiver pos_rx;
    GooseSubscriber pos_sub;
    RSession trip_sess;
    GoosePublisher trip_pub;
    LinkedList trip_ds;
    MmsValue *trip_v[WIRE_TRIP_N];
    HandleSet handles;

    /* sample path state, owned by the real-time thread */
    bool have_cnt;
    uint16_t next_cnt;
    uint64_t prev_rx_ticks;
    bool have_last;
    double last_i[WIRE_SV_NCH];
    uint32_t conceal_max; /* a gap of up to this many samples is filled in by interpolation; 0: block instead */
    _Atomic uint64_t n_concealed;
    relay_breaker_t breaker;
    bool pub_trip, pub_bf, pub_close, pub_lock;
    uint32_t pub_cause;
    uint32_t trip_count;
    bool rt_active;
    uint64_t rt_due;
    uint64_t rt_interval;
    uint64_t t1_ticks, t0_ticks;
    uint64_t rx_ticks; /* taken when the packet was picked up, before decryption */
    uint64_t publish_start_ticks; /* last synchronous GoosePublisher_publish() call */
    uint64_t publish_done_ticks;
    uint32_t us_mul;   /* ticks -> microseconds, 32.32 fixed point */

    int priority;
    int cpu;

    /* read by the reporting thread */
    _Atomic uint64_t n_samples, n_gaps, n_missing, n_late, n_bad, n_positions, n_retransmits;
    _Atomic uint64_t hist[HIST_US + 1];
    event_rec_t log[LOG_CAP];
    _Atomic uint64_t log_head; /* records written so far; record k lives in log[k % LOG_CAP] */
    _Atomic uint64_t n_log_lost;
} protd_t;

static volatile sig_atomic_t g_stop;

#ifdef __QNXNTO__
static void apply_pending_settings(protd_t *p);
#endif

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

static uint64_t ticks_to_us_fast(const protd_t *p, uint64_t dt)
{
    if (dt >= (1ull << 31)) {
        return HIST_US;
    }
    const uint64_t us = (dt * p->us_mul) >> 32;
    return us < HIST_US ? us : HIST_US;
}

/* ---------------------------------------------------------------------------------------------
 * Output: trip GOOSE
 * ------------------------------------------------------------------------------------------- */

static void publish_state(protd_t *p, uint64_t now)
{
    p->publish_start_ticks = plat_ticks();
    GoosePublisher_publish(p->trip_pub, p->trip_ds);
    p->publish_done_ticks = plat_ticks();
    p->rt_active = true;
    p->rt_interval = p->rt_interval * 2 < p->t0_ticks ? p->rt_interval * 2 : p->t0_ticks;
    p->rt_due = now + p->rt_interval;
}

/* Returns true when the outputs changed and a message with a new state number was sent. */
static bool send_if_changed(protd_t *p, const relay_outputs_t *out, uint64_t *sent_ticks)
{
    if (out->trip == p->pub_trip && out->bf_trip == p->pub_bf && out->close_cmd == p->pub_close &&
        out->ar_lockout == p->pub_lock && (!out->trip || out->cause == p->pub_cause)) {
        return false;
    }
    if (out->trip && !p->pub_trip) {
        p->trip_count++;
    }
    p->pub_trip = out->trip;
    p->pub_bf = out->bf_trip;
    p->pub_close = out->close_cmd;
    p->pub_lock = out->ar_lockout;
    p->pub_cause = out->trip ? out->cause : 0u;

    MmsValue_setBoolean(p->trip_v[0], p->pub_trip);
    MmsValue_setBoolean(p->trip_v[1], p->pub_bf);
    MmsValue_setBoolean(p->trip_v[2], p->pub_close);
    MmsValue_setBoolean(p->trip_v[3], p->pub_lock);
    MmsValue_setUint32(p->trip_v[4], p->pub_cause);
    MmsValue_setUint32(p->trip_v[5], p->trip_count);

    GoosePublisher_increaseStNum(p->trip_pub);
    p->rt_interval = p->t1_ticks / 2; /* publish_state() doubles it to T1 */
    const uint64_t now = plat_ticks();
    publish_state(p, now);
    *sent_ticks = plat_ticks();
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Input: sampled values and breaker position
 * ------------------------------------------------------------------------------------------- */

/* Steps the protection with one sample (real or made up), sends what changed, and records the timing. */
static void step_and_send(protd_t *p, const relay_sample_t *s, uint16_t cnt, uint32_t extra_events, uint64_t gap_ticks,
                          bool real)
{
#ifdef __QNXNTO__
    apply_pending_settings(p);
#endif
    relay_outputs_t out;
    relay_core_step(&p->core, s, &out);
    const uint64_t step_ticks = plat_ticks();

    uint64_t sent_ticks = 0;
    const bool sent = send_if_changed(p, &out, &sent_ticks);

    const uint64_t done = sent ? sent_ticks : step_ticks;
    uint32_t events = out.events | extra_events;
    if (real) {
        atomic_fetch_add_explicit(&p->hist[ticks_to_us_fast(p, done - p->rx_ticks)], 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&p->n_samples, 1, memory_order_relaxed);
        if (plat_ticks_to_ns(done - p->rx_ticks) > SLOW_NS) {
            events |= PROTD_EV_SLOW;
        }
    }

    if (events != 0u || sent) {
        const uint64_t head = atomic_load_explicit(&p->log_head, memory_order_relaxed);
        event_rec_t *r = &p->log[head % LOG_CAP];
        r->sample_index = out.sample_index;
        r->rx_ticks = p->rx_ticks;
        r->step_ticks = step_ticks;
        r->publish_start_ticks = sent ? p->publish_start_ticks : 0u;
        r->publish_done_ticks = sent ? p->publish_done_ticks : 0u;
        r->sent_ticks = sent ? sent_ticks : 0u;
        r->gap_ticks = gap_ticks;
        r->events = events;
        r->cause = out.cause;
        r->smp_cnt = cnt;
        atomic_store_explicit(&p->log_head, head + 1, memory_order_release);
    }
}

static void sv_listener(SVSubscriber subscriber, void *parameter, SVSubscriber_ASDU asdu)
{
    (void)subscriber;
    protd_t *p = parameter;

    if (SVSubscriber_ASDU_getDataSize(asdu) < WIRE_SV_DATA_SIZE) {
        atomic_fetch_add_explicit(&p->n_bad, 1, memory_order_relaxed);
        return;
    }

    const uint16_t cnt = SVSubscriber_ASDU_getSmpCnt(asdu);
    uint32_t missing = 0;
    if (p->have_cnt) {
        const uint32_t delta = (cnt + p->wrap - p->next_cnt) % p->wrap;
        if (delta > p->wrap / 2) {
            /* a sample from the past (duplicate or reordered): its time has gone, do not step */
            atomic_fetch_add_explicit(&p->n_late, 1, memory_order_relaxed);
            return;
        }
        missing = delta;
    }
    p->have_cnt = true;
    p->next_cnt = (uint16_t)((cnt + 1u) % p->wrap);

    relay_sample_t s;
    for (int k = 0; k < WIRE_SV_NCH; k++) {
        s.i[k] = (double)SVSubscriber_ASDU_getINT32(asdu, 4 * k) * 1e-3;
    }
    Quality q = SVSubscriber_ASDU_getQuality(asdu, WIRE_SV_QUALITY_OFFSET);
    s.quality_good = Quality_getValidity(&q) == QUALITY_VALIDITY_GOOD && (q & (QUALITY_TEST | QUALITY_OPERATOR_BLOCKED)) == 0;
    s.breaker = p->breaker;

    uint32_t extra_events = 0;
    const uint64_t gap_ticks = p->prev_rx_ticks != 0u ? p->rx_ticks - p->prev_rx_ticks : 0u;
    p->prev_rx_ticks = p->rx_ticks;
    if (plat_ticks_to_ns(gap_ticks) > STALL_NS) {
        extra_events |= PROTD_EV_STALL;
    }

    if (missing > 0) {
        atomic_fetch_add_explicit(&p->n_gaps, 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&p->n_missing, missing, memory_order_relaxed);
        if (missing <= p->conceal_max && p->have_last && s.quality_good) {
            /* A few lost samples: fill them in on the straight line between the neighbours and carry on.
             * Blocking for a whole cycle on every lost packet would also hold back a trip that is due now. */
            for (uint32_t m = 1; m <= missing; m++) {
                relay_sample_t c = s;
                for (int k = 0; k < WIRE_SV_NCH; k++) {
                    c.i[k] = p->last_i[k] + (s.i[k] - p->last_i[k]) * (double)m / (double)(missing + 1u);
                }
                const uint16_t ccnt = (uint16_t)((cnt + p->wrap - (missing + 1u - m)) % p->wrap);
                step_and_send(p, &c, ccnt, extra_events | PROTD_EV_CONCEALED, 0u, false);
                extra_events = 0;
            }
            atomic_fetch_add_explicit(&p->n_concealed, missing, memory_order_relaxed);
        } else {
            relay_core_gap(&p->core, missing);
        }
    }
    for (int k = 0; k < WIRE_SV_NCH; k++) {
        p->last_i[k] = s.i[k];
    }
    p->have_last = true;

    step_and_send(p, &s, cnt, extra_events, gap_ticks, true);
}

static void pos_listener(GooseSubscriber subscriber, void *parameter)
{
    protd_t *p = parameter;
    if (!GooseSubscriber_isValid(subscriber)) {
        return;
    }
    const MmsValue *values = GooseSubscriber_getDataSetValues(subscriber);
    if (values == NULL || MmsValue_getArraySize(values) < 1) {
        return;
    }
    const int32_t pos = MmsValue_toInt32(MmsValue_getElement(values, 0));
    p->breaker = pos == RELAY_BREAKER_OPEN ? RELAY_BREAKER_OPEN
               : pos == RELAY_BREAKER_CLOSED ? RELAY_BREAKER_CLOSED
                                             : RELAY_BREAKER_UNKNOWN;
    atomic_fetch_add_explicit(&p->n_positions, 1, memory_order_relaxed);
}

#ifdef __QNXNTO__
/* The MMS process is outside the trip process. Settings are validated here and handed to the
 * sample thread, which applies them between samples. */
static void *settings_main(void *arg)
{
    protd_t *p = arg;
    while (!g_stop) {
        name_attach_t *attach = name_attach(NULL, PROTD_SETTINGS_SERVICE, 0);
        if (attach == NULL) {
            if (!g_stop) fprintf(stderr, "protd: cannot register %s: %s\n",
                                 PROTD_SETTINGS_SERVICE, strerror(errno));
        } else {
            fprintf(stderr, "protd: settings IPC registered as %s\n", PROTD_SETTINGS_SERVICE);

            while (!g_stop) {
                protd_settings_request_t request;
                const int rcvid = MsgReceive(attach->chid, &request, sizeof request, NULL);
                if (rcvid == -1) {
                    if (errno == EINTR) continue;
                    if (!g_stop) fprintf(stderr, "protd: settings MsgReceive failed: %s\n",
                                         strerror(errno));
                    break;
                }
                if (rcvid == 0) continue;
                if (request.version != PROTD_SETTINGS_VERSION ||
                    request.command != PROTD_SETTINGS_SET_TIMED_PHASE_PICKUP ||
                    !isfinite(request.value_a) || request.value_a < 480.0f || request.value_a > 4000.0f) {
                    MsgError(rcvid, EINVAL);
                    continue;
                }
                if (atomic_load_explicit(&p->settings_state, memory_order_acquire) != 0u) {
                    MsgError(rcvid, EBUSY);
                    continue;
                }

                p->settings_request = request.value_a;
                atomic_store_explicit(&p->settings_state, 1u, memory_order_release);
                while (!g_stop && atomic_load_explicit(&p->settings_state, memory_order_acquire) == 1u) {
                    const struct timespec wait = { .tv_sec = 0, .tv_nsec = 1000000 };
                    nanosleep(&wait, NULL);
                }
                if (g_stop) {
                    MsgError(rcvid, ECANCELED);
                    break;
                }

                const protd_settings_response_t response = { .applied_value_a = p->settings_applied };
                const int status = p->settings_result;
                atomic_store_explicit(&p->settings_state, 0u, memory_order_release);
                if (status != 0) MsgError(rcvid, status);
                else MsgReply(rcvid, 0, &response, sizeof response);
            }

            name_detach(attach, 0);
        }
        if (!g_stop) {
            const struct timespec retry_wait = { .tv_sec = 0, .tv_nsec = 100000000 };
            nanosleep(&retry_wait, NULL);
        }
    }
    return NULL;
}

static void apply_pending_settings(protd_t *p)
{
    if (atomic_load_explicit(&p->settings_state, memory_order_acquire) != 1u) return;

    /* Only this setting can be changed over IPC; sample timing and derived state stay intact. */
    const float value = p->settings_request;
    if (!isfinite(value) || value < 480.0f || value > 4000.0f) {
        p->settings_result = EINVAL;
    } else {
        p->core.cfg.timed_phase.pickup_a = (double)value;
        p->settings_applied = value;
        p->settings_result = 0;
    }
    atomic_store_explicit(&p->settings_state, 2u, memory_order_release);
}
#endif

/* ---------------------------------------------------------------------------------------------
 * The real-time thread
 * ------------------------------------------------------------------------------------------- */

static void *rt_main(void *arg)
{
    protd_t *p = arg;

    char err[160] = "";
    if (plat_rt_setup(p->priority, p->cpu, err, sizeof err) != 0) {
        fprintf(stderr, "protd: warning: %s (running without it)\n", err);
    }

    while (!g_stop) {
        unsigned timeout_ms = 100;
        if (p->rt_active) {
            const uint64_t now = plat_ticks();
            if (now >= p->rt_due) {
                publish_state(p, now);
                atomic_fetch_add_explicit(&p->n_retransmits, 1, memory_order_relaxed);
                continue;
            }
            const uint64_t wait_ms = plat_ticks_to_ns(p->rt_due - now) / 1000000u + 1u;
            if (wait_ms < timeout_ms) {
                timeout_ms = (unsigned)wait_ms;
            }
        }

        if (Handleset_waitReady(p->handles, timeout_ms) <= 0) {
            continue;
        }
        p->rx_ticks = plat_ticks();
        SVReceiver_tick(p->sv_rx);
        GooseReceiver_tick(p->pos_rx);
    }
    return NULL;
}

/* ---------------------------------------------------------------------------------------------
 * Set-up
 * ------------------------------------------------------------------------------------------- */

typedef struct {
    const char *bind;
    int sv_port;
    int pos_port;
    char trip_host[64];
    int trip_port;
    const char *key_file;
    const char *csv;
    const char *hist;
    int duration_s;
    bool no_ar;
    bool csv_trips_only;
} args_t;

static int setup(protd_t *p, const args_t *a)
{
    uint8_t key[UTIL_KEY_LEN];
    const int kr = util_load_key(a->key_file, key);
    if (kr < 0) {
        fprintf(stderr, "protd: cannot read the key from %s (16 raw bytes or 32 hex digits)\n", a->key_file);
        return -1;
    }
    if (kr > 0) {
        fprintf(stderr, "protd: warning: using the public demo key; give --key-file for anything real\n");
    }

    /* sampled values in */
    p->sv_sess = RSession_create();
    p->pos_sess = RSession_create();
    p->trip_sess = RSession_create();
    if (!p->sv_sess || !p->pos_sess || !p->trip_sess) {
        fprintf(stderr, "protd: cannot create R-session objects\n");
        return -1;
    }
    RSession_setLocalAddress(p->sv_sess, a->bind, a->sv_port);
    RSession_addKey(p->sv_sess, 1, key, UTIL_KEY_LEN, R_SESSION_SEC_ALGO_AES_128_GCM, R_SESSION_SIG_ALGO_NONE);
    p->sv_rx = SVReceiver_createRemote(p->sv_sess);
    p->sv_sub = SVSubscriber_create(NULL, WIRE_SV_APPID);
    if (!p->sv_rx || !p->sv_sub) {
        fprintf(stderr, "protd: cannot create the sampled-value receiver\n");
        return -1;
    }
    SVSubscriber_setListener(p->sv_sub, sv_listener, p);
    SVReceiver_addSubscriber(p->sv_rx, p->sv_sub);
    if (!SVReceiver_startThreadless(p->sv_rx)) {
        fprintf(stderr, "protd: cannot listen for sampled values on %s:%d\n", a->bind, a->sv_port);
        return -1;
    }

    /* breaker position in */
    RSession_setLocalAddress(p->pos_sess, a->bind, a->pos_port);
    RSession_addKey(p->pos_sess, 1, key, UTIL_KEY_LEN, R_SESSION_SEC_ALGO_AES_128_GCM, R_SESSION_SIG_ALGO_NONE);
    p->pos_rx = GooseReceiver_createRemote(p->pos_sess);
    p->pos_sub = GooseSubscriber_create(WIRE_POS_GOCBREF, NULL);
    if (!p->pos_rx || !p->pos_sub) {
        fprintf(stderr, "protd: cannot create the breaker position receiver\n");
        return -1;
    }
    GooseSubscriber_setAppId(p->pos_sub, WIRE_POS_APPID);
    GooseSubscriber_setListener(p->pos_sub, pos_listener, p);
    GooseReceiver_addSubscriber(p->pos_rx, p->pos_sub);
    if (!GooseReceiver_startThreadless(p->pos_rx)) {
        fprintf(stderr, "protd: cannot listen for the breaker position on %s:%d\n", a->bind, a->pos_port);
        return -1;
    }

    /* trip out */
    RSession_setRemoteAddress(p->trip_sess, a->trip_host, a->trip_port);
    RSession_setLocalAddress(p->trip_sess, a->bind, 0); /* 0: any free port; each socket needs its own */
    RSession_addKey(p->trip_sess, 1, key, UTIL_KEY_LEN, R_SESSION_SEC_ALGO_AES_128_GCM, R_SESSION_SIG_ALGO_NONE);
    RSession_setActiveKey(p->trip_sess, 1);
    p->trip_pub = GoosePublisher_createRemote(p->trip_sess, WIRE_TRIP_APPID);
    if (!p->trip_pub) {
        fprintf(stderr, "protd: cannot create the trip publisher\n");
        return -1;
    }
    GoosePublisher_setGoCbRef(p->trip_pub, WIRE_TRIP_GOCBREF);
    GoosePublisher_setDataSetRef(p->trip_pub, WIRE_TRIP_DATASET);
    GoosePublisher_setConfRev(p->trip_pub, 1);
    GoosePublisher_setTimeAllowedToLive(p->trip_pub, WIRE_GOOSE_TAL_MS);
    p->trip_ds = LinkedList_create();
    for (int k = 0; k < WIRE_TRIP_N; k++) {
        p->trip_v[k] = k < 4 ? MmsValue_newBoolean(false) : MmsValue_newUnsignedFromUint32(0);
        LinkedList_add(p->trip_ds, p->trip_v[k]);
    }
    if (RSession_start(p->trip_sess) != R_SESSION_ERROR_OK) {
        fprintf(stderr, "protd: cannot open the trip socket on %s\n", a->bind);
        return -1;
    }

    p->handles = Handleset_new();
    Handleset_addSocket(p->handles, RSession_getSocket(p->sv_sess));
    Handleset_addSocket(p->handles, RSession_getSocket(p->pos_sess));

    /* the heartbeat starts with the state "nothing operated" */
    p->breaker = RELAY_BREAKER_UNKNOWN;
    p->t1_ticks = plat_ns_to_ticks((uint64_t)WIRE_GOOSE_T1_MS * 1000000u);
    p->t0_ticks = plat_ns_to_ticks((uint64_t)WIRE_GOOSE_T0_MS * 1000000u);
    p->rt_interval = p->t1_ticks / 2;
    publish_state(p, plat_ticks());

    const uint64_t ticks_per_ms = plat_ns_to_ticks(1000000u);
    p->us_mul = (uint32_t)((4294967296.0 * 1000.0) / (double)ticks_per_ms);
    return 0;
}

static void teardown(protd_t *p)
{
    SVReceiver_stopThreadless(p->sv_rx);
    GooseReceiver_stopThreadless(p->pos_rx);
    SVReceiver_destroy(p->sv_rx);
    GooseReceiver_destroy(p->pos_rx);
    GoosePublisher_destroy(p->trip_pub);
    LinkedList_destroyStatic(p->trip_ds);
    for (int k = 0; k < WIRE_TRIP_N; k++) {
        MmsValue_delete(p->trip_v[k]);
    }
    Handleset_destroy(p->handles);
    RSession_destroy(p->sv_sess);
    RSession_destroy(p->pos_sess);
    RSession_destroy(p->trip_sess);
}

/* ---------------------------------------------------------------------------------------------
 * Reporting
 * ------------------------------------------------------------------------------------------- */

static uint64_t percentile_us(const protd_t *p, uint64_t total, double q)
{
    if (total == 0) {
        return 0;
    }
    const uint64_t want = (uint64_t)((double)total * q);
    uint64_t seen = 0;
    for (uint32_t b = 0; b <= HIST_US; b++) {
        seen += atomic_load_explicit(&p->hist[b], memory_order_relaxed);
        if (seen > want) {
            return b;
        }
    }
    return HIST_US;
}

static uint64_t max_us(const protd_t *p)
{
    for (uint32_t b = HIST_US + 1; b-- > 0;) {
        if (atomic_load_explicit(&p->hist[b], memory_order_relaxed) != 0) {
            return b;
        }
    }
    return 0;
}

static void flush_log(protd_t *p, FILE *csv, uint64_t *written, bool trips_only)
{
    const uint64_t head = atomic_load_explicit(&p->log_head, memory_order_acquire);
    if (head - *written > LOG_CAP / 2) {
        /* the reporter fell far behind: skip what the sample thread may be overwriting */
        const uint64_t keep = LOG_CAP / 4;
        atomic_fetch_add(&p->n_log_lost, head - keep - *written);
        *written = head - keep;
    }
    for (; *written < head; (*written)++) {
        const event_rec_t *r = &p->log[*written % LOG_CAP];
        if (trips_only && (r->events & (RELAY_EV_TRIP | PROTD_EV_STALL | PROTD_EV_SLOW | PROTD_EV_CONCEALED)) == 0u) {
            continue;
        }
        const uint64_t proc_us = plat_ticks_to_ns(r->step_ticks - r->rx_ticks) / 1000u;
        const long long sent_us = r->sent_ticks ? (long long)(plat_ticks_to_ns(r->sent_ticks - r->rx_ticks) / 1000u) : -1;
        const long long publish_start_us = r->publish_start_ticks
            ? (long long)(plat_ticks_to_ns(r->publish_start_ticks - r->rx_ticks) / 1000u) : -1;
        const long long publish_us = r->publish_done_ticks
            ? (long long)(plat_ticks_to_ns(r->publish_done_ticks - r->publish_start_ticks) / 1000u) : -1;
        fprintf(csv, "%llu,%u,0x%x,0x%x,%llu,%lld,%lld,%lld,%llu,%llu\n", (unsigned long long)r->sample_index, (unsigned)r->smp_cnt,
                (unsigned)r->events, (unsigned)r->cause, (unsigned long long)proc_us, sent_us,
                publish_start_us, publish_us,
                (unsigned long long)plat_ticks_to_ns(r->rx_ticks),
                (unsigned long long)(plat_ticks_to_ns(r->gap_ticks) / 1000u));
    }
    fflush(csv);
}

/* The histogram of the per-sample time, as "microseconds,count" for the non-empty buckets. */
static bool write_hist_file(const protd_t *p, const char *path)
{
    FILE *f = fopen(path, "w");
    if (f == NULL) {
        return false;
    }
    fputs("us,count\n", f);
    for (uint32_t b = 0; b <= HIST_US; b++) {
        const uint64_t c = atomic_load_explicit(&p->hist[b], memory_order_relaxed);
        if (c != 0) {
            fprintf(f, "%u,%llu\n", (unsigned)b, (unsigned long long)c);
        }
    }
    return fclose(f) == 0;
}

/* Written to a temporary file and renamed, so that a reader (or a power cut) never sees half a file.
 * QNX's /tmp (shared memory) has no rename(): there the file is written in place. */
static void write_hist(const protd_t *p, const char *path)
{
    if (path == NULL) {
        return;
    }
    char tmp[256];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (write_hist_file(p, tmp) && rename(tmp, path) == 0) {
        return;
    }
    remove(tmp);
    if (!write_hist_file(p, path)) {
        fprintf(stderr, "protd: cannot write %s: %s\n", path, strerror(errno));
    }
}

typedef struct {
    FILE *csv;
    uint64_t written;
    bool trips_only;
} report_t;

static void report_open(report_t *r, const char *path, bool trips_only)
{
    memset(r, 0, sizeof *r);
    r->trips_only = trips_only;
    if (path == NULL) {
        return;
    }
    r->csv = fopen(path, "w");
    if (r->csv == NULL) {
        fprintf(stderr, "protd: cannot write %s: %s\n", path, strerror(errno));
    } else {
        fputs("sample_index,smp_cnt,events,cause,rx_to_step_us,rx_to_sent_us,rx_to_publish_start_us,publish_call_us,rx_monotonic_ns,gap_before_us\n", r->csv);
    }
}

static void report_close(protd_t *p, report_t *r)
{
    if (r->csv) {
        flush_log(p, r->csv, &r->written, r->trips_only);
        fclose(r->csv);
        r->csv = NULL;
    }
}

/* Runs in the main thread until the duration is over or a signal arrives. */
static void report_loop(protd_t *p, const args_t *a, report_t *r)
{
    uint64_t last_samples = 0;
    for (int s = 0; !g_stop && (a->duration_s <= 0 || s < a->duration_s); s++) {
        struct timespec one = { .tv_sec = 1, .tv_nsec = 0 };
        nanosleep(&one, NULL);
        const uint64_t n = atomic_load(&p->n_samples);
        fprintf(stderr, "protd: %llu samples/s, %llu total, gaps %llu (%llu missing, %llu filled in), late %llu, bad %llu, log lost %llu, trips %u, positions %llu, retransmits %llu, p99 %llu us, max %llu us\n",
                (unsigned long long)(n - last_samples), (unsigned long long)n, (unsigned long long)atomic_load(&p->n_gaps),
                (unsigned long long)atomic_load(&p->n_missing), (unsigned long long)atomic_load(&p->n_concealed),
                (unsigned long long)atomic_load(&p->n_late),
                (unsigned long long)atomic_load(&p->n_bad), (unsigned long long)atomic_load(&p->n_log_lost), (unsigned)p->trip_count,
                (unsigned long long)atomic_load(&p->n_positions), (unsigned long long)atomic_load(&p->n_retransmits),
                (unsigned long long)percentile_us(p, n, 0.99), (unsigned long long)max_us(p));
        last_samples = n;
        if (s % 30 == 29) {
            write_hist(p, a->hist);
        }
        if (r->csv) {
            flush_log(p, r->csv, &r->written, r->trips_only);
        }
    }
    g_stop = 1;
}

static void print_summary(const protd_t *p)
{
    const uint64_t n = atomic_load(&p->n_samples);
    printf("protd summary (%s): %llu samples, per-sample time from packet pick-up to done (microseconds)\n",
           plat_name(), (unsigned long long)n);
    printf("  p50 %llu  p99 %llu  p99.9 %llu  p99.99 %llu  max %llu\n", (unsigned long long)percentile_us(p, n, 0.5),
           (unsigned long long)percentile_us(p, n, 0.99), (unsigned long long)percentile_us(p, n, 0.999),
           (unsigned long long)percentile_us(p, n, 0.9999), (unsigned long long)max_us(p));
}

/* ---------------------------------------------------------------------------------------------
 * main
 * ------------------------------------------------------------------------------------------- */

static void usage(const char *argv0)
{
    fprintf(stderr,
            "usage: %s --bind ADDR --trip-to HOST[:PORT] [options]\n"
            "  --bind ADDR          local address of the process bus (receives SV and breaker position)\n"
            "  --trip-to HOST:PORT  where the trip GOOSE goes (default port %d)\n"
            "  --sv-port N          UDP port for sampled values (default %d)\n"
            "  --pos-port N         UDP port for the breaker position (default %d)\n"
            "  --conceal N          fill in up to N lost samples by interpolation; 0: block the protection for one cycle\n"
            "                       on every loss (default 2)\n"
            "  --priority N         SCHED_FIFO priority of the sample thread (default 50, 0: leave alone)\n"
            "  --cpu N              pin the sample thread to this CPU\n"
            "  --key-file FILE      AES-128 key, 16 raw bytes or 32 hex digits (default: the public demo key)\n"
            "  --csv FILE           write one row per protection event (with timings)\n"
            "  --csv-trips-only     only the rows where a trip started (a long run)\n"
            "  --hist FILE          latency histogram (microseconds, count), rewritten every 30 s and at the end\n"
            "  --duration S         stop after S seconds (default: run until SIGINT or SIGTERM)\n"
            "  --no-ar              switch auto-reclose off\n",
            argv0, WIRE_PORT_TRIP, WIRE_PORT_SV, WIRE_PORT_POS);
}

static int parse_args(int argc, char **argv, args_t *a, protd_t *p)
{
    memset(a, 0, sizeof *a);
    a->sv_port = WIRE_PORT_SV;
    a->pos_port = WIRE_PORT_POS;
    a->trip_port = WIRE_PORT_TRIP;
    p->priority = 50;
    p->cpu = -1;
    p->conceal_max = 2;
    bool have_trip = false;

    for (int k = 1; k < argc; k++) {
        const char *o = argv[k];
        const bool has_val = k + 1 < argc;
        if (strcmp(o, "--no-ar") == 0) {
            a->no_ar = true;
        } else if (strcmp(o, "--csv-trips-only") == 0) {
            a->csv_trips_only = true;
        } else if (!has_val) {
            return -1;
        } else if (strcmp(o, "--bind") == 0) {
            a->bind = argv[++k];
        } else if (strcmp(o, "--trip-to") == 0) {
            snprintf(a->trip_host, sizeof a->trip_host, "%s", argv[++k]);
            if (util_host_port(a->trip_host, &a->trip_port, WIRE_PORT_TRIP) != 0) {
                return -1;
            }
            have_trip = true;
        } else if (strcmp(o, "--sv-port") == 0) {
            a->sv_port = atoi(argv[++k]);
        } else if (strcmp(o, "--pos-port") == 0) {
            a->pos_port = atoi(argv[++k]);
        } else if (strcmp(o, "--priority") == 0) {
            p->priority = atoi(argv[++k]);
        } else if (strcmp(o, "--cpu") == 0) {
            p->cpu = atoi(argv[++k]);
        } else if (strcmp(o, "--conceal") == 0) {
            p->conceal_max = (uint32_t)atoi(argv[++k]);
        } else if (strcmp(o, "--key-file") == 0) {
            a->key_file = argv[++k];
        } else if (strcmp(o, "--csv") == 0) {
            a->csv = argv[++k];
        } else if (strcmp(o, "--hist") == 0) {
            a->hist = argv[++k];
        } else if (strcmp(o, "--duration") == 0) {
            a->duration_s = atoi(argv[++k]);
        } else {
            return -1;
        }
    }
    return a->bind != NULL && have_trip ? 0 : -1;
}

int main(int argc, char **argv)
{
    static protd_t p; /* large (the event log), and zero-initialised */
    args_t args;
    if (parse_args(argc, argv, &args, &p) != 0) {
        usage(argv[0]);
        return 2;
    }

    relay_config_default(&p.cfg);
    if (args.no_ar) {
        p.cfg.ar.enabled = false;
    }
    const relay_status_t st = relay_core_init(&p.core, &p.cfg);
    if (st != RELAY_OK) {
        fprintf(stderr, "protd: settings rejected: %s\n", relay_status_str(st));
        return 1;
    }
    p.wrap = (uint32_t)(p.cfg.nominal_hz * RELAY_SPC);

    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    if (setup(&p, &args) != 0) {
        return 1;
    }
#ifdef __QNXNTO__
    atomic_init(&p.settings_state, 0u);
#endif
    fprintf(stderr, "protd: %s, SV on %s:%d, position on %s:%d, trip to %s:%d, %u samples/s\n", plat_name(), args.bind,
            args.sv_port, args.bind, args.pos_port, args.trip_host, args.trip_port, (unsigned)p.wrap);

    pthread_t rt;
#ifdef __QNXNTO__
    pthread_t settings;
    if (pthread_create(&settings, NULL, settings_main, &p) == 0) {
        pthread_detach(settings);
    } else {
        fprintf(stderr, "protd: warning: cannot start settings IPC; MMS writes are unavailable\n");
    }
#endif
    if (pthread_create(&rt, NULL, rt_main, &p) != 0) {
        fprintf(stderr, "protd: cannot start the sample thread\n");
        return 1;
    }
    report_t report;
    report_open(&report, args.csv, args.csv_trips_only);
    report_loop(&p, &args, &report);
    pthread_join(rt, NULL);
    report_close(&p, &report);
    print_summary(&p);
    write_hist(&p, args.hist);
    teardown(&p);
    return 0;
}
