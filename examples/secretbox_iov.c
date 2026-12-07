/*
 * examples/secretbox_iov.c
 *
 * Self-contained demonstration of the libhydrogen secretbox scatter/gather
 * API (hydro_secretbox_encryptv / hydro_secretbox_decryptv).
 *
 * It encrypts a message that lives in several separate buffers without ever
 * copying the pieces into one temporary array, scatters the ciphertext across
 * output buffers, decrypts it back into scattered plaintext buffers, and then
 * shows that a tampered ciphertext is rejected before any output byte is
 * published.
 *
 * Build:  cc -std=c99 -O2 -I. examples/secretbox_iov.c hydrogen.c -o demo
 *
 * Aliasing conventions used by the iov API:
 *  - hydro_iovec describes a read-only input chunk, hydro_ovec a writable
 *    output chunk; a zero-length chunk is legal and its base may be NULL.
 *  - The logical stream is the concatenation of the chunks in array order, so
 *    the secretbox header, the authentication tag and every 16-byte Gimli rate
 *    block may straddle arbitrary chunk boundaries.
 *  - The descriptor arrays themselves, key, ctx and the written pointer must
 *    not alias the data buffers (caller precondition).
 *  - Output chunks must never overlap each other.
 *  - Input and output may be fully disjoint, or the output may use the payload
 *    region of the input exactly in place (the same bytes; chunk boundaries
 *    may differ). Any other partial overlap is rejected with -1, and the
 *    secretbox header region can never be used as an in-place output target.
 *  - On success only the logical result length is written; trailing output
 *    capacity keeps its old bytes. On failure every output byte is untouched
 *    and *written is set to 0: decryptv verifies the complete message first
 *    and only publishes on a second pass after authentication succeeds.
 *  - At most hydro_secretbox_IOV_MAX (1024) chunks are accepted per side.
 */

#include "hydrogen.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define CTX ((const char[hydro_secretbox_CONTEXTBYTES]){ 'i', 'o', 'v', '-', 'd', 'e', 'm', 'o' })

int
main(void)
{
    static const char part1[] = "scattered ";
    static const char part2[] = "secretbox ";
    static const char part3[] = "message";

    uint8_t key[hydro_secretbox_KEYBYTES];
    /* three independent output sinks for the ciphertext */
    uint8_t sink_a[12];
    uint8_t sink_b[24];
    uint8_t sink_c[64];
    /* three independent output sinks for the recovered plaintext */
    uint8_t back_a[6];
    uint8_t back_b[11];
    uint8_t back_c[16];
    uint8_t flat[64];

    hydro_iovec plain_in[3];
    hydro_ovec cipher_out[3];
    hydro_iovec cipher_in[3];
    hydro_ovec plain_out[3];
    size_t     written;
    size_t     mlen;
    size_t     clen;

    assert(hydro_init() == 0);
    hydro_secretbox_keygen(key);

    mlen = (sizeof part1 - 1) + (sizeof part2 - 1) + (sizeof part3 - 1);
    clen = mlen + hydro_secretbox_HEADERBYTES;

    /* Input: the plaintext stays split across its original buffers. */
    plain_in[0] = (hydro_iovec){ part1, sizeof part1 - 1 };
    plain_in[1] = (hydro_iovec){ part2, sizeof part2 - 1 };
    plain_in[2] = (hydro_iovec){ part3, sizeof part3 - 1 };

    /* Output: the ciphertext (SIV || tag || encrypted payload) is scattered
     * across three unrelated sinks with different chunk boundaries. */
    cipher_out[0] = (hydro_ovec){ sink_a, sizeof sink_a };
    cipher_out[1] = (hydro_ovec){ sink_b, sizeof sink_b };
    cipher_out[2] = (hydro_ovec){ sink_c, sizeof sink_c };
    assert(sizeof sink_a + sizeof sink_b + sizeof sink_c >= clen);

    written = 0;
    if (hydro_secretbox_encryptv(cipher_out, 3, &written, plain_in, 3, 1, CTX, key) != 0) {
        fputs("encryptv failed\n", stderr);
        return 1;
    }
    assert(written == clen);

    /* The single-buffer API can read the gathered ciphertext. */
    {
        uint8_t gathered[12 + 24 + 64];

        memcpy(gathered, sink_a, sizeof sink_a);
        memcpy(gathered + sizeof sink_a, sink_b, sizeof sink_b);
        memcpy(gathered + sizeof sink_a + sizeof sink_b, sink_c,
               clen - sizeof sink_a - sizeof sink_b);
        if (hydro_secretbox_decrypt(flat, gathered, clen, 1, CTX, key) != 0) {
            fputs("legacy decrypt of encryptv output failed\n", stderr);
            return 1;
        }
        assert(memcmp(flat, "scattered secretbox message", mlen) == 0);
    }

    /* Feed the same ciphertext back in, still split, and scatter the
     * plaintext into three more buffers with different boundaries. */
    cipher_in[0] = (hydro_iovec){ sink_a, sizeof sink_a };
    cipher_in[1] = (hydro_iovec){ sink_b, sizeof sink_b };
    cipher_in[2] = (hydro_iovec){ sink_c, clen - sizeof sink_a - sizeof sink_b };

    plain_out[0] = (hydro_ovec){ back_a, sizeof back_a };
    plain_out[1] = (hydro_ovec){ back_b, sizeof back_b };
    plain_out[2] = (hydro_ovec){ back_c, sizeof back_c };
    assert(sizeof back_a + sizeof back_b + sizeof back_c >= mlen);

    memset(back_a, 0xa5, sizeof back_a);
    memset(back_b, 0xa5, sizeof back_b);
    memset(back_c, 0xa5, sizeof back_c);

    written = 0;
    if (hydro_secretbox_decryptv(plain_out, 3, &written, cipher_in, 3, 1, CTX, key) != 0) {
        fputs("decryptv failed\n", stderr);
        return 1;
    }
    assert(written == mlen);
    assert(memcmp(back_a, "scatte", 6) == 0);
    assert(memcmp(back_b, "red secretb", 11) == 0);
    assert(memcmp(back_c, "ox message", 10) == 0);
    /* trailing capacity of the last sink must be preserved */
    assert(back_c[10] == 0xa5 && back_c[sizeof back_c - 1] == 0xa5);

    /* Tamper with the last ciphertext byte: authentication must fail and no
     * output byte may change. */
    sink_c[clen - sizeof sink_a - sizeof sink_b - 1] ^= 0x01;
    memset(back_a, 0x5a, sizeof back_a);
    memset(back_b, 0x5a, sizeof back_b);
    memset(back_c, 0x5a, sizeof back_c);
    written = 99;
    if (hydro_secretbox_decryptv(plain_out, 3, &written, cipher_in, 3, 1, CTX, key) != -1) {
        fputs("tampered ciphertext was accepted\n", stderr);
        return 1;
    }
    assert(written == 0);
    {
        size_t i;
        for (i = 0; i < sizeof back_a; i++) assert(back_a[i] == 0x5a);
        for (i = 0; i < sizeof back_b; i++) assert(back_b[i] == 0x5a);
        for (i = 0; i < sizeof back_c; i++) assert(back_c[i] == 0x5a);
    }

    puts("scatter/gather encrypt+decrypt round trip ok");
    puts("legacy single-buffer API interworks with iov output ok");
    puts("tampered tag rejected with all output bytes preserved ok");
    puts("SECRETBOX_IOV_DEMO_OK");
    return 0;
}
