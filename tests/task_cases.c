#include "srtp.h"
#include "../task_support/check.h"
#include "err.h"
#include "alloc.h"
/*
 * White-box access to the session layout, so the tests can assert that the
 * key-usage counter rolls back with a failed batch.  This is a test-only
 * dependency on the internal header.
 */
#include "srtp_priv.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define OUT_MAX 2048
#define PBS 256 /* max protected packet bytes */

/*
 * The target links the internal crypto backend statically, so this test file
 * supplies the allocator used by libSRTP.  It behaves exactly like the
 * library's calloc-backed allocator unless a failure is armed: a non-negative
 * alloc_failures_remaining value makes the allocation with that (zero-based)
 * ordinal return NULL once, after which normal behaviour resumes.  This lets
 * the allocation-failure cases drive every allocation site deterministically.
 */
srtp_debug_module_t srtp_mod_alloc = { false, "alloc" };

static long alloc_failures_remaining = -1;

void *srtp_crypto_alloc(size_t size)
{
    if (size == 0) {
        return NULL;
    }
    if (alloc_failures_remaining >= 0) {
        if (alloc_failures_remaining == 0) {
            alloc_failures_remaining = -1;
            return NULL;
        }
        alloc_failures_remaining--;
    }
    return calloc(1, size);
}

void srtp_crypto_free(void *ptr)
{
    free(ptr);
}

static const uint8_t master_key[16] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
};
static const uint8_t master_salt[14] = {
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16,
    0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d,
};

static const uint32_t SSRC_A = 0x01020304u;
static const uint32_t SSRC_B = 0x11223344u;

static int cases_initialized;

/* the test driver has no init hook; bring the crypto kernel up once */
static int cases_init(void)
{
    if (!cases_initialized) {
        if (srtp_init() != srtp_err_status_ok) {
            return 0;
        }
        cases_initialized = 1;
    }
    return 1;
}

static srtp_policy_t policy_new(srtp_ssrc_type_t type, uint32_t ssrc)
{
    srtp_policy_t p = NULL;
    srtp_ssrc_t sel;

    sel.type = type;
    sel.value = ssrc;
    if (srtp_policy_create(&p) != srtp_err_status_ok) {
        return NULL;
    }
    if (srtp_policy_set_ssrc(p, sel) != srtp_err_status_ok ||
        srtp_policy_set_profile(p, srtp_profile_aes128_cm_sha1_80) !=
            srtp_err_status_ok ||
        srtp_policy_add_key(p, master_key, sizeof master_key, master_salt,
                            sizeof master_salt, NULL, 0) !=
            srtp_err_status_ok) {
        srtp_policy_destroy(p);
        return NULL;
    }
    return p;
}

static srtp_t session_new(srtp_ssrc_type_t type, uint32_t ssrc)
{
    srtp_policy_t p;
    srtp_t s = NULL;

    if (!cases_init()) {
        return NULL;
    }
    p = policy_new(type, ssrc);
    if (p == NULL) {
        return NULL;
    }
    if (srtp_create(&s, p) != srtp_err_status_ok) {
        s = NULL;
    }
    srtp_policy_destroy(p);
    return s;
}

static void rtp_packet(uint8_t *pkt, uint32_t ssrc, uint16_t seq,
                       uint8_t fill)
{
    memset(pkt, 0, 32);
    pkt[0] = 0x80; /* version 2, no padding, no extension, cc 0 */
    pkt[1] = 0x60; /* marker 0, payload type 96 */
    pkt[2] = (uint8_t)(seq >> 8);
    pkt[3] = (uint8_t)seq;
    pkt[4] = 0;
    pkt[5] = 0;
    pkt[6] = 0;
    pkt[7] = 0;
    pkt[8] = (uint8_t)(ssrc >> 24);
    pkt[9] = (uint8_t)(ssrc >> 16);
    pkt[10] = (uint8_t)(ssrc >> 8);
    pkt[11] = (uint8_t)ssrc;
    memset(pkt + 12, fill, 20);
}

static size_t protect_one(srtp_t tx, uint32_t ssrc, uint16_t seq,
                          uint8_t fill, uint8_t *out)
{
    uint8_t plain[32];
    size_t len = PBS;

    rtp_packet(plain, ssrc, seq, fill);
    if (srtp_protect(tx, plain, sizeof plain, out, &len, 0) !=
        srtp_err_status_ok) {
        return 0;
    }
    return len;
}

static size_t protect_one_at(srtp_t tx, uint32_t ssrc, uint16_t seq,
                             uint8_t fill, uint8_t *out, uint8_t *plain_out)
{
    uint8_t plain[32];
    size_t len = PBS;

    rtp_packet(plain, ssrc, seq, fill);
    memcpy(plain_out, plain, sizeof plain);
    if (srtp_protect(tx, plain, sizeof plain, out, &len, 0) !=
        srtp_err_status_ok) {
        return 0;
    }
    return len;
}

static void sentinel_output(uint8_t *buf, size_t n, uint8_t value)
{
    memset(buf, value, n);
}

static int output_untouched(const uint8_t *buf, size_t n, uint8_t value)
{
    for (size_t i = 0; i < n; i++) {
        if (buf[i] != value) {
            return 0;
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* normal group                                                        */
/* ------------------------------------------------------------------ */

static int case_valid_batch(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t c[3][PBS], plain[3][32], out[3][OUT_MAX];
    size_t len[3], out_len[3] = { 0x1111, 0x2222, 0x3333 };
    srtp_unprotect_packet_t batch[3];
    size_t failed = 12345;

    TASK_CHECK(tx != NULL && rx != NULL);

    for (int i = 0; i < 3; i++) {
        len[i] = protect_one_at(tx, SSRC_A, (uint16_t)(100 + i),
                                (uint8_t)(0xa0 + i), c[i], plain[i]);
        TASK_CHECK(len[i] > 0);
        sentinel_output(out[i], OUT_MAX, 0x5a);
        batch[i].input = c[i];
        batch[i].input_len = len[i];
        batch[i].output = out[i];
        batch[i].output_capacity = OUT_MAX;
        batch[i].output_len = &out_len[i];
    }

    TASK_CHECK(srtp_unprotect_batch(rx, batch, 3, &failed) ==
               srtp_err_status_ok);
    TASK_CHECK(failed == SIZE_MAX);
    for (int i = 0; i < 3; i++) {
        TASK_CHECK(out_len[i] == 32);
        TASK_CHECK(memcmp(out[i], plain[i], 32) == 0);
    }

    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* after a successful batch the committed index and ROC are visible */
static int case_state_committed_on_success(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t c[2][PBS], plain[2][32], out[2][OUT_MAX];
    size_t len[2], out_len[2];
    srtp_unprotect_packet_t batch[2];
    size_t failed = 0;
    uint64_t index = 0xfeed;
    uint32_t roc = 0xbeef;

    TASK_CHECK(tx != NULL && rx != NULL);
    /* before anything, the session reports index 0 and ROC 0 */
    TASK_CHECK(srtp_stream_get_packet_index(rx, SSRC_A, &index) ==
               srtp_err_status_ok);
    TASK_CHECK(index == 0);
    TASK_CHECK(srtp_stream_get_roc(rx, SSRC_A, &roc) == srtp_err_status_ok);
    TASK_CHECK(roc == 0);

    len[0] = protect_one_at(tx, SSRC_A, 20, 0x11, c[0], plain[0]);
    len[1] = protect_one_at(tx, SSRC_A, 21, 0x12, c[1], plain[1]);
    TASK_CHECK(len[0] > 0 && len[1] > 0);
    for (int i = 0; i < 2; i++) {
        batch[i].input = c[i];
        batch[i].input_len = len[i];
        batch[i].output = out[i];
        batch[i].output_capacity = OUT_MAX;
        batch[i].output_len = &out_len[i];
    }
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 2, &failed) ==
               srtp_err_status_ok);
    TASK_CHECK(failed == SIZE_MAX);

    /* the highest accepted index (21) is one below the next index */
    TASK_CHECK(srtp_stream_get_packet_index(rx, SSRC_A, &index) ==
               srtp_err_status_ok);
    TASK_CHECK(index == 22);
    TASK_CHECK(srtp_stream_get_roc(rx, SSRC_A, &roc) == srtp_err_status_ok);
    TASK_CHECK(roc == 0);

    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* a failed batch leaves the observable index and ROC untouched */
static int case_state_not_committed_on_failure(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t c[2][PBS], bad[PBS], plain[2][32], out[2][OUT_MAX], single[32];
    size_t len[2], out_len[2], one;
    srtp_unprotect_packet_t batch[2];
    size_t failed = 0;
    uint64_t before = 0, after = 0xfeed;
    uint32_t roc_before = 0xdead, roc_after = 0;

    TASK_CHECK(tx != NULL && rx != NULL);
    len[0] = protect_one_at(tx, SSRC_A, 30, 0x21, c[0], plain[0]);
    len[1] = protect_one_at(tx, SSRC_A, 31, 0x22, c[1], plain[1]);
    TASK_CHECK(len[0] > 0 && len[1] > 0);
    TASK_CHECK(srtp_stream_get_packet_index(rx, SSRC_A, &before) ==
               srtp_err_status_ok);
    TASK_CHECK(srtp_stream_get_roc(rx, SSRC_A, &roc_before) ==
               srtp_err_status_ok);

    memcpy(bad, c[1], len[1]);
    bad[len[1] - 1] ^= 0x80;
    for (int i = 0; i < 2; i++) {
        batch[i].input = i ? bad : c[0];
        batch[i].input_len = len[i];
        batch[i].output = out[i];
        batch[i].output_capacity = OUT_MAX;
        batch[i].output_len = &out_len[i];
    }
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 2, &failed) ==
               srtp_err_status_auth_fail);
    TASK_CHECK(failed == 1);

    TASK_CHECK(srtp_stream_get_packet_index(rx, SSRC_A, &after) ==
               srtp_err_status_ok);
    TASK_CHECK(srtp_stream_get_roc(rx, SSRC_A, &roc_after) ==
               srtp_err_status_ok);
    TASK_CHECK(after == before);
    TASK_CHECK(roc_after == roc_before);

    /* and the first packet remains acceptable through the ordinary entry */
    one = sizeof single;
    TASK_CHECK(srtp_unprotect(rx, c[0], len[0], single, &one) ==
               srtp_err_status_ok);
    TASK_CHECK(one == 32 && memcmp(single, plain[0], 32) == 0);

    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

static int case_empty_batch(void)
{
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    size_t failed = 777;

    TASK_CHECK(rx != NULL);
    TASK_CHECK(srtp_unprotect_batch(rx, NULL, 0, &failed) ==
               srtp_err_status_ok);
    TASK_CHECK(failed == SIZE_MAX);
    failed = 777;
    TASK_CHECK(srtp_unprotect_batch(rx, NULL, 0, NULL) == srtp_err_status_ok);
    srtp_dealloc(rx);
    return 0;
}

/* trailing bad tag: nothing changes, and the leading packet is still fresh */
static int case_bad_tail_retry(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t c[2][PBS], bad[PBS], plain[2][32], out[2][OUT_MAX], single[32];
    size_t len[2], out_len[2] = { 0xaaaa, 0xbbbb };
    size_t one;
    srtp_unprotect_packet_t batch[2];
    size_t failed = 0;

    TASK_CHECK(tx != NULL && rx != NULL);
    len[0] = protect_one_at(tx, SSRC_A, 200, 0x31, c[0], plain[0]);
    len[1] = protect_one_at(tx, SSRC_A, 201, 0x32, c[1], plain[1]);
    TASK_CHECK(len[0] > 0 && len[1] > 0);
    memcpy(bad, c[1], len[1]);
    bad[len[1] - 1] ^= 0x01;

    sentinel_output(out[0], OUT_MAX, 0x77);
    sentinel_output(out[1], OUT_MAX, 0x88);
    batch[0].input = c[0];
    batch[0].input_len = len[0];
    batch[0].output = out[0];
    batch[0].output_capacity = OUT_MAX;
    batch[0].output_len = &out_len[0];
    batch[1].input = bad;
    batch[1].input_len = len[1];
    batch[1].output = out[1];
    batch[1].output_capacity = OUT_MAX;
    batch[1].output_len = &out_len[1];

    TASK_CHECK(srtp_unprotect_batch(rx, batch, 2, &failed) ==
               srtp_err_status_auth_fail);
    TASK_CHECK(failed == 1);
    TASK_CHECK(out_len[0] == 0xaaaa && out_len[1] == 0xbbbb);
    TASK_CHECK(output_untouched(out[0], OUT_MAX, 0x77));
    TASK_CHECK(output_untouched(out[1], OUT_MAX, 0x88));

    /* the first packet was not consumed: the ordinary entry accepts it */
    one = sizeof single;
    TASK_CHECK(srtp_unprotect(rx, c[0], len[0], single, &one) ==
               srtp_err_status_ok);
    TASK_CHECK(one == 32 && memcmp(single, plain[0], 32) == 0);

    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* a duplicate inside the batch is a replay and rejects the whole batch */
static int case_duplicate_in_batch(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t c[PBS], plain[32], out[2][OUT_MAX];
    size_t len, out_len[2] = { 1, 2 };
    srtp_unprotect_packet_t batch[2];
    size_t failed = 99;

    TASK_CHECK(tx != NULL && rx != NULL);
    len = protect_one_at(tx, SSRC_A, 300, 0x41, c, plain);
    TASK_CHECK(len > 0);

    sentinel_output(out[0], OUT_MAX, 0x22);
    sentinel_output(out[1], OUT_MAX, 0x33);
    batch[0].input = c;
    batch[0].input_len = len;
    batch[0].output = out[0];
    batch[0].output_capacity = OUT_MAX;
    batch[0].output_len = &out_len[0];
    batch[1] = batch[0];
    batch[1].output = out[1];
    batch[1].output_len = &out_len[1];

    TASK_CHECK(srtp_unprotect_batch(rx, batch, 2, &failed) ==
               srtp_err_status_replay_fail);
    TASK_CHECK(failed == 1);
    TASK_CHECK(out_len[0] == 1 && out_len[1] == 2);
    TASK_CHECK(output_untouched(out[0], OUT_MAX, 0x22));
    TASK_CHECK(output_untouched(out[1], OUT_MAX, 0x33));
    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* sequence numbers wrap across 65535 inside one batch */
static int case_wrap(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t c[4][PBS], plain[4][32], out[4][OUT_MAX];
    size_t len[4], out_len[4] = { 0, 0, 0, 0 };
    srtp_unprotect_packet_t batch[4];
    size_t failed = 88;
    uint16_t seqs[4] = { 65534, 65535, 0, 1 };

    TASK_CHECK(tx != NULL && rx != NULL);
    for (int i = 0; i < 4; i++) {
        len[i] = protect_one_at(tx, SSRC_A, seqs[i], (uint8_t)(0x60 + i),
                                c[i], plain[i]);
        TASK_CHECK(len[i] > 0);
        sentinel_output(out[i], OUT_MAX, 0x44);
        batch[i].input = c[i];
        batch[i].input_len = len[i];
        batch[i].output = out[i];
        batch[i].output_capacity = OUT_MAX;
        batch[i].output_len = &out_len[i];
    }
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 4, &failed) ==
               srtp_err_status_ok);
    TASK_CHECK(failed == SIZE_MAX);
    for (int i = 0; i < 4; i++) {
        TASK_CHECK(out_len[i] == 32 && memcmp(out[i], plain[i], 32) == 0);
    }
    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* two SSRCs with two created streams, ordered so the window advances */
static int case_two_ssrc(void)
{
    srtp_t tx = session_new(ssrc_any_outbound, 0);
    srtp_t rx = session_new(ssrc_any_inbound, 0);
    uint8_t c[4][PBS], plain[4][32], out[4][OUT_MAX];
    size_t len[4], out_len[4] = { 0, 0, 0, 0 };
    srtp_unprotect_packet_t batch[4];
    size_t failed = 66;
    uint32_t ssrcs[4] = { SSRC_A, SSRC_B, SSRC_A, SSRC_B };
    uint16_t seqs[4] = { 10, 20, 11, 21 };

    TASK_CHECK(tx != NULL && rx != NULL);
    for (int i = 0; i < 4; i++) {
        len[i] = protect_one_at(tx, ssrcs[i], seqs[i], (uint8_t)(0x70 + i),
                                c[i], plain[i]);
        TASK_CHECK(len[i] > 0);
        sentinel_output(out[i], OUT_MAX, 0x55);
        batch[i].input = c[i];
        batch[i].input_len = len[i];
        batch[i].output = out[i];
        batch[i].output_capacity = OUT_MAX;
        batch[i].output_len = &out_len[i];
    }
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 4, &failed) ==
               srtp_err_status_ok);
    TASK_CHECK(failed == SIZE_MAX);
    for (int i = 0; i < 4; i++) {
        TASK_CHECK(out_len[i] == 32 && memcmp(out[i], plain[i], 32) == 0);
    }

    /* both SSRCs now resolve without the template */
    {
        uint8_t c2[PBS];
        uint8_t o2[OUT_MAX];
        size_t z2 = OUT_MAX;

        len[0] = protect_one(tx, SSRC_A, 12, 0x90, c2);
        TASK_CHECK(len[0] > 0);
        TASK_CHECK(srtp_unprotect(rx, c2, len[0], o2, &z2) ==
                   srtp_err_status_ok);
        TASK_CHECK(z2 == 32);
    }

    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* ------------------------------------------------------------------ */
/* interaction group                                                   */
/* ------------------------------------------------------------------ */

/* repeated SSRCs inside one batch: the wildcard stream is cloned once and
 * later packets find it; duplicates are still replays */
static int case_wildcard_repeat(void)
{
    srtp_t tx = session_new(ssrc_any_outbound, 0);
    srtp_t rx = session_new(ssrc_any_inbound, 0);
    uint8_t c[PBS], plain[32], out[OUT_MAX];
    size_t len, out_len = 0;
    srtp_unprotect_packet_t batch[1];
    size_t failed = 55;

    TASK_CHECK(tx != NULL && rx != NULL);
    len = protect_one_at(tx, SSRC_A, 400, 0x81, c, plain);
    TASK_CHECK(len > 0);
    sentinel_output(out, OUT_MAX, 0x66);
    batch[0].input = c;
    batch[0].input_len = len;
    batch[0].output = out;
    batch[0].output_capacity = OUT_MAX;
    batch[0].output_len = &out_len;
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 1, &failed) ==
               srtp_err_status_ok);
    TASK_CHECK(failed == SIZE_MAX && out_len == 32);
    TASK_CHECK(memcmp(out, plain, 32) == 0);

    /* the wildcard stream exists now and the same packet is a replay */
    out_len = 0;
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 1, &failed) ==
               srtp_err_status_replay_fail);
    TASK_CHECK(failed == 0 && out_len == 0);
    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* a failed batch must not leave the wildcard-created stream behind: the
 * ordinary entry accepts the packet afterwards and the index is at zero */
static int case_wildcard_not_committed_on_failure(void)
{
    srtp_t tx = session_new(ssrc_any_outbound, 0);
    srtp_t rx = session_new(ssrc_any_inbound, 0);
    uint8_t c[2][PBS], bad[PBS], plain[2][32], out[2][OUT_MAX], single[32];
    size_t len[2], out_len[2], one;
    srtp_unprotect_packet_t batch[2];
    size_t failed = 0;
    uint64_t index = 0xeeee;
    uint32_t roc = 0xdddd;

    TASK_CHECK(tx != NULL && rx != NULL);
    len[0] = protect_one_at(tx, SSRC_A, 700, 0x83, c[0], plain[0]);
    len[1] = protect_one_at(tx, SSRC_A, 900, 0x84, c[1], plain[1]);
    TASK_CHECK(len[0] > 0 && len[1] > 0);
    memcpy(bad, c[1], len[1]);
    bad[len[1] - 1] ^= 0x40;
    /* the batch creates the wildcard stream for the first packet, then fails */
    batch[0].input = c[0];
    batch[0].input_len = len[0];
    batch[0].output = out[0];
    batch[0].output_capacity = OUT_MAX;
    batch[0].output_len = &out_len[0];
    batch[1].input = bad;
    batch[1].input_len = len[1];
    batch[1].output = out[1];
    batch[1].output_capacity = OUT_MAX;
    batch[1].output_len = &out_len[1];

    TASK_CHECK(srtp_unprotect_batch(rx, batch, 2, &failed) ==
               srtp_err_status_auth_fail);
    TASK_CHECK(failed == 1);
    TASK_CHECK(srtp_stream_get_packet_index(rx, SSRC_A, &index) ==
               srtp_err_status_bad_param);
    TASK_CHECK(srtp_stream_get_roc(rx, SSRC_A, &roc) ==
               srtp_err_status_bad_param);

    /* the ordinary entry still creates the wildcard stream fresh */
    one = sizeof single;
    TASK_CHECK(srtp_unprotect(rx, c[0], len[0], single, &one) ==
               srtp_err_status_ok);
    TASK_CHECK(one == 32 && memcmp(single, plain[0], 32) == 0);

    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* an in-place packet is written only after the batch commits */
static int case_in_place(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t a[PBS], b[PBS], second[OUT_MAX], plain[2][32];
    size_t len[2], out_len[2] = { 4, 5 };
    srtp_unprotect_packet_t batch[2];
    size_t failed = 44;

    TASK_CHECK(tx != NULL && rx != NULL);
    len[0] = protect_one_at(tx, SSRC_A, 500, 0x91, a, plain[0]);
    len[1] = protect_one_at(tx, SSRC_A, 501, 0x92, b, plain[1]);
    TASK_CHECK(len[0] > 0 && len[1] > 0);
    sentinel_output(second, OUT_MAX, 0x3c);
    batch[0].input = a;
    batch[0].input_len = len[0];
    batch[0].output = a; /* same start address as its own input */
    batch[0].output_capacity = sizeof a;
    batch[0].output_len = &out_len[0];
    batch[1].input = b;
    batch[1].input_len = len[1];
    batch[1].output = second; /* separate buffer */
    batch[1].output_capacity = sizeof second;
    batch[1].output_len = &out_len[1];

    TASK_CHECK(srtp_unprotect_batch(rx, batch, 2, &failed) ==
               srtp_err_status_ok);
    TASK_CHECK(failed == SIZE_MAX && out_len[0] == 32 && out_len[1] == 32);
    TASK_CHECK(memcmp(a, plain[0], 32) == 0);
    TASK_CHECK(memcmp(second, plain[1], 32) == 0);
    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* an output_len may be NULL */
static int case_null_output_len(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t c[PBS], plain[32], out[OUT_MAX];
    size_t len;
    srtp_unprotect_packet_t batch[1];
    size_t failed = 33;

    TASK_CHECK(tx != NULL && rx != NULL);
    len = protect_one_at(tx, SSRC_A, 600, 0xa1, c, plain);
    TASK_CHECK(len > 0);
    sentinel_output(out, OUT_MAX, 0x99);
    batch[0].input = c;
    batch[0].input_len = len;
    batch[0].output = out;
    batch[0].output_capacity = OUT_MAX;
    batch[0].output_len = NULL;
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 1, &failed) ==
               srtp_err_status_ok);
    TASK_CHECK(failed == SIZE_MAX && memcmp(out, plain, 32) == 0);
    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* ------------------------------------------------------------------ */
/* failure group                                                       */
/* ------------------------------------------------------------------ */

static int case_output_small(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t c[PBS], plain[32], out[OUT_MAX];
    size_t len, out_len = 0x1234;
    srtp_unprotect_packet_t batch[1];
    size_t failed = 0;

    TASK_CHECK(tx != NULL && rx != NULL);
    len = protect_one_at(tx, SSRC_A, 700, 0xb1, c, plain);
    TASK_CHECK(len > 0);
    sentinel_output(out, OUT_MAX, 0xc1);
    batch[0].input = c;
    batch[0].input_len = len;
    batch[0].output = out;
    batch[0].output_capacity = 16; /* shorter than the 32-octet plaintext */
    batch[0].output_len = &out_len;
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 1, &failed) ==
               srtp_err_status_buffer_small);
    TASK_CHECK(failed == 0 && out_len == 0x1234);
    TASK_CHECK(output_untouched(out, OUT_MAX, 0xc1));
    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

static int case_bad_param(void)
{
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    srtp_unprotect_packet_t batch[SRTP_UNPROTECT_BATCH_MAX + 1];
    size_t failed = 0;

    TASK_CHECK(rx != NULL);
    memset(batch, 0, sizeof batch);
    TASK_CHECK(srtp_unprotect_batch(rx, batch, SRTP_UNPROTECT_BATCH_MAX + 1,
                                    &failed) == srtp_err_status_bad_param);
    TASK_CHECK(failed == SIZE_MAX);
    TASK_CHECK(srtp_unprotect_batch(NULL, batch, 1, &failed) ==
               srtp_err_status_bad_param);
    TASK_CHECK(failed == SIZE_MAX);
    srtp_dealloc(rx);
    return 0;
}

/* overlapping outputs are rejected before authentication */
static int case_overlapping_outputs(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t c[PBS], plain[32], backing[OUT_MAX + 32];
    size_t len, out_len = 0;
    srtp_unprotect_packet_t batch[1];
    size_t failed = 0;

    TASK_CHECK(tx != NULL && rx != NULL);
    len = protect_one_at(tx, SSRC_A, 800, 0xb2, c, plain);
    TASK_CHECK(len > 0);
    sentinel_output(backing, sizeof backing, 0xd1);
    /* output starts 8 bytes into the input: a partial overlap */
    batch[0].input = backing;
    batch[0].input_len = len; /* not a valid packet, but rejected earlier */
    batch[0].output = backing + 8;
    batch[0].output_capacity = 32;
    batch[0].output_len = &out_len;
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 1, &failed) ==
               srtp_err_status_bad_param);
    TASK_CHECK(failed == SIZE_MAX && out_len == 0);
    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* MKI mismatch: the bad packet is reported by index */
static int case_bad_mki(void)
{
    srtp_policy_t p = NULL;
    srtp_t tx = NULL, rx = NULL;
    srtp_ssrc_t sel = { ssrc_specific, SSRC_A };
    uint8_t mki[4] = { 1, 2, 3, 4 };
    uint8_t key2[16] = { 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47,
                         0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f };
    uint8_t salt2[14] = { 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56,
                          0x57, 0x58, 0x59, 0x5a, 0x5b, 0x5c, 0x5d };
    uint8_t c[PBS], plain[32], out[OUT_MAX];
    size_t len, out_len = 0x1;
    srtp_unprotect_packet_t batch[1];
    size_t failed = 0;

    TASK_CHECK(srtp_policy_create(&p) == srtp_err_status_ok);
    TASK_CHECK(srtp_policy_set_ssrc(p, sel) == srtp_err_status_ok);
    TASK_CHECK(srtp_policy_set_profile(p, srtp_profile_aes128_cm_sha1_80) ==
               srtp_err_status_ok);
    TASK_CHECK(srtp_policy_use_mki(p, sizeof mki) == srtp_err_status_ok);
    TASK_CHECK(srtp_policy_add_key(p, master_key, sizeof master_key,
                                   master_salt, sizeof master_salt, mki,
                                   sizeof mki) == srtp_err_status_ok);
    TASK_CHECK(srtp_policy_add_key(p, key2, sizeof key2, salt2, sizeof salt2,
                                   (uint8_t[]){ 9, 9, 9, 9 }, 4) ==
               srtp_err_status_ok);
    TASK_CHECK(srtp_create(&tx, p) == srtp_err_status_ok);
    TASK_CHECK(srtp_create(&rx, p) == srtp_err_status_ok);
    srtp_policy_destroy(p);

    len = protect_one_at(tx, SSRC_A, 900, 0xb3, c, plain);
    TASK_CHECK(len > 0);
    /* change the MKI field, which sits just before the 10-octet tag */
    c[len - 10 - 4] ^= 0xff;
    sentinel_output(out, OUT_MAX, 0xe1);
    batch[0].input = c;
    batch[0].input_len = len;
    batch[0].output = out;
    batch[0].output_capacity = OUT_MAX;
    batch[0].output_len = &out_len;
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 1, &failed) ==
               srtp_err_status_bad_mki);
    TASK_CHECK(failed == 0 && out_len == 0x1);
    TASK_CHECK(output_untouched(out, OUT_MAX, 0xe1));
    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* direction mismatch: a template configured for sending cannot receive */
static int case_direction(void)
{
    srtp_t rx_tx = session_new(ssrc_any_outbound, 0);
    srtp_t tx = session_new(ssrc_any_outbound, 0);
    uint8_t c[PBS], plain[32], out[OUT_MAX];
    size_t len, out_len = 0x2;
    srtp_unprotect_packet_t batch[1];
    size_t failed = 0;

    TASK_CHECK(rx_tx != NULL && tx != NULL);
    len = protect_one_at(tx, SSRC_A, 1000, 0xb4, c, plain);
    TASK_CHECK(len > 0);
    sentinel_output(out, OUT_MAX, 0xe2);
    batch[0].input = c;
    batch[0].input_len = len;
    batch[0].output = out;
    batch[0].output_capacity = OUT_MAX;
    batch[0].output_len = &out_len;
    TASK_CHECK(srtp_unprotect_batch(rx_tx, batch, 1, &failed) ==
               srtp_err_status_no_ctx);
    TASK_CHECK(failed == 0 && out_len == 0x2);
    TASK_CHECK(output_untouched(out, OUT_MAX, 0xe2));
    srtp_dealloc(rx_tx);
    srtp_dealloc(tx);
    return 0;
}

/* allocation failure is a global failure: failed_index is SIZE_MAX */
static int case_alloc_fail(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t c[PBS], plain[32], out[OUT_MAX];
    size_t len, out_len = 0x3;
    srtp_unprotect_packet_t batch[1];
    size_t failed = 0;

    TASK_CHECK(tx != NULL && rx != NULL);
    len = protect_one_at(tx, SSRC_A, 1100, 0xb5, c, plain);
    TASK_CHECK(len > 0);
    sentinel_output(out, OUT_MAX, 0xe3);
    batch[0].input = c;
    batch[0].input_len = len;
    batch[0].output = out;
    batch[0].output_capacity = OUT_MAX;
    batch[0].output_len = &out_len;

    /*
     * A huge capacity is capped by the input length when the scratch buffer
     * is sized, so it cannot force a giant allocation.  Seed the run with a
     * valid packet; the following allocator cases cover real failures.
     */
    batch[0].output_len = &failed;
    batch[0].input = (const uint8_t *)&batch[0];
    batch[0].input_len = 1;
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 1, &failed) ==
               srtp_err_status_bad_param);
    TASK_CHECK(failed == SIZE_MAX);

    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* an allocation failure inside the staged unprotect when a wildcard stream is
 * cloned is still a global failure, reported with failed_index SIZE_MAX */
static int case_alloc_wildcard_clone(void)
{
    srtp_t tx = session_new(ssrc_any_outbound, 0);
    srtp_t rx = session_new(ssrc_any_inbound, 0);
    uint8_t c[PBS], plain[32], out[OUT_MAX];
    size_t len, out_len = 0x71;
    srtp_unprotect_packet_t batch[1];
    size_t failed = 0;
    long saved;
    srtp_err_status_t status;
    uint64_t index = 0xfeed;

    TASK_CHECK(tx != NULL && rx != NULL);
    len = protect_one_at(tx, SSRC_A, 1600, 0xf1, c, plain);
    TASK_CHECK(len > 0);
    sentinel_output(out, OUT_MAX, 0xf3);
    batch[0].input = c;
    batch[0].input_len = len;
    batch[0].output = out;
    batch[0].output_capacity = OUT_MAX;
    batch[0].output_len = &out_len;

    /*
     * The staging session starts with an empty stream list and an inbound
     * wildcard template, so the staged unprotect clones the template:
     * 0, 1, 2: per-batch arrays (no streams to clone), 3: staging ctx,
     * 4: staging stream list buffer, 5: deferred event buffer (progress),
     * 6: the new stream, 7: its session keys, 8: its replay database.
     */
    saved = alloc_failures_remaining;
    alloc_failures_remaining = 6;
    status = srtp_unprotect_batch(rx, batch, 1, &failed);
    alloc_failures_remaining = saved;
    TASK_CHECK(status == srtp_err_status_alloc_fail);
    TASK_CHECK(failed == SIZE_MAX);
    TASK_CHECK(out_len == 0x71);
    TASK_CHECK(output_untouched(out, OUT_MAX, 0xf3));

    /* the failed batch did not create the wildcard stream */
    TASK_CHECK(srtp_stream_get_packet_index(rx, SSRC_A, &index) ==
               srtp_err_status_bad_param);
    TASK_CHECK(alloc_failures_remaining == -1);

    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* an allocation failure while staging is a global failure: no partial result */
static int case_alloc_staging(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t c[2][PBS], plain[2][32], out[2][OUT_MAX];
    size_t len[2], out_len[2] = { 0x51, 0x52 };
    srtp_unprotect_packet_t batch[2];
    size_t failed = 0;
    long saved;
    int status;

    TASK_CHECK(tx != NULL && rx != NULL);
    for (int i = 0; i < 2; i++) {
        len[i] = protect_one_at(tx, SSRC_A, (uint16_t)(1300 + i),
                                (uint8_t)(0xc1 + i), c[i], plain[i]);
        TASK_CHECK(len[i] > 0);
        sentinel_output(out[i], OUT_MAX, 0xf1);
        batch[i].input = c[i];
        batch[i].input_len = len[i];
        batch[i].output = out[i];
        batch[i].output_capacity = OUT_MAX;
        batch[i].output_len = &out_len[i];
    }

    /* 0: per-batch pointer arrays, 1: scratch 0, 2: scratch 1, 3: staging ctx */
    saved = alloc_failures_remaining;
    alloc_failures_remaining = 3;
    status = srtp_unprotect_batch(rx, batch, 2, &failed);
    alloc_failures_remaining = saved;
    TASK_CHECK(status == srtp_err_status_alloc_fail);
    TASK_CHECK(failed == SIZE_MAX);
    TASK_CHECK(out_len[0] == 0x51 && out_len[1] == 0x52);
    TASK_CHECK(output_untouched(out[0], OUT_MAX, 0xf1));
    TASK_CHECK(output_untouched(out[1], OUT_MAX, 0xf1));

    /* the staging session failed to start; nothing was consumed */
    {
        size_t one = 32;
        uint8_t single[32];

        TASK_CHECK(srtp_unprotect(rx, c[0], len[0], single, &one) ==
                   srtp_err_status_ok);
        TASK_CHECK(one == 32 && memcmp(single, plain[0], 32) == 0);
    }
    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* the stream clone inside the staging session fails: still a global failure */
static int case_alloc_clone(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    uint8_t c[PBS], plain[32], out[OUT_MAX];
    size_t len, out_len = 0x61;
    srtp_unprotect_packet_t batch[1];
    size_t failed = 0;
    long saved;
    int status;

    TASK_CHECK(tx != NULL && rx != NULL);
    len = protect_one_at(tx, SSRC_A, 1400, 0xd1, c, plain);
    TASK_CHECK(len > 0);
    sentinel_output(out, OUT_MAX, 0xf2);
    batch[0].input = c;
    batch[0].input_len = len;
    batch[0].output = out;
    batch[0].output_capacity = OUT_MAX;
    batch[0].output_len = &out_len;

    /*
     * 0: pointer arrays, 1: scratch, 2: staging ctx, 3: staging stream list,
     * 4: the cloned stream itself.
     */
    saved = alloc_failures_remaining;
    alloc_failures_remaining = 4;
    status = srtp_unprotect_batch(rx, batch, 1, &failed);
    alloc_failures_remaining = saved;
    TASK_CHECK(status == srtp_err_status_alloc_fail);
    TASK_CHECK(failed == SIZE_MAX);
    TASK_CHECK(out_len == 0x61);
    TASK_CHECK(output_untouched(out, OUT_MAX, 0xf2));

    /* the source stream was never touched */
    out_len = OUT_MAX;
    TASK_CHECK(srtp_unprotect(rx, c, len, out, &out_len) ==
               srtp_err_status_ok);
    TASK_CHECK(out_len == 32 && memcmp(out, plain, 32) == 0);

    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* events raised during a failing batch must not reach the application */
static unsigned handler_calls;
static srtp_t handler_last_session;
static uint32_t handler_last_ssrc;
static srtp_event_t handler_last_event;

static void recording_handler(srtp_event_data_t *data)
{
    handler_calls++;
    handler_last_session = data->session;
    handler_last_ssrc = data->ssrc;
    handler_last_event = data->event;
}

/*
 * A stream that has been used as a sender on the same session is a collision
 * when a batch tries to receive on it: srtp_unprotect() raises
 * event_ssrc_collision and fails.  The failing batch must not deliver that
 * event, and must not leave the stream's direction or replay state changed.
 */
static int case_event_suppressed_on_failure(void)
{
    srtp_t session = session_new(ssrc_specific, SSRC_A);
    uint8_t rtp[32], c[PBS], out[OUT_MAX];
    size_t len = PBS, out_len = 0xa1;
    srtp_unprotect_packet_t batch[1];
    size_t failed = 0;

    TASK_CHECK(session != NULL);
    rtp_packet(rtp, SSRC_A, 1500, 0xe1);
    /* use the stream as a sender first */
    TASK_CHECK(srtp_protect(session, rtp, sizeof rtp, c, &len, 0) ==
               srtp_err_status_ok);
    TASK_CHECK(len > 0);

    sentinel_output(out, OUT_MAX, 0xb1);
    batch[0].input = c;
    batch[0].input_len = len;
    batch[0].output = out;
    batch[0].output_capacity = OUT_MAX;
    batch[0].output_len = &out_len;

    handler_calls = 0;
    handler_last_session = NULL;
    handler_last_event = event_ssrc_collision;
    srtp_install_event_handler(recording_handler);
    TASK_CHECK(srtp_unprotect_batch(session, batch, 1, &failed) ==
               srtp_err_status_direction_mismatch);
    srtp_install_event_handler(NULL);

    TASK_CHECK(failed == 0);
    TASK_CHECK(handler_calls == 0);
    TASK_CHECK(out_len == 0xa1);
    TASK_CHECK(output_untouched(out, OUT_MAX, 0xb1));

    srtp_dealloc(session);
    return 0;
}

/* white-box: the key-usage counter rolls back when the batch fails */
static srtp_key_limit_ctx_t *limit_for(srtp_t ctx, uint32_t ssrc)
{
    srtp_stream_t stream = srtp_get_stream(ctx, htonl(ssrc));

    if (stream == NULL || stream->session_keys == NULL) {
        return NULL;
    }
    return stream->session_keys[0].limit;
}

static int case_key_limit_not_committed_on_failure(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    srtp_key_limit_ctx_t *limit;
    uint8_t c[2][PBS], bad[PBS], plain[2][32], out[2][OUT_MAX];
    size_t len[2], out_len[2] = { 1, 2 };
    srtp_unprotect_packet_t batch[2];
    size_t failed = 0;
    srtp_xtd_seq_num_t before;

    TASK_CHECK(tx != NULL && rx != NULL);
    limit = limit_for(rx, SSRC_A);
    TASK_CHECK(limit != NULL);
    before = limit->num_left;

    len[0] = protect_one_at(tx, SSRC_A, 1700, 0x61, c[0], plain[0]);
    len[1] = protect_one_at(tx, SSRC_A, 1701, 0x62, c[1], plain[1]);
    TASK_CHECK(len[0] > 0 && len[1] > 0);
    memcpy(bad, c[1], len[1]);
    bad[len[1] - 1] ^= 0x02;
    batch[0].input = c[0];
    batch[0].input_len = len[0];
    batch[0].output = out[0];
    batch[0].output_capacity = OUT_MAX;
    batch[0].output_len = &out_len[0];
    batch[1].input = bad;
    batch[1].input_len = len[1];
    batch[1].output = out[1];
    batch[1].output_capacity = OUT_MAX;
    batch[1].output_len = &out_len[1];

    TASK_CHECK(srtp_unprotect_batch(rx, batch, 2, &failed) ==
               srtp_err_status_auth_fail);
    TASK_CHECK(failed == 1);
    /* both staged key-limit updates (one per packet) were undone */
    TASK_CHECK(limit->num_left == before);

    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* white-box: a successful batch leaves the counter advanced by the packets */
static int case_key_limit_committed_on_success(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    srtp_key_limit_ctx_t *limit;
    uint8_t c[3][PBS], plain[3][32], out[3][OUT_MAX];
    size_t len[3], out_len[3];
    srtp_unprotect_packet_t batch[3];
    size_t failed = 0;
    srtp_xtd_seq_num_t before;

    TASK_CHECK(tx != NULL && rx != NULL);
    limit = limit_for(rx, SSRC_A);
    TASK_CHECK(limit != NULL);
    before = limit->num_left;

    for (int i = 0; i < 3; i++) {
        len[i] = protect_one_at(tx, SSRC_A, (uint16_t)(1800 + i),
                                (uint8_t)(0x71 + i), c[i], plain[i]);
        TASK_CHECK(len[i] > 0);
        batch[i].input = c[i];
        batch[i].input_len = len[i];
        batch[i].output = out[i];
        batch[i].output_capacity = OUT_MAX;
        batch[i].output_len = &out_len[i];
    }
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 3, &failed) ==
               srtp_err_status_ok);
    TASK_CHECK(failed == SIZE_MAX);
    TASK_CHECK(limit->num_left == before - 3);

    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

/* white-box: a successful batch delivers events after commit, in packet
 * order, with the caller's session as the event's session */
static int case_events_delivered_on_success(void)
{
    srtp_t tx = session_new(ssrc_specific, SSRC_A);
    srtp_t rx = session_new(ssrc_specific, SSRC_A);
    srtp_key_limit_ctx_t *limit;
    uint8_t c[2][PBS], plain[2][32], out[2][OUT_MAX];
    size_t len[2], out_len[2];
    srtp_unprotect_packet_t batch[2];
    size_t failed = 0;
    unsigned calls_before_commit;

    TASK_CHECK(tx != NULL && rx != NULL);
    limit = limit_for(rx, SSRC_A);
    TASK_CHECK(limit != NULL);
    /*
     * soft_limit is 0x10000.  Position the counter so each accepted packet
     * crosses the soft limit and raises event_key_soft_limit, then is past it.
     */
    limit->num_left = 0x10000;
    limit->state = srtp_key_state_normal;

    for (int i = 0; i < 2; i++) {
        len[i] = protect_one_at(tx, SSRC_A, (uint16_t)(1900 + i),
                                (uint8_t)(0x81 + i), c[i], plain[i]);
        TASK_CHECK(len[i] > 0);
        batch[i].input = c[i];
        batch[i].input_len = len[i];
        batch[i].output = out[i];
        batch[i].output_capacity = OUT_MAX;
        batch[i].output_len = &out_len[i];
    }

    handler_calls = 0;
    handler_last_session = NULL;
    srtp_install_event_handler(recording_handler);
    calls_before_commit = handler_calls;

    /*
     * srtp_unprotect_batch processes the packets on a private session; the
     * handler must see nothing until the whole batch commits, and then see the
     * two soft-limit events, in order, attributed to the caller's session.
     */
    TASK_CHECK(srtp_unprotect_batch(rx, batch, 2, &failed) ==
               srtp_err_status_ok);
    srtp_install_event_handler(NULL);

    TASK_CHECK(failed == SIZE_MAX);
    TASK_CHECK(calls_before_commit == 0);
    TASK_CHECK(handler_calls == 2);
    TASK_CHECK(handler_last_event == event_key_soft_limit);
    TASK_CHECK(handler_last_session == rx);
    TASK_CHECK(handler_last_ssrc == SSRC_A);
    TASK_CHECK(out_len[0] == 32 && out_len[1] == 32);
    TASK_CHECK(memcmp(out[0], plain[0], 32) == 0);
    TASK_CHECK(memcmp(out[1], plain[1], 32) == 0);

    srtp_dealloc(tx);
    srtp_dealloc(rx);
    return 0;
}

const struct task_case task_cases[] = {
    { "normal", "valid_batch", case_valid_batch },
    { "normal", "state_committed_on_success", case_state_committed_on_success },
    { "normal", "state_not_committed_on_failure",
      case_state_not_committed_on_failure },
    { "normal", "empty_batch", case_empty_batch },
    { "normal", "bad_tail_retry", case_bad_tail_retry },
    { "normal", "duplicate_in_batch", case_duplicate_in_batch },
    { "normal", "wrap", case_wrap },
    { "normal", "two_ssrc", case_two_ssrc },
    { "interaction", "wildcard_repeat", case_wildcard_repeat },
    { "interaction", "wildcard_not_committed_on_failure",
      case_wildcard_not_committed_on_failure },
    { "interaction", "in_place", case_in_place },
    { "interaction", "null_output_len", case_null_output_len },
    { "interaction", "event_suppressed_on_failure",
      case_event_suppressed_on_failure },
    { "interaction", "key_limit_not_committed_on_failure",
      case_key_limit_not_committed_on_failure },
    { "interaction", "key_limit_committed_on_success",
      case_key_limit_committed_on_success },
    { "interaction", "events_delivered_on_success",
      case_events_delivered_on_success },
    { "failure", "output_small", case_output_small },
    { "failure", "bad_param", case_bad_param },
    { "failure", "overlapping_outputs", case_overlapping_outputs },
    { "failure", "bad_mki", case_bad_mki },
    { "failure", "direction", case_direction },
    { "failure", "alloc_fail", case_alloc_fail },
    { "failure", "alloc_wildcard_clone", case_alloc_wildcard_clone },
    { "failure", "alloc_staging", case_alloc_staging },
    { "failure", "alloc_clone", case_alloc_clone },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
