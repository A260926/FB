/*
 * ctpoly_demo.c - actually calls the new constant-address-path API on the
 * 11-coefficient fixture, verifies both the private multiplication vector
 * and the decrypt vector, and requires a non-empty observer trace.
 */
#include <stdio.h>
#include <string.h>
#include "ctpoly.h"
#include "poly.h"
#include "ntru.h"
#include "../task_support/fixture.h"

static void count_event(void *ctx, uint32_t site, uint32_t region,
                        size_t index, enum NtruCtOp op) {
    (void)site;
    (void)region;
    (void)index;
    (void)op;
    ++*(unsigned long *)ctx;
}

int main(void) {
    NtruIntPoly e, c, d, before;
    NtruPrivPoly p;
    NtruEncPrivKey k;
    unsigned long events = 0;
    NtruCtObserver obs;
    int i, ok = 1;

    obs.event = count_event;
    obs.context = &events;

    fixture_input(&e);
    fixture_plain(&p);

    before = e;
    if (!ntru_mult_priv_ct(&p, &e, &c, 2047, &obs))
        return 2;
    if (memcmp(&e, &before, sizeof e) != 0)
        return 2;
    for (i = 0; i < 11; i++)
        if (c.coeffs[i] != plain_expected[i])
            ok = 0;
    if (c.N != 11 || !ok)
        return 3;

    memset(&k, 0, sizeof k);
    k.t = p;
    k.q = 2048;
    if (!ntru_decrypt_poly_ct(&e, &k, 2048, &d, &obs) || d.N != 11)
        return 4;
    for (i = 0; i < 11; i++)
        if (d.coeffs[i] != decrypt_expected[i])
            return 5;
    if (events == 0)
        return 6;   /* the observer really saw the new kernel's events */

    printf("CTPOLY_DEMO coefficients=11 verified\n");
    return 0;
}
