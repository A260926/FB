#include "hydrogen.h"
#include "../task_support/check.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IOV_MAX_CASES 1024

static const char CTX[hydro_secretbox_CONTEXTBYTES] = {
    'i', 'o', 'v', '-', 't', 'e', 's', 't'
};

static void
fill_pattern(uint8_t *p, size_t n, unsigned seed)
{
    size_t i;

    for (i = 0; i < n; i++) {
        p[i] = (uint8_t) (seed * 131u + i * 17u + 3u);
    }
}

static size_t
split_in(hydro_iovec *v, const uint8_t *base, const size_t *lens, size_t nlens)
{
    size_t i;
    size_t off = 0;

    for (i = 0; i < nlens; i++) {
        v[i].base = base + off;
        v[i].len  = lens[i];
        off += lens[i];
    }
    return off;
}

static size_t
split_out(hydro_ovec *v, uint8_t *base, const size_t *lens, size_t nlens)
{
    size_t i;
    size_t off = 0;

    for (i = 0; i < nlens; i++) {
        v[i].base = base + off;
        v[i].len  = lens[i];
        off += lens[i];
    }
    return off;
}

static int
ref_encrypt(uint8_t *c, const uint8_t *m, size_t mlen, uint64_t msg_id,
            const uint8_t key[hydro_secretbox_KEYBYTES])
{
    return hydro_secretbox_encrypt(c, m, mlen, msg_id, CTX, key);
}

static int
ref_decrypt(uint8_t *m, const uint8_t *c, size_t clen, uint64_t msg_id,
            const uint8_t key[hydro_secretbox_KEYBYTES])
{
    return hydro_secretbox_decrypt(m, c, clen, msg_id, CTX, key);
}

/* ---------------- normal ---------------- */

static int
case_roundtrip_small_splits(void)
{
    uint8_t key[hydro_secretbox_KEYBYTES];
    uint8_t msg[64];
    uint8_t ref_ct[64 + hydro_secretbox_HEADERBYTES];
    uint8_t ct[64 + hydro_secretbox_HEADERBYTES];
    uint8_t got[64];
    size_t  mlen;
    size_t  cut;

    fill_pattern(key, sizeof key, 1);
    TASK_CHECK(hydro_init() == 0);

    for (mlen = 0; mlen <= 45; mlen++) {
        size_t          clen = mlen + hydro_secretbox_HEADERBYTES;
        size_t          written;
        hydro_iovec     in[3];
        hydro_ovec      eo[3];
        hydro_iovec     cin[3];
        hydro_ovec      do2[3];
        size_t          in_lens[2];
        size_t          out_lens[2];

        fill_pattern(msg, mlen, (unsigned) mlen + 2);
        TASK_CHECK(ref_encrypt(ref_ct, msg, mlen, 42, key) == 0);

        if (mlen == 0) {
            hydro_iovec ein[1] = { { NULL, 0 } };
            hydro_ovec  eo0[1] = { { ct, clen } };

            written = 0;
            TASK_CHECK(hydro_secretbox_encryptv(eo0, 1, &written, ein, 1, 42, CTX, key) == 0);
            TASK_CHECK(written == clen);
            TASK_CHECK(ref_decrypt(got, ct, clen, 42, key) == 0);
            continue;
        }
        for (cut = 1; cut < mlen; cut++) {
            in_lens[0] = cut;
            in_lens[1] = mlen - cut;
            TASK_CHECK(split_in(in, msg, in_lens, 2) == mlen);

            out_lens[0] = hydro_secretbox_HEADERBYTES + cut;
            out_lens[1] = mlen - cut;
            TASK_CHECK(split_out(eo, ct, out_lens, 2) == clen);

            written = 0;
            TASK_CHECK(hydro_secretbox_encryptv(eo, 2, &written, in, 2, 42, CTX, key) == 0);
            TASK_CHECK(written == clen);
            TASK_CHECK(ref_decrypt(got, ct, clen, 42, key) == 0);
            TASK_CHECK(memcmp(got, msg, mlen) == 0);
        }
        for (cut = 1; cut < clen; cut++) {
            size_t clens[2] = { cut, clen - cut };
            size_t dlens[2] = { cut % (mlen + 1), 0 };

            TASK_CHECK(split_in(cin, ref_ct, clens, 2) == clen);
            dlens[1] = mlen - dlens[0];
            TASK_CHECK(split_out(do2, got, dlens, 2) == mlen);
            written = 99;
            TASK_CHECK(hydro_secretbox_decryptv(do2, 2, &written, cin, 2, 42, CTX, key) == 0);
            TASK_CHECK(written == mlen);
            TASK_CHECK(memcmp(got, msg, mlen) == 0);
        }
    }
    return 0;
}

static int
case_header_and_tag_splits(void)
{
    uint8_t key[hydro_secretbox_KEYBYTES];
    uint8_t msg[40];
    uint8_t ref_ct[sizeof msg + hydro_secretbox_HEADERBYTES];
    uint8_t got[sizeof msg];
    size_t  mlen = sizeof msg;
    size_t  clen = mlen + hydro_secretbox_HEADERBYTES;
    size_t  cut;

    fill_pattern(key, sizeof key, 5);
    fill_pattern(msg, mlen, 9);
    TASK_CHECK(ref_encrypt(ref_ct, msg, mlen, 7, key) == 0);

    /* Every cut position: SIV (20), MAC (16..36) and rate blocks (16-byte
     * Gimli rate) all get straddled by some pair of these splits. */
    for (cut = 1; cut < clen; cut++) {
        hydro_iovec in[2];
        hydro_ovec  out[3];
        size_t      clens[2] = { cut, clen - cut };
        size_t      dlens[3] = { 1, mlen / 2, mlen - 1 - mlen / 2 };
        size_t      written = 99;

        TASK_CHECK(split_in(in, ref_ct, clens, 2) == clen);
        TASK_CHECK(split_out(out, got, dlens, 3) == mlen);
        TASK_CHECK(hydro_secretbox_decryptv(out, 3, &written, in, 2, 7, CTX, key) == 0);
        TASK_CHECK(written == mlen);
        TASK_CHECK(memcmp(got, msg, mlen) == 0);
    }
    return 0;
}

static int
case_empty_message_and_items(void)
{
    uint8_t      key[hydro_secretbox_KEYBYTES];
    uint8_t      ct[hydro_secretbox_HEADERBYTES + 8];
    uint8_t      ref_ct[hydro_secretbox_HEADERBYTES];
    uint8_t      tail[8];
    hydro_iovec  in[4];
    hydro_ovec   out[4];
    size_t       written;
    hydro_iovec  din[2];
    hydro_ovec   dout[2];
    uint8_t      plain_guard[4] = { 0xa5, 0xa5, 0xa5, 0xa5 };

    fill_pattern(key, sizeof key, 11);
    memset(ct, 0xa5, sizeof ct);
    memset(tail, 0x5a, sizeof tail);

    /* zero-length items, NULL bases, mixed with real items */
    in[0] = (hydro_iovec){ NULL, 0 };
    in[1] = (hydro_iovec){ tail, 0 };
    in[2] = (hydro_iovec){ NULL, 0 };
    in[3] = (hydro_iovec){ tail, 0 };
    out[0] = (hydro_ovec){ NULL, 0 };
    out[1] = (hydro_ovec){ ct, 10 };
    out[2] = (hydro_ovec){ NULL, 0 };
    out[3] = (hydro_ovec){ ct + 10, hydro_secretbox_HEADERBYTES - 10 };

    written = 99;
    TASK_CHECK(hydro_secretbox_encryptv(out, 4, &written, in, 4, 3, CTX, key) == 0);
    TASK_CHECK(written == hydro_secretbox_HEADERBYTES);
    TASK_CHECK(hydro_secretbox_decrypt(ref_ct, ct, hydro_secretbox_HEADERBYTES, 3, CTX, key) == 0);

    /* old API encrypts the empty message too; decryptv must read it */
    TASK_CHECK(ref_encrypt(ref_ct, (const uint8_t *) "", 0, 3, key) == 0);
    din[0] = (hydro_iovec){ ref_ct, 7 };
    din[1] = (hydro_iovec){ ref_ct + 7, hydro_secretbox_HEADERBYTES - 7 };
    dout[0] = (hydro_ovec){ NULL, 0 };
    dout[1] = (hydro_ovec){ plain_guard, 0 };
    written = 99;
    TASK_CHECK(hydro_secretbox_decryptv(dout, 2, &written, din, 2, 3, CTX, key) == 0);
    TASK_CHECK(written == 0);
    TASK_CHECK(plain_guard[0] == 0xa5 && plain_guard[3] == 0xa5);
    return 0;
}

static int
case_interwork_old_new(void)
{
    uint8_t      key[hydro_secretbox_KEYBYTES];
    uint8_t      msg[70];
    uint8_t      old_ct[sizeof msg + hydro_secretbox_HEADERBYTES];
    uint8_t      new_ct[sizeof msg + hydro_secretbox_HEADERBYTES];
    uint8_t      got[sizeof msg];
    hydro_iovec  pin[3];
    hydro_ovec   eout[2];
    hydro_iovec  cin[3];
    size_t       written;
    size_t       mlen = sizeof msg;
    size_t       clen = mlen + hydro_secretbox_HEADERBYTES;

    fill_pattern(key, sizeof key, 13);
    fill_pattern(msg, mlen, 17);

    /* old encrypt -> new decrypt, split on both sides */
    TASK_CHECK(ref_encrypt(old_ct, msg, mlen, 9, key) == 0);
    TASK_CHECK(split_in(cin, old_ct, (size_t[]){ 7, 29, clen - 36 }, 3) == clen);
    {
        hydro_ovec do2[3];
        size_t     dlens[3] = { 3, 30, mlen - 33 };
        TASK_CHECK(split_out(do2, got, dlens, 3) == mlen);
        written = 0;
        TASK_CHECK(hydro_secretbox_decryptv(do2, 3, &written, cin, 3, 9, CTX, key) == 0);
        TASK_CHECK(written == mlen);
        TASK_CHECK(memcmp(got, msg, mlen) == 0);
    }

    /* new encrypt -> old decrypt, plaintext split into three iovs */
    TASK_CHECK(split_in(pin, msg, (size_t[]){ 1, 16, mlen - 17 }, 3) == mlen);
    TASK_CHECK(split_out(eout, new_ct, (size_t[]){ 13, clen - 13 }, 2) == clen);
    written = 0;
    TASK_CHECK(hydro_secretbox_encryptv(eout, 2, &written, pin, 3, 9, CTX, key) == 0);
    TASK_CHECK(written == clen);
    TASK_CHECK(hydro_secretbox_decrypt(got, new_ct, clen, 9, CTX, key) == 0);
    TASK_CHECK(memcmp(got, msg, mlen) == 0);
    return 0;
}

static int
case_tail_capacity_preserved(void)
{
    uint8_t      key[hydro_secretbox_KEYBYTES];
    uint8_t      msg[20];
    uint8_t      arena[128];
    uint8_t      out_flat[128];
    hydro_iovec  in[2];
    hydro_ovec   eo[2];
    hydro_iovec  cin[2];
    hydro_ovec   do2[2];
    size_t       written;
    size_t       mlen = sizeof msg;
    size_t       clen = mlen + hydro_secretbox_HEADERBYTES;
    size_t       i;

    fill_pattern(key, sizeof key, 19);
    fill_pattern(msg, mlen, 23);
    memset(arena, 0xa5, sizeof arena);
    memset(out_flat, 0xa5, sizeof out_flat);

    TASK_CHECK(split_in(in, msg, (size_t[]){ 5, mlen - 5 }, 2) == mlen);
    /* output item carries slack: only clen bytes may be touched */
    eo[0] = (hydro_ovec){ arena, 20 };
    eo[1] = (hydro_ovec){ arena + 20, sizeof arena - 20 };
    written = 0;
    TASK_CHECK(hydro_secretbox_encryptv(eo, 2, &written, in, 2, 5, CTX, key) == 0);
    TASK_CHECK(written == clen);
    for (i = clen; i < sizeof arena; i++) {
        TASK_CHECK(arena[i] == 0xa5);
    }

    TASK_CHECK(split_in(cin, arena, (size_t[]){ 11, clen - 11 }, 2) == clen);
    do2[0] = (hydro_ovec){ out_flat, 7 };
    do2[1] = (hydro_ovec){ out_flat + 7, sizeof out_flat - 7 };
    written = 0;
    TASK_CHECK(hydro_secretbox_decryptv(do2, 2, &written, cin, 2, 5, CTX, key) == 0);
    TASK_CHECK(written == mlen);
    TASK_CHECK(memcmp(out_flat, msg, mlen) == 0);
    for (i = mlen; i < sizeof out_flat; i++) {
        TASK_CHECK(out_flat[i] == 0xa5);
    }
    return 0;
}

static int
case_long_message(void)
{
    static uint8_t msg[20000];
    static uint8_t ct[sizeof msg + hydro_secretbox_HEADERBYTES];
    static uint8_t got[sizeof msg];
    uint8_t        key[hydro_secretbox_KEYBYTES];
    hydro_iovec    in[4];
    hydro_ovec     eo[3];
    hydro_iovec    cin[4];
    hydro_ovec     do2[3];
    size_t         mlen = sizeof msg;
    size_t         clen = mlen + hydro_secretbox_HEADERBYTES;
    size_t         written;

    fill_pattern(key, sizeof key, 29);
    fill_pattern(msg, mlen, 31);

    TASK_CHECK(split_in(in, msg, (size_t[]){ 7, 4096, 13, mlen - 7 - 4096 - 13 }, 4) == mlen);
    TASK_CHECK(split_out(eo, ct, (size_t[]){ 3, 37, clen - 40 }, 3) == clen);
    written = 0;
    TASK_CHECK(hydro_secretbox_encryptv(eo, 3, &written, in, 4, 100, CTX, key) == 0);
    TASK_CHECK(written == clen);
    TASK_CHECK(hydro_secretbox_decrypt(got, ct, clen, 100, CTX, key) == 0);
    TASK_CHECK(memcmp(got, msg, mlen) == 0);

    TASK_CHECK(split_in(cin, ct, (size_t[]){ 1, 35, 4096, clen - 1 - 35 - 4096 }, 4) == clen);
    TASK_CHECK(split_out(do2, got, (size_t[]){ 15, 17, mlen - 32 }, 3) == mlen);
    written = 0;
    TASK_CHECK(hydro_secretbox_decryptv(do2, 3, &written, cin, 4, 100, CTX, key) == 0);
    TASK_CHECK(written == mlen);
    TASK_CHECK(memcmp(got, msg, mlen) == 0);
    return 0;
}

static int
case_item_limit_1024_ok(void)
{
    uint8_t      key[hydro_secretbox_KEYBYTES];
    uint8_t      msg[64];
    uint8_t      ct[sizeof msg + hydro_secretbox_HEADERBYTES];
    uint8_t      got[sizeof msg];
    static hydro_iovec in[IOV_MAX_CASES];
    static hydro_ovec  eo[IOV_MAX_CASES];
    static hydro_iovec cin[IOV_MAX_CASES];
    static hydro_ovec  do2[IOV_MAX_CASES];
    size_t       mlen = sizeof msg;
    size_t       clen = mlen + hydro_secretbox_HEADERBYTES;
    size_t       i;
    size_t       written;

    fill_pattern(key, sizeof key, 37);
    fill_pattern(msg, mlen, 41);
    for (i = 0; i < IOV_MAX_CASES; i++) {
        in[i] = (hydro_iovec){ NULL, 0 };
        eo[i] = (hydro_ovec){ NULL, 0 };
        cin[i] = (hydro_iovec){ NULL, 0 };
        do2[i] = (hydro_ovec){ NULL, 0 };
    }
    /* exactly 1024 items: 1023 empty ones plus the data */
    in[IOV_MAX_CASES - 1]  = (hydro_iovec){ msg, mlen };
    eo[IOV_MAX_CASES - 1]  = (hydro_ovec){ ct, clen };
    written = 0;
    TASK_CHECK(hydro_secretbox_encryptv(eo, IOV_MAX_CASES, &written, in, IOV_MAX_CASES, 1, CTX,
                                        key) == 0);
    TASK_CHECK(written == clen);

    cin[0] = (hydro_iovec){ ct, clen };
    do2[IOV_MAX_CASES - 1] = (hydro_ovec){ got, mlen };
    written = 0;
    TASK_CHECK(hydro_secretbox_decryptv(do2, IOV_MAX_CASES, &written, cin, IOV_MAX_CASES, 1, CTX,
                                        key) == 0);
    TASK_CHECK(written == mlen);
    TASK_CHECK(memcmp(got, msg, mlen) == 0);
    return 0;
}

/* ---------------- interaction ---------------- */

static int
case_inplace_encrypt(void)
{
    uint8_t      key[hydro_secretbox_KEYBYTES];
    static uint8_t arena[256];
    static uint8_t expect[256];
    uint8_t      msg[100];
    uint8_t      got[100];
    hydro_iovec  in[2];
    hydro_ovec   out[3];
    size_t       mlen = sizeof msg;
    size_t       clen = mlen + hydro_secretbox_HEADERBYTES;
    size_t       written;
    size_t       i;

    fill_pattern(key, sizeof key, 43);
    fill_pattern(msg, mlen, 47);
    memset(arena, 0xa5, sizeof arena);
    memcpy(arena + hydro_secretbox_HEADERBYTES, msg, mlen);

    /* input is exactly the payload slice; output is the whole buffer, split
     * across the header and with different payload boundaries */
    in[0] = (hydro_iovec){ arena + hydro_secretbox_HEADERBYTES, 40 };
    in[1] = (hydro_iovec){ arena + hydro_secretbox_HEADERBYTES + 40, mlen - 40 };
    out[0] = (hydro_ovec){ arena, 10 };
    out[1] = (hydro_ovec){ arena + 10, hydro_secretbox_HEADERBYTES - 10 + 12 };
    out[2] = (hydro_ovec){ arena + hydro_secretbox_HEADERBYTES + 12,
                           clen - (hydro_secretbox_HEADERBYTES + 12) };
    written = 0;
    TASK_CHECK(hydro_secretbox_encryptv(out, 3, &written, in, 2, 6, CTX, key) == 0);
    TASK_CHECK(written == clen);
    for (i = clen; i < sizeof arena; i++) {
        TASK_CHECK(arena[i] == 0xa5);
    }
    TASK_CHECK(hydro_secretbox_decrypt(got, arena, clen, 6, CTX, key) == 0);
    TASK_CHECK(memcmp(got, msg, mlen) == 0);

    /* reference layout of the same plaintext for a byte compare of the tail */
    TASK_CHECK(ref_encrypt(expect, msg, mlen, 6, key) == 0);
    TASK_CHECK(hydro_secretbox_decrypt(got, expect, clen, 6, CTX, key) == 0);
    return 0;
}

static int
case_inplace_decrypt(void)
{
    uint8_t        key[hydro_secretbox_KEYBYTES];
    static uint8_t arena[256];
    uint8_t        saved_header[hydro_secretbox_HEADERBYTES];
    uint8_t        msg[100];
    hydro_iovec    in[3];
    hydro_ovec     out[2];
    size_t         mlen = sizeof msg;
    size_t         clen = mlen + hydro_secretbox_HEADERBYTES;
    size_t         written;
    size_t         i;

    fill_pattern(key, sizeof key, 53);
    fill_pattern(msg, mlen, 59);
    TASK_CHECK(ref_encrypt(arena, msg, mlen, 8, key) == 0);
    memcpy(saved_header, arena, sizeof saved_header);

    /* output aliases the payload slice only, with different boundaries; the
     * header must remain untouched */
    in[0] = (hydro_iovec){ arena, 11 };
    in[1] = (hydro_iovec){ arena + 11, 25 };
    in[2] = (hydro_iovec){ arena + 36, clen - 36 };
    out[0] = (hydro_ovec){ arena + hydro_secretbox_HEADERBYTES, 33 };
    out[1] = (hydro_ovec){ arena + hydro_secretbox_HEADERBYTES + 33, mlen - 33 };
    written = 99;
    TASK_CHECK(hydro_secretbox_decryptv(out, 2, &written, in, 3, 8, CTX, key) == 0);
    TASK_CHECK(written == mlen);
    TASK_CHECK(memcmp(arena + hydro_secretbox_HEADERBYTES, msg, mlen) == 0);
    TASK_CHECK(memcmp(arena, saved_header, sizeof saved_header) == 0);
    for (i = clen; i < sizeof arena; i++) {
        TASK_CHECK(arena[i] == 0); /* static BSS padding */
    }
    return 0;
}

/* ---------------- failure ---------------- */

static int
case_corrupted_tag_untouched(void)
{
    uint8_t        key[hydro_secretbox_KEYBYTES];
    static uint8_t arena[256];
    uint8_t        msg[100];
    uint8_t        saved[sizeof arena];
    hydro_iovec    in[3];
    hydro_ovec     out[2];
    size_t         mlen = sizeof msg;
    size_t         clen = mlen + hydro_secretbox_HEADERBYTES;
    size_t         written;
    size_t         flip;

    fill_pattern(key, sizeof key, 61);
    fill_pattern(msg, mlen, 67);
    TASK_CHECK(ref_encrypt(arena, msg, mlen, 2, key) == 0);
    memcpy(saved, arena, clen);

    /* separate output buffers, sentinels must survive the failed publish */
    {
        static uint8_t sink[100];
        hydro_iovec    fin[2];
        hydro_ovec     fout[2];

        /* flip each of the 16 MAC bytes (the MAC follows the 20-byte SIV) */
        for (flip = 20;
             flip < hydro_secretbox_HEADERBYTES; flip++) {
            arena[flip] ^= 0x01;
            memset(sink, 0xa5, sizeof sink);
            fin[0] = (hydro_iovec){ arena, 17 };
            fin[1] = (hydro_iovec){ arena + 17, clen - 17 };
            fout[0] = (hydro_ovec){ sink, 40 };
            fout[1] = (hydro_ovec){ sink + 40, mlen - 40 };
            written = 99;
            TASK_CHECK(hydro_secretbox_decryptv(fout, 2, &written, fin, 2, 2, CTX, key) != 0);
            TASK_CHECK(written == 0);
            for (size_t k = 0; k < sizeof sink; k++) {
                TASK_CHECK(sink[k] == 0xa5);
            }
            arena[flip] ^= 0x01;
        }
    }

    /* in-place output: failed authentication must preserve ciphertext bytes */
    in[0] = (hydro_iovec){ arena, 13 };
    in[1] = (hydro_iovec){ arena + 13, clen - 13 };
    in[2] = (hydro_iovec){ NULL, 0 };
    out[0] = (hydro_ovec){ arena + hydro_secretbox_HEADERBYTES, 60 };
    out[1] = (hydro_ovec){ arena + hydro_secretbox_HEADERBYTES + 60, mlen - 60 };
    arena[clen - 1] ^= 1;
    written = 99;
    TASK_CHECK(hydro_secretbox_decryptv(out, 2, &written, in, 3, 2, CTX, key) != 0);
    TASK_CHECK(written == 0);
    saved[clen - 1] ^= 1;
    TASK_CHECK(memcmp(arena, saved, clen) == 0);
    return 0;
}

static int
case_short_ciphertext(void)
{
    uint8_t      key[hydro_secretbox_KEYBYTES];
    uint8_t      blob[hydro_secretbox_HEADERBYTES];
    uint8_t      sink[hydro_secretbox_HEADERBYTES];
    size_t       n;
    hydro_iovec  in[2];
    hydro_ovec   out[1];
    size_t       written;

    fill_pattern(key, sizeof key, 71);
    fill_pattern(blob, sizeof blob, 73);

    for (n = 0; n < hydro_secretbox_HEADERBYTES; n++) {
        memset(sink, 0xa5, sizeof sink);
        in[0] = (hydro_iovec){ blob, n };
        in[1] = (hydro_iovec){ NULL, 0 };
        out[0] = (hydro_ovec){ sink, sizeof sink };
        written = 99;
        TASK_CHECK(hydro_secretbox_decryptv(out, 1, &written, in, 2, 4, CTX, key) != 0);
        TASK_CHECK(written == 0);
        for (size_t k = 0; k < sizeof sink; k++) {
            TASK_CHECK(sink[k] == 0xa5);
        }
    }
    return 0;
}

static int
case_insufficient_capacity(void)
{
    uint8_t      key[hydro_secretbox_KEYBYTES];
    uint8_t      msg[50];
    uint8_t      ct[sizeof msg + hydro_secretbox_HEADERBYTES];
    uint8_t      small_out[sizeof msg + hydro_secretbox_HEADERBYTES - 1];
    hydro_iovec  in[2];
    hydro_ovec   eo[2];
    hydro_iovec  cin[2];
    hydro_ovec   do2[2];
    size_t       mlen = sizeof msg;
    size_t       clen = mlen + hydro_secretbox_HEADERBYTES;
    size_t       written;

    fill_pattern(key, sizeof key, 79);
    fill_pattern(msg, mlen, 83);
    TASK_CHECK(ref_encrypt(ct, msg, mlen, 5, key) == 0);
    memset(small_out, 0xa5, sizeof small_out);

    TASK_CHECK(split_in(in, msg, (size_t[]){ 20, mlen - 20 }, 2) == mlen);
    eo[0] = (hydro_ovec){ small_out, 10 };
    eo[1] = (hydro_ovec){ small_out + 10, sizeof small_out - 10 };
    written = 99;
    TASK_CHECK(hydro_secretbox_encryptv(eo, 2, &written, in, 2, 5, CTX, key) != 0);
    TASK_CHECK(written == 0);
    for (size_t k = 0; k < sizeof small_out; k++) {
        TASK_CHECK(small_out[k] == 0xa5);
    }

    cin[0] = (hydro_iovec){ ct, clen };
    cin[1] = (hydro_iovec){ NULL, 0 };
    do2[0] = (hydro_ovec){ small_out, mlen - 1 };
    do2[1] = (hydro_ovec){ NULL, 0 };
    written = 99;
    TASK_CHECK(hydro_secretbox_decryptv(do2, 2, &written, cin, 2, 5, CTX, key) != 0);
    TASK_CHECK(written == 0);
    for (size_t k = 0; k < sizeof small_out; k++) {
        TASK_CHECK(small_out[k] == 0xa5);
    }
    return 0;
}

static int
case_overlap_rejected(void)
{
    uint8_t        key[hydro_secretbox_KEYBYTES];
    static uint8_t arena[256];
    uint8_t        msg[100];
    hydro_iovec    in[2];
    hydro_ovec     bad[2];
    size_t         mlen = sizeof msg;
    size_t         clen = mlen + hydro_secretbox_HEADERBYTES;
    size_t         written;
    size_t         i;

    fill_pattern(key, sizeof key, 89);
    fill_pattern(msg, mlen, 97);
    TASK_CHECK(ref_encrypt(arena, msg, mlen, 6, key) == 0);

    /* output items overlapping each other */
    memset(arena + clen, 0xa5, sizeof arena - clen);
    bad[0] = (hydro_ovec){ arena + clen + 10, 20 };
    bad[1] = (hydro_ovec){ arena + clen + 25, 20 };
    in[0] = (hydro_iovec){ arena, clen };
    in[1] = (hydro_iovec){ NULL, 0 };
    written = 99;
    TASK_CHECK(hydro_secretbox_decryptv(bad, 2, &written, in, 2, 6, CTX, key) != 0);
    TASK_CHECK(written == 0);
    for (i = clen; i < sizeof arena; i++) {
        TASK_CHECK(arena[i] == 0xa5);
    }

    /* shifted in/out overlap: payload index would not match */
    bad[0] = (hydro_ovec){ arena + hydro_secretbox_HEADERBYTES + 4, mlen };
    bad[1] = (hydro_ovec){ NULL, 0 };
    written = 99;
    TASK_CHECK(hydro_secretbox_decryptv(bad, 1, &written, in, 2, 6, CTX, key) != 0);
    TASK_CHECK(written == 0);

    /* header region used as an in-place output target */
    bad[0] = (hydro_ovec){ arena, hydro_secretbox_HEADERBYTES };
    bad[1] = (hydro_ovec){ arena + hydro_secretbox_HEADERBYTES, mlen };
    written = 99;
    TASK_CHECK(hydro_secretbox_decryptv(bad, 2, &written, in, 2, 6, CTX, key) != 0);
    TASK_CHECK(written == 0);

    /* encryptv: plaintext input overlapped by a shifted output slice. Give
     * the output exact total capacity so the alias check is the sole reason
     * for rejection. */
    {
        hydro_iovec pin[1] = { { arena + hydro_secretbox_HEADERBYTES, mlen } };
        hydro_ovec  pout[1] = { { arena + hydro_secretbox_HEADERBYTES + 1, clen } };

        written = 99;
        TASK_CHECK(hydro_secretbox_encryptv(pout, 1, &written, pin, 1, 6, CTX, key) != 0);
        TASK_CHECK(written == 0);
    }
    return 0;
}

static int
case_bad_descriptors(void)
{
    uint8_t      key[hydro_secretbox_KEYBYTES];
    uint8_t      blob[64];
    hydro_iovec  in[2];
    hydro_ovec   out[2];
    size_t       written;

    fill_pattern(key, sizeof key, 101);
    memset(blob, 0xa5, sizeof blob);

    /* nonzero item with a NULL base */
    in[0] = (hydro_iovec){ NULL, 1 };
    in[1] = (hydro_iovec){ blob, 10 };
    out[0] = (hydro_ovec){ blob, 11 };
    out[1] = (hydro_ovec){ NULL, 0 };
    written = 99;
    TASK_CHECK(hydro_secretbox_encryptv(out, 2, &written, in, 2, 1, CTX, key) != 0);
    TASK_CHECK(written == 0);

    in[0] = (hydro_iovec){ blob, 10 };
    out[0] = (hydro_ovec){ NULL, 4 };
    written = 99;
    TASK_CHECK(hydro_secretbox_encryptv(out, 1, &written, in, 1, 1, CTX, key) != 0);
    TASK_CHECK(written == 0);

    /* more than 1024 items */
    written = 99;
    TASK_CHECK(hydro_secretbox_encryptv(out, hydro_secretbox_IOV_MAX + 1, &written, in, 1, 1,
                                        CTX, key) != 0);
    TASK_CHECK(written == 0);
    TASK_CHECK(hydro_secretbox_decryptv(out, hydro_secretbox_IOV_MAX + 1, &written, in, 1, 1,
                                        CTX, key) != 0);
    TASK_CHECK(written == 0);
    for (size_t k = 0; k < sizeof blob; k++) {
        TASK_CHECK(blob[k] == 0xa5);
    }
    return 0;
}

/* Heap interposition without any platform-specific linker help: every
 * allocation is served from a fixed static bump arena, so no real malloc is
 * ever needed (this also covers process startup allocations). Once the guard
 * is armed, any allocation attempt aborts the process, which fails the test
 * binary outright. The iov code path must therefore perform zero heap
 * allocation, regardless of message length or item count. */
static unsigned char task_heap_arena[2u * 1024u * 1024u];
static size_t        task_heap_used;
static int           task_malloc_armed;

void *
malloc(size_t size)
{
    void *p;

    if (task_malloc_armed) {
        fputs("unexpected heap allocation\n", stderr);
        abort();
    }
    size = (size + 15u) & ~(size_t) 15u;
    if (size > sizeof task_heap_arena - task_heap_used) {
        fputs("test heap arena exhausted\n", stderr);
        abort();
    }
    p = &task_heap_arena[task_heap_used];
    task_heap_used += size;
    return p;
}

void
free(void *p)
{
    (void) p; /* bump arena: nothing to reclaim */
}

void *
calloc(size_t nmemb, size_t size)
{
    if (size != 0 && nmemb > (size_t) -1 / size) {
        fputs("test calloc overflow\n", stderr);
        abort();
    }
    size_t total = nmemb * size;
    void  *p     = malloc(total);

    if (p != NULL) {
        memset(p, 0, total);
    }
    return p;
}

void *
realloc(void *p, size_t size)
{
    void *np;

    if (p == NULL) {
        return malloc(size);
    }
    np = malloc(size);
    if (np != NULL) {
        memcpy(np, p, size);
    }
    return np;
}

static int
case_no_heap_long_message(void)
{
    static uint8_t msg[30000];
    static uint8_t ct[sizeof msg + hydro_secretbox_HEADERBYTES];
    static uint8_t got[sizeof msg];
    uint8_t        key[hydro_secretbox_KEYBYTES];
    hydro_iovec    in[5];
    hydro_ovec     eo[4];
    hydro_iovec    cin[5];
    hydro_ovec     do2[4];
    size_t         mlen = sizeof msg;
    size_t         clen = mlen + hydro_secretbox_HEADERBYTES;
    size_t         written;

    fill_pattern(key, sizeof key, 103);
    fill_pattern(msg, mlen, 107);

    TASK_CHECK(hydro_init() == 0);

    TASK_CHECK(split_in(in, msg,
                        (size_t[]){ 1, 15, 4097, 16, mlen - 1 - 15 - 4097 - 16 }, 5) == mlen);
    TASK_CHECK(split_out(eo, ct, (size_t[]){ 20, 16, 31, clen - 67 }, 4) == clen);
    TASK_CHECK(split_in(cin, ct,
                        (size_t[]){ 36, 16, 4096, clen - 36 - 16 - 4096 }, 4) == clen);
    TASK_CHECK(split_out(do2, got, (size_t[]){ 1, 31, 4095, mlen - 1 - 31 - 4095 }, 4) == mlen);

    task_malloc_armed = 1;
    written = 0;
    TASK_CHECK(hydro_secretbox_encryptv(eo, 4, &written, in, 5, 12, CTX, key) == 0);
    TASK_CHECK(written == clen);
    written = 0;
    TASK_CHECK(hydro_secretbox_decryptv(do2, 4, &written, cin, 4, 12, CTX, key) == 0);
    TASK_CHECK(written == mlen);
    task_malloc_armed = 0;

    TASK_CHECK(memcmp(got, msg, mlen) == 0);
    return 0;
}

const struct task_case task_cases[] = {
    { "normal", "roundtrip_small_splits", case_roundtrip_small_splits },
    { "normal", "header_and_tag_splits", case_header_and_tag_splits },
    { "normal", "empty_message_and_items", case_empty_message_and_items },
    { "normal", "interwork_old_new", case_interwork_old_new },
    { "normal", "tail_capacity_preserved", case_tail_capacity_preserved },
    { "normal", "long_message", case_long_message },
    { "normal", "item_limit_1024_ok", case_item_limit_1024_ok },
    { "interaction", "inplace_encrypt", case_inplace_encrypt },
    { "interaction", "inplace_decrypt", case_inplace_decrypt },
    { "failure", "corrupted_tag_untouched", case_corrupted_tag_untouched },
    { "failure", "short_ciphertext", case_short_ciphertext },
    { "failure", "insufficient_capacity", case_insufficient_capacity },
    { "failure", "overlap_rejected", case_overlap_rejected },
    { "failure", "bad_descriptors", case_bad_descriptors },
    { "failure", "no_heap_long_message", case_no_heap_long_message }
};

const size_t task_case_count = sizeof task_cases / sizeof task_cases[0];
