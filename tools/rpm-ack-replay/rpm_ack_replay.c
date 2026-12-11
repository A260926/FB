/**
 * @file
 * @brief Replay ReadPropertyMultiple-ACK service data through the client
 *  side decoders and report what was decoded and how long it took.
 *
 *  Usage: rpm_ack_replay [file ...]
 *  Each file holds raw RPM-ACK service request octets (after the APDU
 *  header). Without arguments a few built-in captures are replayed.
 * @copyright SPDX-License-Identifier: GPL-2.0-or-later WITH GCC-exception-2.0
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bacnet/bacdcode.h"
#include "bacnet/bacapp.h"
#include "bacnet/rp.h"
#include "bacnet/rpm.h"
#include "bacnet/basic/service/h_rpm_a.h"

static unsigned Callback_Ok;
static unsigned Callback_Error;

static void replay_callback(uint32_t device_id, BACNET_READ_PROPERTY_DATA *rp)
{
    (void)device_id;
    if (rp->error_code == ERROR_CODE_SUCCESS) {
        Callback_Ok++;
    } else {
        Callback_Error++;
    }
}

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void replay(const char *name, uint8_t *apdu, size_t apdu_len)
{
    BACNET_READ_ACCESS_DATA *head = calloc(1, sizeof(*head));
    BACNET_READ_ACCESS_DATA *obj;
    BACNET_PROPERTY_REFERENCE *prop;
    BACNET_APPLICATION_DATA_VALUE *value;
    BACNET_READ_PROPERTY_DATA rp_data;
    unsigned objects = 0, properties = 0, values = 0;
    double t0, t1, t2;
    int rc;

    t0 = now_ms();
    rc = rpm_ack_decode_service_request(apdu, (int)apdu_len, head);
    t1 = now_ms();
    memset(&rp_data, 0, sizeof(rp_data));
    Callback_Ok = Callback_Error = 0;
    rpm_ack_object_property_process(
        apdu, (unsigned)apdu_len, 1, &rp_data, replay_callback);
    t2 = now_ms();
    for (obj = head; obj; obj = obj->next) {
        objects++;
        for (prop = obj->listOfProperties; prop; prop = prop->next) {
            properties++;
            for (value = prop->value; value; value = value->next) {
                values++;
            }
        }
    }
    printf(
        "%-28s %7zu octets  decode rc=%-6d objects=%u properties=%u "
        "values=%u  process ok=%u error=%u  decode %.2f ms  process %.2f ms\n",
        name, apdu_len, rc, objects, properties, values, Callback_Ok,
        Callback_Error, t1 - t0, t2 - t1);
    obj = head;
    while (obj) {
        obj = rpm_data_free(obj);
    }
}

/* tiny encoder helpers for the built-in captures */
static size_t put(uint8_t *b, size_t n, const uint8_t *src, size_t len)
{
    memcpy(&b[n], src, len);
    return n + len;
}

static size_t put_object_begin(uint8_t *b, size_t n, unsigned type, unsigned instance)
{
    uint32_t id = ((uint32_t)type << 22) | instance;
    uint8_t h[6] = { 0x0C, id >> 24, id >> 16, id >> 8, id, 0x1E };
    return put(b, n, h, sizeof(h));
}

static size_t put_property_begin(uint8_t *b, size_t n, unsigned property)
{
    uint8_t h[4] = { 0x2A, property >> 8, property, 0x4E };
    return put(b, n, h, sizeof(h));
}

static uint8_t *builtin_object_list(size_t count, size_t *len)
{
    uint8_t *b = malloc(64 + count * 5);
    size_t n = 0, i;
    n = put_object_begin(b, n, OBJECT_DEVICE, 260001);
    n = put_property_begin(b, n, PROP_OBJECT_LIST);
    for (i = 0; i < count; i++) {
        uint32_t id = ((uint32_t)(i % 5) << 22) | (uint32_t)i;
        uint8_t v[5] = { 0xC4, id >> 24, id >> 16, id >> 8, id };
        n = put(b, n, v, sizeof(v));
    }
    b[n++] = 0x4F;
    b[n++] = 0x1F;
    *len = n;
    return b;
}

static uint8_t *builtin_nested(unsigned depth, size_t payload, size_t *len)
{
    uint8_t *b = malloc(64 + depth * 2 + payload * 2);
    size_t n = 0, i;
    n = put_object_begin(b, n, OBJECT_ANALOG_VALUE, 17);
    n = put_property_begin(b, n, 1024);
    for (i = 0; i < depth; i++) {
        b[n++] = (uint8_t)(((i % 15) << 4) | 0x0E);
    }
    for (i = 0; i < payload; i++) {
        b[n++] = 0x21;
        b[n++] = (uint8_t)i;
    }
    for (i = depth; i > 0; i--) {
        b[n++] = (uint8_t)((((i - 1) % 15) << 4) | 0x0F);
    }
    b[n++] = 0x4F;
    b[n++] = 0x1F;
    *len = n;
    return b;
}

static uint8_t *builtin_crossed(size_t *len)
{
    /* [0] [1] value [0] closes before [1] - a damaged capture */
    static const uint8_t body[] = { 0x0E, 0x1E, 0x21, 0x07, 0x0F, 0x1F };
    uint8_t *b = malloc(64);
    size_t n = 0;
    n = put_object_begin(b, n, OBJECT_ANALOG_VALUE, 18);
    n = put_property_begin(b, n, 1025);
    n = put(b, n, body, sizeof(body));
    b[n++] = 0x4F;
    n = put_property_begin(b, n, PROP_OBJECT_NAME);
    b[n++] = 0x75;
    b[n++] = 0x03;
    b[n++] = 0x00;
    b[n++] = 'a';
    b[n++] = 'v';
    b[n++] = 0x4F;
    b[n++] = 0x1F;
    *len = n;
    return b;
}

int main(int argc, char *argv[])
{
    int i;
    size_t len = 0;
    uint8_t *b;

    if (argc > 1) {
        for (i = 1; i < argc; i++) {
            FILE *f = fopen(argv[i], "rb");
            long size;
            if (!f) {
                perror(argv[i]);
                continue;
            }
            fseek(f, 0, SEEK_END);
            size = ftell(f);
            fseek(f, 0, SEEK_SET);
            b = malloc(size > 0 ? (size_t)size : 1);
            len = fread(b, 1, (size_t)size, f);
            fclose(f);
            replay(argv[i], b, len);
            free(b);
        }
        return 0;
    }
    b = builtin_object_list(500, &len);
    replay("object-list x500", b, len);
    free(b);
    b = builtin_object_list(4000, &len);
    replay("object-list x4000", b, len);
    free(b);
    b = builtin_nested(4, 3000, &len);
    replay("nested depth 4", b, len);
    free(b);
    b = builtin_nested(28, 3000, &len);
    replay("nested depth 28", b, len);
    free(b);
    b = builtin_crossed(&len);
    replay("crossed tags", b, len);
    free(b);

    return 0;
}
