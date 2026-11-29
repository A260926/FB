/* Input-distribution witness only. No masked AES/gadget implementation. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
int main(void) {
    unsigned s, r, v;
    unsigned h0[256], h1[256];
    /* A legal deterministic encoding leaks its secret through a raw share. */
    const uint8_t fixed0[2] = {0, 0}, fixed1[2] = {1, 0};
    assert((fixed0[0] ^ fixed0[1]) == 0);
    assert((fixed1[0] ^ fixed1[1]) == 1);
    assert(fixed0[0] != fixed1[0]);
    for (s = 0; s < 256; ++s) {
        for (v = 0; v < 256; ++v) h0[v] = h1[v] = 0;
        for (r = 0; r < 256; ++r) {
            uint8_t a[2] = {(uint8_t)r, (uint8_t)(s ^ r)};
            assert((a[0] ^ a[1]) == s);
            ++h0[a[0]]; ++h1[a[1]];
        }
        for (v = 0; v < 256; ++v) assert(h0[v] == 1 && h1[v] == 1);
    }
    /* Uniform marginals allow a shared mask; unsafe combinations can leak. */
    for (r = 0; r < 256; ++r) {
        uint8_t a[2] = {(uint8_t)r, (uint8_t)(0x53 ^ r)};
        uint8_t b[2] = {(uint8_t)r, (uint8_t)(0xca ^ r)};
        uint8_t c[2] = {(uint8_t)r, (uint8_t)(0xcb ^ r)};
        assert(a[0] == b[0] && b[0] == c[0]);
        assert((a[1] ^ b[1]) == 0x99);
        assert((a[1] ^ c[1]) == 0x98);
    }
    puts("SHARE_DOMAIN_OK fixed_encoding_raw_leaks=1 uniform_marginals=256 correlated_combination_leaks=1");
    return 0;
}
