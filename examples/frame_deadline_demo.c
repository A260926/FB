/*
 * frame_deadline_demo.c
 *
 * Self-contained demonstration of the CS104 APDU assembly deadline using the
 * deterministic local protocol replay scaffold (task_support/replay_io.c).
 *
 * The demo drives a real CS104_Connection through its production threadless
 * receive path with a virtual monotonic clock and memory sockets:
 *
 *   1. One complete TESTFR_CON frame is delivered after a legal split
 *      (0x68 + length first, body 10 ms later) -> delivered count = 1.
 *   2. A second frame stalls after its first two bytes; the 25 ms assembly
 *      deadline truncates the run() wait and the connection is closed through
 *      the normal failure/close path without a receive callback -> expired = 1.
 *
 * The counters come from the real raw-message and connection-event callbacks
 * and are asserted before frame-deadline.txt is written. No device or network
 * service is involved. Run via: bash task_support/run.sh target
 */

#include "replay.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static unsigned int g_delivered;
static unsigned int g_closed;

static void
demo_raw_handler(void* parameter, uint8_t* bytes, int size, bool sent)
{
    (void)parameter;
    (void)bytes;
    (void)size;

    /* Only fully assembled frames handed to the protocol layer reach here. */
    if (!sent)
        g_delivered++;
}

static void
demo_connection_handler(void* parameter, CS104_Connection connection, CS104_ConnectionEvent event)
{
    (void)parameter;
    (void)connection;

    if (event == CS104_CONNECTION_CLOSED || event == CS104_CONNECTION_FAILED)
        g_closed++;
}

static int
fail(const char* message)
{
    fprintf(stderr, "frame_deadline_demo: assertion failed: %s\n", message);
    return 1;
}

int
main(void)
{
    /* Frame 1 is assembled from a 2-byte head and a 4-byte body (TESTFR_CON). */
    static const uint8_t head[2] = {0x68, 0x04};
    static const uint8_t body[4] = {0x83, 0x00, 0x00, 0x00};

    /* Virtual clock starts at 100 ms; all byte arrival times are explicit. */
    replay_reset(100);

    Socket socket = replay_socket();
    if (socket == NULL)
        return fail("replay_socket");

    replay_use(socket); /* the next CS104_Connection socket creation returns it */

    CS104_Connection connection = CS104_Connection_create("memory", 2404);
    if (connection == NULL)
        return fail("CS104_Connection_create");

    CS104_Connection_setFrameAssemblyTimeout(connection, 25);
    CS104_Connection_setRawMessageHandler(connection, demo_raw_handler, NULL);
    CS104_Connection_setConnectionHandler(connection, demo_connection_handler, NULL);

    if (!CS104_Connection_startThreadless(connection))
        return fail("CS104_Connection_startThreadless");

    /* --- Frame 1: legal split, completed well inside its own deadline --- */
    replay_feed(socket, head, sizeof(head), 100); /* 0x68 + length at t=100 */
    if (!CS104_Connection_run(connection, 0))
        return fail("first head run should stay active");

    replay_feed(socket, body, sizeof(body), 110); /* body at t=110 */
    replay_time(110);
    if (!CS104_Connection_run(connection, 0))
        return fail("complete frame run should stay active");

    if (g_delivered != 1)
        return fail("expected exactly one delivered frame");

    /* --- Frame 2: slow half frame; deadline expires with no further data --- */
    replay_feed(socket, head, sizeof(head), 110); /* new first 0x68 at t=110 */
    if (!CS104_Connection_run(connection, 0))
        return fail("half-frame run should stay active until deadline");

    /* The 1000 ms caller wait is truncated to the 25 ms remaining deadline;
     * the virtual clock advances to t=135 and the connection closes. */
    if (CS104_Connection_run(connection, 1000))
        return fail("expired half frame must close the connection");

    if (replay_now() != 135)
        return fail("wait was not truncated to the assembly deadline");

    if (g_delivered != 1)
        return fail("expired frame must not trigger the receive callback");

    if (g_closed != 1 || replay_closed(socket) != 1)
        return fail("deadline expiry must take the normal close path");

    CS104_Connection_destroy(connection);
    replay_free(socket);

    /* Values are real replay results, asserted above. */
    unsigned int expired = g_closed;

    FILE* out = fopen("frame-deadline.txt", "w");
    if (out == NULL)
        return fail("cannot open frame-deadline.txt for writing");

    fprintf(out, "delivered=%u\n", g_delivered);
    fprintf(out, "expired=%u\n", expired);

    if (fclose(out) != 0)
        return fail("cannot write frame-deadline.txt");

    printf("frame-deadline demo: delivered=%u expired=%u\n", g_delivered, expired);
    return 0;
}
