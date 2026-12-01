/*
 * frame_deadline_cases.c
 *
 * Regression tests for the millisecond APDU assembly deadline
 * (CS104_Connection_setFrameAssemblyTimeout / CS104_Slave_setFrameAssemblyTimeout).
 *
 * All traffic is replayed through the deterministic task_support memory HAL
 * (replay_io.c): bytes carry explicit arrival times, the monotonic clock only
 * advances via replay_time / Handleset_waitReady, and sockets are memory objects.
 * No device or network service is used.
 *
 * The "threaded" master driver exercises the unmodified production worker body
 * handleConnection() through replay_master_worker(); the threadless drivers use
 * CS104_Connection_run() and CS104_Slave_tick().
 */

#include "check.h"
#include "replay.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* Real CS 104 U/S frames used as replay payloads (length field unchanged). */
static const uint8_t FRAME_TESTFR_CON[6] = {0x68, 0x04, 0x83, 0x00, 0x00, 0x00};
static const uint8_t FRAME_STARTDT_ACT[6] = {0x68, 0x04, 0x07, 0x00, 0x00, 0x00};
static const uint8_t FRAME_STARTDT_CON[6] = {0x68, 0x04, 0x0b, 0x00, 0x00, 0x00};
static const uint8_t FRAME_S_ACK[6] = {0x68, 0x04, 0x01, 0x00, 0x00, 0x00};
static const uint8_t HEAD_68_LEN[2] = {0x68, 0x04};
static const uint8_t REST_BODY_4[4] = {0x83, 0x00, 0x00, 0x00};
static const uint8_t ONLY_68[1] = {0x68};
static const uint8_t LEN_AND_BODY_5[5] = {0x04, 0x83, 0x00, 0x00, 0x00};

/* Valid I frame carrying one M_SP_NA_1 single-point ASDU (type 1, VSQ 1,
 * COT spontaneous=3, originator 0, CA 1, IOA 1, SIQ=0x01).
 * APCI: 68 len=14 N(S)=0 N(R)=0 ; ASDU: 10 bytes. */
static const uint8_t FRAME_I_SP_NA_1[16] = {
    0x68, 14, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x01, 0x03, 0x00, 0x01, 0x00,
    0x01, 0x00, 0x00, 0x01};

struct deadline_counters
{
    unsigned master_raw_recv;
    unsigned master_raw_sent;
    unsigned master_conn_open;
    unsigned master_conn_closed;
    unsigned master_conn_failed;
    unsigned master_startdt_con;
    unsigned master_stopdt_con;
    int master_last_event;

    unsigned slave_raw_recv;
    unsigned slave_raw_sent;
    unsigned slave_conn_open;
    unsigned slave_conn_closed;
    unsigned slave_conn_activated;
    unsigned slave_conn_deactivated;

    unsigned master_asdu_recv;

    uint8_t last_frame[260];
    int last_frame_len;
};

static struct deadline_counters g_cnt;

static void
fd_master_raw(void* parameter, uint8_t* bytes, int n, bool sent)
{
    struct deadline_counters* c = (struct deadline_counters*)parameter;

    if (sent)
    {
        c->master_raw_sent++;
    }
    else
    {
        c->master_raw_recv++;
        if ((n > 0) && (n <= (int)sizeof(c->last_frame)))
        {
            memcpy(c->last_frame, bytes, (size_t)n);
            c->last_frame_len = n;
        }
    }
}

static void
fd_master_conn(void* parameter, CS104_Connection connection, CS104_ConnectionEvent event)
{
    struct deadline_counters* c = (struct deadline_counters*)parameter;
    (void)connection;

    c->master_last_event = (int)event;

    switch (event)
    {
    case CS104_CONNECTION_OPENED:
        c->master_conn_open++;
        break;
    case CS104_CONNECTION_CLOSED:
        c->master_conn_closed++;
        break;
    case CS104_CONNECTION_FAILED:
        c->master_conn_failed++;
        break;
    case CS104_CONNECTION_STARTDT_CON_RECEIVED:
        c->master_startdt_con++;
        break;
    case CS104_CONNECTION_STOPDT_CON_RECEIVED:
        c->master_stopdt_con++;
        break;
    }
}

static bool
fd_master_asdu(void* parameter, int address, CS101_ASDU asdu)
{
    struct deadline_counters* c = (struct deadline_counters*)parameter;
    (void)address;
    (void)asdu;

    /* Invoked only after the real ASDU decoder accepted the frame. */
    c->master_asdu_recv++;
    return true;
}

static void
fd_slave_raw(void* parameter, IMasterConnection connection, uint8_t* msg, int msgSize, bool send)
{
    struct deadline_counters* c = (struct deadline_counters*)parameter;
    (void)connection;
    (void)msg;
    (void)msgSize;

    if (send)
        c->slave_raw_sent++;
    else
        c->slave_raw_recv++;
}

static void
fd_slave_conn(void* parameter, IMasterConnection connection, CS104_PeerConnectionEvent event)
{
    struct deadline_counters* c = (struct deadline_counters*)parameter;
    (void)connection;

    switch (event)
    {
    case CS104_CON_EVENT_CONNECTION_OPENED:
        c->slave_conn_open++;
        break;
    case CS104_CON_EVENT_CONNECTION_CLOSED:
        c->slave_conn_closed++;
        break;
    case CS104_CON_EVENT_ACTIVATED:
        c->slave_conn_activated++;
        break;
    case CS104_CON_EVENT_DEACTIVATED:
        c->slave_conn_deactivated++;
        break;
    }
}

/* Create a threadless master bound to the next replay socket. */
static CS104_Connection
fd_new_master(uint32_t timeoutMs, Socket* outSocket)
{
    Socket s = replay_socket();
    if (s == NULL)
        return NULL;

    replay_use(s);

    CS104_Connection c = CS104_Connection_create("memory", 2404);
    if (c == NULL)
    {
        replay_free(s);
        return NULL;
    }

    CS104_Connection_setFrameAssemblyTimeout(c, timeoutMs);
    CS104_Connection_setRawMessageHandler(c, fd_master_raw, &g_cnt);
    CS104_Connection_setConnectionHandler(c, fd_master_conn, &g_cnt);

    if (!CS104_Connection_startThreadless(c))
    {
        CS104_Connection_destroy(c);
        replay_free(s);
        return NULL;
    }

    *outSocket = s;
    return c;
}

static void
fd_free_master(CS104_Connection c, Socket s)
{
    if (c != NULL)
    {
        CS104_Connection_stopThreadless(c); /* no-op when run() already tore it down */
        CS104_Connection_destroy(c);
    }

    if (s != NULL)
        replay_free(s);
}

/* Create a master that runs the real production worker body via replay_master_worker. */
static CS104_Connection
fd_new_worker_master(uint32_t timeoutMs, Socket* outSocket)
{
    Socket s = replay_socket();
    if (s == NULL)
        return NULL;

    replay_use(s);

    CS104_Connection c = CS104_Connection_create("memory", 2404);
    if (c == NULL)
    {
        replay_free(s);
        return NULL;
    }

    CS104_Connection_setFrameAssemblyTimeout(c, timeoutMs);
    CS104_Connection_setRawMessageHandler(c, fd_master_raw, &g_cnt);
    CS104_Connection_setConnectionHandler(c, fd_master_conn, &g_cnt);

    *outSocket = s;
    return c;
}

static void
fd_free_worker_master(CS104_Connection c, Socket s)
{
    if (c != NULL)
        CS104_Connection_destroy(c); /* worker body already released the socket */

    if (s != NULL)
        replay_free(s);
}

static CS104_Slave
fd_new_slave(uint32_t timeoutMs)
{
    CS104_Slave slave = CS104_Slave_create(4, 4);
    if (slave == NULL)
        return NULL;

    CS104_Slave_setFrameAssemblyTimeout(slave, timeoutMs);
    CS104_Slave_setRawMessageHandler(slave, fd_slave_raw, &g_cnt);
    CS104_Slave_setConnectionEventHandler(slave, fd_slave_conn, &g_cnt);

    CS104_Slave_startThreadless(slave);
    return slave;
}

/* Queue a replay socket as the next accepted client and run one slave tick. */
static Socket
fd_slave_accept(CS104_Slave slave)
{
    Socket s = replay_socket();
    if (s == NULL)
        return NULL;

    replay_accept(s);
    CS104_Slave_tick(slave);
    return s;
}

static void
fd_free_slave(CS104_Slave slave, Socket* sockets, unsigned int count)
{
    if (slave != NULL)
    {
        CS104_Slave_stopThreadless(slave);
        CS104_Slave_destroy(slave);
    }

    for (unsigned int i = 0; i < count; i++)
    {
        if (sockets[i] != NULL)
            replay_free(sockets[i]);
    }
}

static int
fd_frame_is_testfr_con(void)
{
    return (g_cnt.last_frame_len == 6 && g_cnt.last_frame[0] == 0x68 &&
            g_cnt.last_frame[1] == 0x04 && g_cnt.last_frame[2] == 0x83 &&
            g_cnt.last_frame[3] == 0x00 && g_cnt.last_frame[4] == 0x00 &&
            g_cnt.last_frame[5] == 0x00);
}

/* ------------------------------------------------------------------ */
/* group: origin - API registration, default off, first-byte anchoring */
/* ------------------------------------------------------------------ */

static int
case_origin_default_off_split_both_ends(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    /* Master: feature not enabled (timeout stays 0) - a 0x68-only split may
     * sit for a long virtual time and still complete normally. */
    Socket ms = NULL;
    CS104_Connection mc = fd_new_master(0, &ms);
    TASK_CHECK(mc != NULL);

    replay_feed(ms, ONLY_68, sizeof(ONLY_68), 100);
    TASK_CHECK(CS104_Connection_run(mc, 0));
    TASK_CHECK(g_cnt.master_raw_recv == 0); /* no complete APDU yet */

    replay_time(50000); /* far beyond any short deadline */
    replay_feed(ms, LEN_AND_BODY_5, sizeof(LEN_AND_BODY_5), 50000);
    TASK_CHECK(CS104_Connection_run(mc, 0));
    TASK_CHECK(g_cnt.master_raw_recv == 1);
    TASK_CHECK(fd_frame_is_testfr_con());

    fd_free_master(mc, ms);

    /* Slave: same default-off behavior with the legal 0x68-only first read. */
    replay_reset(100);

    CS104_Slave slave = fd_new_slave(0);
    TASK_CHECK(slave != NULL);

    Socket ss = fd_slave_accept(slave);
    TASK_CHECK(ss != NULL);

    replay_feed(ss, ONLY_68, sizeof(ONLY_68), 100);
    CS104_Slave_tick(slave);
    TASK_CHECK(g_cnt.slave_raw_recv == 0);

    replay_time(50000);
    replay_feed(ss, LEN_AND_BODY_5, sizeof(LEN_AND_BODY_5), 50000);
    CS104_Slave_tick(slave);
    TASK_CHECK(g_cnt.slave_raw_recv == 1);
    TASK_CHECK(replay_closed(ss) == 0); /* no deadline-driven close */

    fd_free_slave(slave, &ss, 1);
    return 0;
}

static int
case_origin_first_byte_anchors_deadline(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    Socket s = NULL;
    CS104_Connection c = fd_new_master(40, &s);
    TASK_CHECK(c != NULL);

    /* Only the start byte at t=100: the deadline is anchored to this read. */
    replay_feed(s, ONLY_68, sizeof(ONLY_68), 100);
    TASK_CHECK(CS104_Connection_run(c, 0));
    TASK_CHECK(g_cnt.master_raw_recv == 0);

    /* Length byte arrives at t=120 (20 ms after the first byte). */
    uint8_t lengthByte = 0x04;
    replay_feed(s, &lengthByte, 1, 120);
    replay_time(120);
    TASK_CHECK(CS104_Connection_run(c, 0));
    TASK_CHECK(g_cnt.master_raw_recv == 0);

    /* Body completes at t=139, i.e. 39 ms after the first 0x68 - inside the
     * 40 ms deadline measured from the first byte, not from the length byte. */
    replay_feed(s, REST_BODY_4, sizeof(REST_BODY_4), 139);
    replay_time(139);
    TASK_CHECK(CS104_Connection_run(c, 0));
    TASK_CHECK(g_cnt.master_raw_recv == 1);
    TASK_CHECK(fd_frame_is_testfr_con());
    TASK_CHECK(CS104_Connection_isConnected(c));

    fd_free_master(c, s);
    return 0;
}

/* ------------------------------------------------------------------ */
/* group: expiry - slow drip, no-event expiry, boundary equality       */
/* ------------------------------------------------------------------ */

static int
case_expiry_master_wait_truncated_without_event(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    Socket s = NULL;
    CS104_Connection c = fd_new_master(20, &s);
    TASK_CHECK(c != NULL);

    /* First 0x68 + length at t=100 start the 20 ms deadline (deadline t=120). */
    replay_feed(s, HEAD_68_LEN, sizeof(HEAD_68_LEN), 100);
    TASK_CHECK(CS104_Connection_run(c, 0));
    TASK_CHECK(g_cnt.master_raw_recv == 0);

    /* The 500 ms caller wait must be truncated to the 20 ms remaining deadline;
     * no readable event exists, so the wait jumps the virtual clock to t=120
     * and the existing failure/close path runs. */
    TASK_CHECK(CS104_Connection_run(c, 500) == false);
    TASK_CHECK(replay_now() == 120);
    TASK_CHECK(g_cnt.master_raw_recv == 0);
    TASK_CHECK(g_cnt.master_raw_sent == 0);
    TASK_CHECK(replay_closed(s) == 1);
    TASK_CHECK(g_cnt.master_conn_closed == 1);

    fd_free_master(c, s);
    return 0;
}

static int
case_expiry_master_slow_trickle_does_not_extend(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    Socket s = NULL;
    CS104_Connection c = fd_new_master(30, &s); /* deadline t=130 */
    TASK_CHECK(c != NULL);

    replay_feed(s, ONLY_68, sizeof(ONLY_68), 100);
    TASK_CHECK(CS104_Connection_run(c, 0));

    uint8_t lengthByte = 0x04;
    replay_feed(s, &lengthByte, 1, 110);
    replay_time(110);
    TASK_CHECK(CS104_Connection_run(c, 0));

    /* One body byte at a time; each read keeps making progress but the deadline
     * stays anchored at the first 0x68 (t=100). */
    uint8_t b0 = 0x83, b1 = 0x00, b2 = 0x00, b3 = 0x00;
    replay_feed(s, &b0, 1, 115);
    replay_time(115);
    TASK_CHECK(CS104_Connection_run(c, 0));

    replay_feed(s, &b1, 1, 120);
    replay_time(120);
    TASK_CHECK(CS104_Connection_run(c, 0));

    replay_feed(s, &b2, 1, 125);
    replay_time(125);
    TASK_CHECK(CS104_Connection_run(c, 0));
    TASK_CHECK(g_cnt.master_raw_recv == 0);

    /* Last byte only becomes readable at t=135, past the t=130 deadline.
     * Even though a complete frame is now readable, the connection must be
     * closed before the last bytes are consumed or the callback invoked. */
    replay_feed(s, &b3, 1, 135);
    replay_time(135);
    TASK_CHECK(CS104_Connection_run(c, 0) == false);
    TASK_CHECK(replay_now() == 135);
    TASK_CHECK(g_cnt.master_raw_recv == 0);
    TASK_CHECK(replay_closed(s) == 1);
    TASK_CHECK(g_cnt.master_conn_closed == 1);

    fd_free_master(c, s);
    return 0;
}

static int
case_expiry_boundary_last_byte_at_deadline(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    Socket s = NULL;
    CS104_Connection c = fd_new_master(20, &s); /* deadline t=120 */
    TASK_CHECK(c != NULL);

    replay_feed(s, HEAD_68_LEN, sizeof(HEAD_68_LEN), 100);
    TASK_CHECK(CS104_Connection_run(c, 0));

    /* Final four bytes arrive exactly at the deadline. The truncated wait wakes
     * with the bytes readable, but equality is expiry: close without delivery. */
    replay_feed(s, REST_BODY_4, sizeof(REST_BODY_4), 120);
    TASK_CHECK(CS104_Connection_run(c, 1000) == false);
    TASK_CHECK(replay_now() == 120);
    TASK_CHECK(g_cnt.master_raw_recv == 0);
    TASK_CHECK(replay_closed(s) == 1);

    fd_free_master(c, s);
    return 0;
}

static int
case_expiry_boundary_last_byte_one_ms_before(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    Socket s = NULL;
    CS104_Connection c = fd_new_master(20, &s); /* deadline t=120 */
    TASK_CHECK(c != NULL);

    replay_feed(s, HEAD_68_LEN, sizeof(HEAD_68_LEN), 100);
    TASK_CHECK(CS104_Connection_run(c, 0));

    /* Final bytes at t=119: strictly before the deadline -> normal delivery. */
    replay_feed(s, REST_BODY_4, sizeof(REST_BODY_4), 119);
    TASK_CHECK(CS104_Connection_run(c, 1000));
    TASK_CHECK(g_cnt.master_raw_recv == 1);
    TASK_CHECK(fd_frame_is_testfr_con());
    TASK_CHECK(CS104_Connection_isConnected(c));

    fd_free_master(c, s);
    return 0;
}

static int
case_expiry_slave_threadless_tick_at_deadline(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    CS104_Slave slave = fd_new_slave(20); /* per-connection deadline t=120 */
    TASK_CHECK(slave != NULL);

    Socket s = fd_slave_accept(slave);
    TASK_CHECK(s != NULL);

    replay_feed(s, HEAD_68_LEN, sizeof(HEAD_68_LEN), 100);
    CS104_Slave_tick(slave); /* reads 0x68 + length, arms deadline */
    TASK_CHECK(g_cnt.slave_raw_recv == 0);
    TASK_CHECK(replay_closed(s) == 0);

    /* Threadless slave processes the timeout on the next tick; equality expires. */
    replay_time(120);
    CS104_Slave_tick(slave); /* marks the connection dead */
    TASK_CHECK(g_cnt.slave_raw_recv == 0);
    CS104_Slave_tick(slave); /* existing reaping path closes the slot */

    TASK_CHECK(replay_closed(s) == 1);
    TASK_CHECK(CS104_Slave_getOpenConnections(slave) == 0);
    TASK_CHECK(g_cnt.slave_conn_closed == 1);
    TASK_CHECK(g_cnt.slave_conn_open == 1);

    fd_free_slave(slave, &s, 1);
    return 0;
}

/* ------------------------------------------------------------------ */
/* group: drivers - production worker body, threadless run, slave tick  */
/* ------------------------------------------------------------------ */

static int
case_drivers_master_worker_normal_split(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    Socket s = NULL;
    CS104_Connection c = fd_new_worker_master(40, &s);
    TASK_CHECK(c != NULL);

    /* Split across the worker loop iterations: only 0x68 first ... */
    replay_feed(s, ONLY_68, sizeof(ONLY_68), 100);
    /* ... length at t=110 and the body at t=110; EOF at t=130 ends the worker. */
    replay_feed(s, LEN_AND_BODY_5, sizeof(LEN_AND_BODY_5), 110);
    replay_eof_at(s, 130);

    /* Run the actual production handleConnection() body synchronously. */
    replay_master_worker(c);

    TASK_CHECK(g_cnt.master_raw_recv == 1);
    TASK_CHECK(fd_frame_is_testfr_con());
    TASK_CHECK(replay_closed(s) == 1);
    TASK_CHECK(g_cnt.master_conn_open == 1);
    TASK_CHECK(g_cnt.master_conn_closed == 1);
    TASK_CHECK(replay_reads(s) >= 4);

    fd_free_worker_master(c, s);
    return 0;
}

static int
case_drivers_master_worker_expiry(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    Socket s = NULL;
    CS104_Connection c = fd_new_worker_master(20, &s);
    TASK_CHECK(c != NULL);

    /* Half frame at t=100, no further bytes and no early EOF. The worker's
     * 100 ms wait is truncated to the 20 ms deadline and the worker takes the
     * existing failure/close path itself. */
    replay_feed(s, HEAD_68_LEN, sizeof(HEAD_68_LEN), 100);

    replay_master_worker(c);

    TASK_CHECK(replay_now() == 120);
    TASK_CHECK(g_cnt.master_raw_recv == 0);
    TASK_CHECK(replay_closed(s) == 1);
    TASK_CHECK(g_cnt.master_conn_closed == 1);

    fd_free_worker_master(c, s);
    return 0;
}

static int
case_drivers_threadless_u_s_frames_keep_working(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    Socket s = NULL;
    CS104_Connection c = fd_new_master(100, &s);
    TASK_CHECK(c != NULL);

    /* Three complete frames back to back; each run() iteration assembles one.
     * Deadline is armed/cleared per frame and never interferes with U/S handling. */
    replay_feed(s, FRAME_STARTDT_CON, sizeof(FRAME_STARTDT_CON), 100);
    replay_feed(s, FRAME_S_ACK, sizeof(FRAME_S_ACK), 100);
    replay_feed(s, FRAME_STARTDT_ACT, sizeof(FRAME_STARTDT_ACT), 100);

    TASK_CHECK(CS104_Connection_run(c, 0)); /* STARTDT_CON -> ACTIVE event */
    TASK_CHECK(g_cnt.master_raw_recv == 1);
    TASK_CHECK(g_cnt.master_startdt_con == 1);
    TASK_CHECK(g_cnt.master_last_event == CS104_CONNECTION_STARTDT_CON_RECEIVED);

    TASK_CHECK(CS104_Connection_run(c, 0)); /* S frame with valid N(R) */
    TASK_CHECK(g_cnt.master_raw_recv == 2);

    TASK_CHECK(CS104_Connection_run(c, 0)); /* STARTDT_ACT -> library replies CON */
    TASK_CHECK(g_cnt.master_raw_recv == 3);
    TASK_CHECK(g_cnt.master_raw_sent >= 1); /* STARTDT_CON reply written */

    TASK_CHECK(CS104_Connection_isConnected(c));

    fd_free_master(c, s);
    return 0;
}

static int
case_drivers_threadless_i_frame_asdu(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    Socket s = NULL;
    CS104_Connection c = fd_new_master(200, &s);
    TASK_CHECK(c != NULL);

    CS104_Connection_setASDUReceivedHandler(c, fd_master_asdu, &g_cnt);

    /* Legal split with only the 0x68 start byte first ... */
    replay_feed(s, ONLY_68, sizeof(ONLY_68), 100);
    TASK_CHECK(CS104_Connection_run(c, 0));
    TASK_CHECK(g_cnt.master_raw_recv == 0);

    /* ... length + APCI + ASDU 5 ms later; the I-frame and its ASDU must be
     * decoded and delivered exactly as without the assembly deadline. */
    replay_feed(s, FRAME_I_SP_NA_1 + 1, sizeof(FRAME_I_SP_NA_1) - 1, 105);
    replay_time(105);
    TASK_CHECK(CS104_Connection_run(c, 0));

    TASK_CHECK(g_cnt.master_raw_recv == 1);
    TASK_CHECK(g_cnt.master_asdu_recv == 1);
    TASK_CHECK(g_cnt.last_frame_len == (int)sizeof(FRAME_I_SP_NA_1));
    TASK_CHECK(g_cnt.last_frame[1] == 14);
    TASK_CHECK(CS104_Connection_isConnected(c));

    fd_free_master(c, s);
    return 0;
}

static int
case_drivers_slave_tick_serves_two_connections(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    CS104_Slave slave = fd_new_slave(30); /* deadline t=130 */
    TASK_CHECK(slave != NULL);

    Socket a = fd_slave_accept(slave); /* slow half-frame client in slot 0 */
    Socket b = fd_slave_accept(slave); /* healthy client in slot 1 */
    TASK_CHECK(a != NULL);
    TASK_CHECK(b != NULL);
    TASK_CHECK(CS104_Slave_getOpenConnections(slave) == 2);

    replay_feed(a, HEAD_68_LEN, sizeof(HEAD_68_LEN), 100);
    replay_feed(b, FRAME_TESTFR_CON, sizeof(FRAME_TESTFR_CON), 100);

    CS104_Slave_tick(slave); /* shared poll set: A gets partial, B complete */
    TASK_CHECK(g_cnt.slave_raw_recv == 1);
    TASK_CHECK(replay_closed(a) == 0);
    TASK_CHECK(replay_closed(b) == 0);
    TASK_CHECK(CS104_Slave_getOpenConnections(slave) == 2);

    /* A reaches its deadline with no complete frame. */
    replay_time(130);
    CS104_Slave_tick(slave); /* A marked expired */
    CS104_Slave_tick(slave); /* A reaped through the normal close path */

    TASK_CHECK(replay_closed(a) == 1);
    TASK_CHECK(replay_closed(b) == 0);
    TASK_CHECK(g_cnt.slave_raw_recv == 1); /* A's half never delivered */
    TASK_CHECK(CS104_Slave_getOpenConnections(slave) == 1);
    TASK_CHECK(g_cnt.slave_conn_closed == 1);

    /* Service to the remaining connection B continues: deliver a STARTDT_ACT. */
    replay_feed(b, FRAME_STARTDT_ACT, sizeof(FRAME_STARTDT_ACT), 130);
    CS104_Slave_tick(slave);
    TASK_CHECK(g_cnt.slave_raw_recv == 2);
    TASK_CHECK(g_cnt.slave_conn_activated >= 1);
    TASK_CHECK(g_cnt.slave_raw_sent >= 1);
    TASK_CHECK(replay_closed(b) == 0);
    TASK_CHECK(CS104_Slave_getOpenConnections(slave) == 1);

    Socket socks[2] = {a, b};
    fd_free_slave(slave, socks, 2);
    return 0;
}

/* ------------------------------------------------------------------ */
/* group: reuse - slave slot recycling and master session restart      */
/* ------------------------------------------------------------------ */

static int
case_reuse_slave_connection_slot(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    CS104_Slave slave = fd_new_slave(20);
    TASK_CHECK(slave != NULL);

    /* First client: slow half frame expires and frees its connection slot. */
    Socket s1 = fd_slave_accept(slave);
    TASK_CHECK(s1 != NULL);
    TASK_CHECK(g_cnt.slave_conn_open == 1);

    replay_feed(s1, HEAD_68_LEN, sizeof(HEAD_68_LEN), 100);
    CS104_Slave_tick(slave);

    replay_time(120);
    CS104_Slave_tick(slave);
    CS104_Slave_tick(slave);
    TASK_CHECK(replay_closed(s1) == 1);
    TASK_CHECK(CS104_Slave_getOpenConnections(slave) == 0);
    TASK_CHECK(g_cnt.slave_conn_closed == 1);

    /* Second client reuses the same preallocated slot; configuration must be
     * applied again and the stale half-frame timer must be gone. */
    Socket s2 = fd_slave_accept(slave);
    TASK_CHECK(s2 != NULL);
    TASK_CHECK(g_cnt.slave_conn_open == 2);
    TASK_CHECK(CS104_Slave_getOpenConnections(slave) == 1);

    /* Legal complete STARTDT_ACT on the reused slot: real U-frame processing,
     * activation event and STARTDT_CON reply all happen with deadline enabled. */
    replay_feed(s2, FRAME_STARTDT_ACT, sizeof(FRAME_STARTDT_ACT), 120);
    CS104_Slave_tick(slave);
    TASK_CHECK(g_cnt.slave_raw_recv == 1);
    TASK_CHECK(g_cnt.slave_conn_activated >= 1);
    TASK_CHECK(g_cnt.slave_raw_sent >= 1);
    TASK_CHECK(replay_closed(s2) == 0);

    /* A new half frame on the reused connection gets its own fresh deadline
     * anchored at its first byte (t=120 -> expiry t=140), not the old one. */
    replay_feed(s2, HEAD_68_LEN, sizeof(HEAD_68_LEN), 120);
    CS104_Slave_tick(slave);
    TASK_CHECK(g_cnt.slave_raw_recv == 1);

    replay_time(140);
    CS104_Slave_tick(slave);
    CS104_Slave_tick(slave);
    TASK_CHECK(replay_closed(s2) == 1);
    TASK_CHECK(g_cnt.slave_raw_recv == 1); /* expired half never delivered */
    TASK_CHECK(g_cnt.slave_conn_closed == 2);
    TASK_CHECK(CS104_Slave_getOpenConnections(slave) == 0);

    Socket socks[2] = {s1, s2};
    fd_free_slave(slave, socks, 2);
    return 0;
}

static int
case_reuse_master_session_restart(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    /* One CS104_Connection object: first threadless session expires. */
    Socket s1 = NULL;
    CS104_Connection c = fd_new_master(20, &s1);
    TASK_CHECK(c != NULL);
    TASK_CHECK(g_cnt.master_conn_open == 1);

    replay_feed(s1, HEAD_68_LEN, sizeof(HEAD_68_LEN), 100);
    TASK_CHECK(CS104_Connection_run(c, 0));
    TASK_CHECK(CS104_Connection_run(c, 500) == false);
    TASK_CHECK(replay_closed(s1) == 1);
    TASK_CHECK(g_cnt.master_conn_closed == 1);

    /* Re-establish the same connection object against a fresh replay socket.
     * resetConnection() must clear the half-frame timer while keeping the
     * configured timeout. */
    Socket s2 = replay_socket();
    TASK_CHECK(s2 != NULL);
    replay_use(s2);
    TASK_CHECK(CS104_Connection_startThreadless(c));
    TASK_CHECK(g_cnt.master_conn_open == 2);

    replay_feed(s2, FRAME_TESTFR_CON, sizeof(FRAME_TESTFR_CON), 120);
    TASK_CHECK(CS104_Connection_run(c, 0));
    TASK_CHECK(g_cnt.master_raw_recv == 1);
    TASK_CHECK(fd_frame_is_testfr_con());
    TASK_CHECK(replay_closed(s2) == 0);

    /* The restarted session still enforces the deadline with a fresh anchor. */
    replay_feed(s2, HEAD_68_LEN, sizeof(HEAD_68_LEN), 120);
    TASK_CHECK(CS104_Connection_run(c, 0));
    TASK_CHECK(CS104_Connection_run(c, 500) == false);
    TASK_CHECK(replay_now() == 140);
    TASK_CHECK(replay_closed(s2) == 1);
    TASK_CHECK(g_cnt.master_raw_recv == 1);
    TASK_CHECK(g_cnt.master_conn_closed == 2);

    CS104_Connection_destroy(c);
    replay_free(s1);
    replay_free(s2);
    return 0;
}

static int
case_reuse_adjacent_frames_each_own_deadline(void)
{
    memset(&g_cnt, 0, sizeof(g_cnt));
    replay_reset(100);

    Socket s = NULL;
    CS104_Connection c = fd_new_master(50, &s); /* deadline per frame */
    TASK_CHECK(c != NULL);

    /* Frame 1: complete immediately. */
    replay_feed(s, FRAME_TESTFR_CON, sizeof(FRAME_TESTFR_CON), 100);
    TASK_CHECK(CS104_Connection_run(c, 0));
    TASK_CHECK(g_cnt.master_raw_recv == 1);

    /* Frame 2: first bytes at t=100, body completes at t=149 (49 ms later,
     * inside this frame's own 50 ms deadline). */
    replay_feed(s, HEAD_68_LEN, sizeof(HEAD_68_LEN), 100);
    TASK_CHECK(CS104_Connection_run(c, 0));
    replay_feed(s, REST_BODY_4, sizeof(REST_BODY_4), 149);
    replay_time(149);
    TASK_CHECK(CS104_Connection_run(c, 0));
    TASK_CHECK(g_cnt.master_raw_recv == 2);

    /* Frame 3: its own first byte at t=149 anchors a new deadline t=199; no body
     * ever arrives, the truncated wait expires at t=199 and closes. */
    replay_feed(s, HEAD_68_LEN, sizeof(HEAD_68_LEN), 149);
    TASK_CHECK(CS104_Connection_run(c, 0));
    TASK_CHECK(CS104_Connection_run(c, 10000) == false);
    TASK_CHECK(replay_now() == 199);
    TASK_CHECK(g_cnt.master_raw_recv == 2); /* expired frame never delivered */
    TASK_CHECK(replay_closed(s) == 1);

    fd_free_master(c, s);
    return 0;
}

const struct task_case task_cases[] = {
    {"origin", "default_off_split_both_ends", case_origin_default_off_split_both_ends},
    {"origin", "first_byte_anchors_deadline", case_origin_first_byte_anchors_deadline},

    {"expiry", "master_wait_truncated_without_event", case_expiry_master_wait_truncated_without_event},
    {"expiry", "master_slow_trickle_does_not_extend", case_expiry_master_slow_trickle_does_not_extend},
    {"expiry", "boundary_last_byte_at_deadline", case_expiry_boundary_last_byte_at_deadline},
    {"expiry", "boundary_last_byte_one_ms_before", case_expiry_boundary_last_byte_one_ms_before},
    {"expiry", "slave_threadless_tick_at_deadline", case_expiry_slave_threadless_tick_at_deadline},

    {"drivers", "master_worker_normal_split", case_drivers_master_worker_normal_split},
    {"drivers", "master_worker_expiry", case_drivers_master_worker_expiry},
    {"drivers", "threadless_u_s_frames_keep_working", case_drivers_threadless_u_s_frames_keep_working},
    {"drivers", "threadless_i_frame_asdu", case_drivers_threadless_i_frame_asdu},
    {"drivers", "slave_tick_serves_two_connections", case_drivers_slave_tick_serves_two_connections},

    {"reuse", "slave_connection_slot", case_reuse_slave_connection_slot},
    {"reuse", "master_session_restart", case_reuse_master_session_restart},
    {"reuse", "adjacent_frames_each_own_deadline", case_reuse_adjacent_frames_each_own_deadline},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
