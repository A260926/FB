#define hydro_secretbox_IVBYTES  20
#define hydro_secretbox_SIVBYTES 20
#define hydro_secretbox_MACBYTES 16

void
hydro_secretbox_keygen(uint8_t key[hydro_secretbox_KEYBYTES])
{
    hydro_random_buf(key, hydro_secretbox_KEYBYTES);
}

static void
hydro_secretbox_xor_enc(uint8_t buf[gimli_BLOCKBYTES], uint8_t *out, const uint8_t *in,
                        size_t inlen)
{
    size_t i;
    size_t leftover;

    for (i = 0; i < inlen / gimli_RATE; i++) {
        mem_xor2(&out[i * gimli_RATE], &in[i * gimli_RATE], buf, gimli_RATE);
        memcpy(buf, &out[i * gimli_RATE], gimli_RATE);
        gimli_core_u8(buf, gimli_TAG_PAYLOAD);
    }
    leftover = inlen % gimli_RATE;
    if (leftover != 0) {
        mem_xor2(&out[i * gimli_RATE], &in[i * gimli_RATE], buf, leftover);
        mem_cpy(buf, &out[i * gimli_RATE], leftover);
    }
    gimli_pad_u8(buf, leftover, gimli_DOMAIN_AEAD);
    gimli_core_u8(buf, gimli_TAG_PAYLOAD);
}

static void
hydro_secretbox_xor_dec(uint8_t buf[gimli_BLOCKBYTES], uint8_t *out, const uint8_t *in,
                        size_t inlen)
{
    size_t i;
    size_t leftover;

    for (i = 0; i < inlen / gimli_RATE; i++) {
        mem_xor2(&out[i * gimli_RATE], &in[i * gimli_RATE], buf, gimli_RATE);
        memcpy(buf, &in[i * gimli_RATE], gimli_RATE);
        gimli_core_u8(buf, gimli_TAG_PAYLOAD);
    }
    leftover = inlen % gimli_RATE;
    if (leftover != 0) {
        mem_xor2(&out[i * gimli_RATE], &in[i * gimli_RATE], buf, leftover);
        mem_cpy(buf, &in[i * gimli_RATE], leftover);
    }
    gimli_pad_u8(buf, leftover, gimli_DOMAIN_AEAD);
    gimli_core_u8(buf, gimli_TAG_PAYLOAD);
}

static void
hydro_secretbox_setup(uint8_t buf[gimli_BLOCKBYTES], uint64_t msg_id,
                      const char    ctx[hydro_secretbox_CONTEXTBYTES],
                      const uint8_t key[hydro_secretbox_KEYBYTES],
                      const uint8_t iv[hydro_secretbox_IVBYTES], uint8_t key_tag)
{
    static const uint8_t prefix[] = { 6, 's', 'b', 'x', '2', '5', '6', 8 };
    uint8_t              msg_id_le[8];

    mem_zero(buf, gimli_BLOCKBYTES);
    COMPILER_ASSERT(hydro_secretbox_CONTEXTBYTES == 8);
    COMPILER_ASSERT(sizeof prefix + hydro_secretbox_CONTEXTBYTES <= gimli_RATE);
    memcpy(buf, prefix, sizeof prefix);
    memcpy(buf + sizeof prefix, ctx, hydro_secretbox_CONTEXTBYTES);
    COMPILER_ASSERT(sizeof prefix + hydro_secretbox_CONTEXTBYTES == gimli_RATE);
    gimli_core_u8(buf, gimli_TAG_HEADER);

    COMPILER_ASSERT(hydro_secretbox_KEYBYTES == 2 * gimli_RATE);
    mem_xor(buf, key, gimli_RATE);
    gimli_core_u8(buf, key_tag);
    mem_xor(buf, key + gimli_RATE, gimli_RATE);
    gimli_core_u8(buf, key_tag);

    COMPILER_ASSERT(hydro_secretbox_IVBYTES < gimli_RATE * 2);
    buf[0] ^= hydro_secretbox_IVBYTES;
    mem_xor(&buf[1], iv, gimli_RATE - 1);
    gimli_core_u8(buf, gimli_TAG_HEADER);
    mem_xor(buf, iv + gimli_RATE - 1, hydro_secretbox_IVBYTES - (gimli_RATE - 1));
    STORE64_LE(msg_id_le, msg_id);
    COMPILER_ASSERT(hydro_secretbox_IVBYTES - gimli_RATE + 8 <= gimli_RATE);
    mem_xor(buf + hydro_secretbox_IVBYTES - gimli_RATE, msg_id_le, 8);
    gimli_core_u8(buf, gimli_TAG_HEADER);
}

static void
hydro_secretbox_final(uint8_t *buf, const uint8_t key[hydro_secretbox_KEYBYTES], uint8_t tag)
{
    COMPILER_ASSERT(hydro_secretbox_KEYBYTES == gimli_CAPACITY);
    mem_xor(buf + gimli_RATE, key, hydro_secretbox_KEYBYTES);
    gimli_core_u8(buf, tag);
    mem_xor(buf + gimli_RATE, key, hydro_secretbox_KEYBYTES);
    gimli_core_u8(buf, tag);
}

static int
hydro_secretbox_encrypt_iv(uint8_t *c, const void *m_, size_t mlen, uint64_t msg_id,
                           const char    ctx[hydro_secretbox_CONTEXTBYTES],
                           const uint8_t key[hydro_secretbox_KEYBYTES],
                           const uint8_t iv[hydro_secretbox_IVBYTES])
{
    _hydro_attr_aligned_(16) uint32_t state[gimli_BLOCKBYTES / 4];
    uint8_t                          *buf = (uint8_t *) (void *) state;
    const uint8_t                    *m   = (const uint8_t *) m_;
    uint8_t                          *siv = &c[0];
    uint8_t                          *mac = &c[hydro_secretbox_SIVBYTES];
    uint8_t                          *ct  = &c[hydro_secretbox_SIVBYTES + hydro_secretbox_MACBYTES];
    size_t                            i;
    size_t                            leftover;

    if (c == m) {
        memmove(c + hydro_secretbox_HEADERBYTES, m, mlen);
        m = c + hydro_secretbox_HEADERBYTES;
    }

    /* first pass: compute the SIV */

    hydro_secretbox_setup(buf, msg_id, ctx, key, iv, gimli_TAG_KEY0);
    for (i = 0; i < mlen / gimli_RATE; i++) {
        mem_xor(buf, &m[i * gimli_RATE], gimli_RATE);
        gimli_core_u8(buf, gimli_TAG_PAYLOAD);
    }
    leftover = mlen % gimli_RATE;
    if (leftover != 0) {
        mem_xor(buf, &m[i * gimli_RATE], leftover);
    }
    gimli_pad_u8(buf, leftover, gimli_DOMAIN_XOF);
    gimli_core_u8(buf, gimli_TAG_PAYLOAD);

    hydro_secretbox_final(buf, key, gimli_TAG_FINAL0);
    COMPILER_ASSERT(hydro_secretbox_SIVBYTES <= gimli_CAPACITY);
    memcpy(siv, buf + gimli_RATE, hydro_secretbox_SIVBYTES);

    /* second pass: encrypt the message, mix the key, squeeze an extra block for
     * the MAC */

    COMPILER_ASSERT(hydro_secretbox_SIVBYTES == hydro_secretbox_IVBYTES);
    hydro_secretbox_setup(buf, msg_id, ctx, key, siv, gimli_TAG_KEY);
    hydro_secretbox_xor_enc(buf, ct, m, mlen);

    hydro_secretbox_final(buf, key, gimli_TAG_FINAL);
    COMPILER_ASSERT(hydro_secretbox_MACBYTES <= gimli_CAPACITY);
    memcpy(mac, buf + gimli_RATE, hydro_secretbox_MACBYTES);

    return 0;
}

void
hydro_secretbox_probe_create(uint8_t probe[hydro_secretbox_PROBEBYTES], const uint8_t *c,
                             size_t c_len, const char ctx[hydro_secretbox_CONTEXTBYTES],
                             const uint8_t key[hydro_secretbox_KEYBYTES])
{
    const uint8_t *mac;

    if (c_len < hydro_secretbox_HEADERBYTES) {
        abort();
    }
    mac = &c[hydro_secretbox_SIVBYTES];
    COMPILER_ASSERT(hydro_secretbox_CONTEXTBYTES >= hydro_hash_CONTEXTBYTES);
    COMPILER_ASSERT(hydro_secretbox_KEYBYTES >= hydro_hash_KEYBYTES);
    hydro_hash_hash(probe, hydro_secretbox_PROBEBYTES, mac, hydro_secretbox_MACBYTES, ctx, key);
}

int
hydro_secretbox_probe_verify(const uint8_t probe[hydro_secretbox_PROBEBYTES], const uint8_t *c,
                             size_t c_len, const char ctx[hydro_secretbox_CONTEXTBYTES],
                             const uint8_t key[hydro_secretbox_KEYBYTES])
{
    uint8_t        computed_probe[hydro_secretbox_PROBEBYTES];
    const uint8_t *mac;

    if (c_len < hydro_secretbox_HEADERBYTES) {
        return -1;
    }
    mac = &c[hydro_secretbox_SIVBYTES];
    hydro_hash_hash(computed_probe, hydro_secretbox_PROBEBYTES, mac, hydro_secretbox_MACBYTES, ctx,
                    key);
    if (hydro_equal(computed_probe, probe, hydro_secretbox_PROBEBYTES) == 1) {
        return 0;
    }
    hydro_memzero(computed_probe, hydro_secretbox_PROBEBYTES);
    return -1;
}

int
hydro_secretbox_encrypt(uint8_t *c, const void *m_, size_t mlen, uint64_t msg_id,
                        const char    ctx[hydro_secretbox_CONTEXTBYTES],
                        const uint8_t key[hydro_secretbox_KEYBYTES])
{
    uint8_t iv[hydro_secretbox_IVBYTES];

    hydro_random_buf(iv, sizeof iv);

    return hydro_secretbox_encrypt_iv(c, m_, mlen, msg_id, ctx, key, iv);
}

int
hydro_secretbox_decrypt(void *m_, const uint8_t *c, size_t clen, uint64_t msg_id,
                        const char    ctx[hydro_secretbox_CONTEXTBYTES],
                        const uint8_t key[hydro_secretbox_KEYBYTES])
{
    _hydro_attr_aligned_(16) uint32_t state[gimli_BLOCKBYTES / 4];
    uint32_t                          pub_mac[hydro_secretbox_MACBYTES / 4];
    uint8_t                          *buf = (uint8_t *) (void *) state;
    const uint8_t                    *siv;
    const uint8_t                    *mac;
    const uint8_t                    *ct;
    uint8_t                          *m = (uint8_t *) m_;
    size_t                            mlen;
    uint32_t                          cv;

    if (clen < hydro_secretbox_HEADERBYTES) {
        return -1;
    }
    siv = &c[0];
    mac = &c[hydro_secretbox_SIVBYTES];
    ct  = &c[hydro_secretbox_SIVBYTES + hydro_secretbox_MACBYTES];

    mlen = clen - hydro_secretbox_HEADERBYTES;
    memcpy(pub_mac, mac, sizeof pub_mac);
    COMPILER_ASSERT(hydro_secretbox_SIVBYTES == hydro_secretbox_IVBYTES);
    hydro_secretbox_setup(buf, msg_id, ctx, key, siv, gimli_TAG_KEY);
    hydro_secretbox_xor_dec(buf, m, ct, mlen);

    hydro_secretbox_final(buf, key, gimli_TAG_FINAL);
    COMPILER_ASSERT(hydro_secretbox_MACBYTES <= gimli_CAPACITY);
    COMPILER_ASSERT(gimli_RATE % 4 == 0);
    cv = hydro_mem_ct_cmp_u32(state + gimli_RATE / 4, pub_mac, hydro_secretbox_MACBYTES / 4);
    hydro_mem_ct_zero_u32(state, gimli_BLOCKBYTES / 4);
    if (cv != 0) {
        mem_zero(m, mlen);
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* scatter/gather (iovec) implementation                               */
/*                                                                     */
/* The logical input/output streams are the concatenation of the       */
/* descriptor items in order. The wire format is exactly the one used  */
/* by the single-buffer API above (SIV || MAC || ciphertext), so the   */
/* two families interwork. All streaming state lives in fixed-size    */
/* stack objects: there is no heap allocation, no VLA and no shared    */
/* scratch buffer anywhere in this code.                               */
/* ------------------------------------------------------------------ */

typedef struct hydro_sb_rstream {
	const uint8_t *p;    /* next byte to read in the current item      */
	size_t         left; /* bytes left in the current item             */
	size_t         item; /* current item index                         */
} hydro_sb_rstream;

typedef struct hydro_sb_wstream {
	uint8_t *p;          /* next byte to write in the current item     */
	size_t   left;       /* bytes left in the current item             */
	size_t item;         /* current item index                         */
} hydro_sb_wstream;

static int
hydro_sb_intersect(const void *a, size_t alen, const void *b, size_t blen)
{
    const uint8_t *x = (const uint8_t *) a;
    const uint8_t *y = (const uint8_t *) b;

    return (int) (x < y + blen && y < x + alen);
}

static int
hydro_sb_iovec_check(const hydro_iovec *v, size_t nitems, size_t *total)
{
	size_t i;
	size_t s = 0;

	for (i = 0; i < nitems; i++) {
		if (v[i].len != 0 && v[i].base == NULL) {
			return -1;
		}
		if (v[i].base != NULL &&
			v[i].len > (size_t) 0 - (size_t) (const uint8_t *) v[i].base) {
			return -1; /* address range overflow */
		}
		if (s > SIZE_MAX - v[i].len) {
			return -1; /* cumulative length overflow */
		}
		s += v[i].len;
	}
	*total = s;
	return 0;
}

static int
hydro_sb_ovec_check(const hydro_ovec *v, size_t nitems, size_t *total)
{
	size_t i;
	size_t s = 0;

	for (i = 0; i < nitems; i++) {
		if (v[i].len != 0 && v[i].base == NULL) {
			return -1;
		}
		if (v[i].base != NULL &&
			v[i].len > (size_t) 0 - (size_t) (const uint8_t *) v[i].base) {
			return -1;
		}
		if (s > SIZE_MAX - v[i].len) {
			return -1;
		}
		s += v[i].len;
	}
	*total = s;
	return 0;
}

/* Output items must never overlap each other. */
static int
hydro_sb_ovec_disjoint(const hydro_ovec *v, size_t nitems)
{
	size_t i;
	size_t j;

	for (i = 0; i < nitems; i++) {
		if (v[i].len == 0) {
			continue;
		}
		for (j = i + 1; j < nitems; j++) {
			if (v[j].len == 0) {
				continue;
			}
			if (hydro_sb_intersect(v[i].base, v[i].len, v[j].base, v[j].len)) {
				return -1;
			}
		}
	}
	return 0;
}

static size_t
hydro_sb_iovec_logical_off(const hydro_iovec *v, size_t idx)
{
	size_t k;
	size_t s = 0;

	for (k = 0; k < idx; k++) {
		s += v[k].len;
	}
	return s;
}

static size_t
hydro_sb_ovec_logical_off(const hydro_ovec *v, size_t idx)
{
	size_t k;
	size_t s = 0;

	for (k = 0; k < idx; k++) {
		s += v[k].len;
	}
	return s;
}

/* Input/output aliasing policy. The streams may be fully disjoint, or the
 * output may use the input payload region in place (descriptor boundaries may
 * differ). Every other overlap is rejected, and the header region can never
 * be an output target. For every shared physical byte the payload index must
 * be identical on both sides, which is what makes the read-before-write
 * streaming order safe. decrypt != 0 selects the decryptv offset convention
 * (the output stream has no header of its own, so the protected header is the
 * input one). */
static int
hydro_sb_alias_ok(const hydro_iovec *in, size_t in_n, const hydro_ovec *out, size_t out_n,
				  int decrypt)
{
	size_t i;
	size_t j;

	for (i = 0; i < in_n; i++) {
		size_t          is;
		const uint8_t *ip;

		if (in[i].len == 0) {
			continue;
		}
		is = hydro_sb_iovec_logical_off(in, i);
		ip = (const uint8_t *) in[i].base;
		for (j = 0; j < out_n; j++) {
			const uint8_t *op;
			const uint8_t *p0;
			size_t         in_lo;
			size_t         out_lo;

			if (out[j].len == 0) {
				continue;
			}
			op = (const uint8_t *) out[j].base;
			if (!hydro_sb_intersect(ip, in[i].len, op, out[j].len)) {
				continue;
			}
			p0     = ip > op ? ip : op;
			in_lo  = is + (size_t) (p0 - ip);
			out_lo = hydro_sb_ovec_logical_off(out, j) + (size_t) (p0 - op);
			if (decrypt) {
				/* the input header region can never be an output target */
				if (in_lo < hydro_secretbox_HEADERBYTES) {
					return -1;
				}
				if (in_lo - hydro_secretbox_HEADERBYTES != out_lo) {
					return -1; /* shifted / partial overlap */
				}
			} else {
				/* the output header region can never overwrite input bytes */
				if (out_lo < hydro_secretbox_HEADERBYTES) {
					return -1;
				}
				if (in_lo != out_lo - hydro_secretbox_HEADERBYTES) {
					return -1; /* shifted / partial overlap */
				}
			}
		}
	}
	return 0;
}

static void
hydro_sb_reader_init(hydro_sb_rstream *st, const hydro_iovec *v, size_t nitems, size_t off)
{
	size_t i     = 0;
	size_t start = 0;

	st->p    = NULL;
	st->left = 0;
	st->item = nitems;
	while (i < nitems) {
		size_t end = start + v[i].len;

		if (off < end) {
			size_t k = off - start;

			st->item = i;
			st->p    = (const uint8_t *) v[i].base + k;
			st->left = v[i].len - k;
			return;
		}
		start = end;
		i++;
	}
}

static void
hydro_sb_reader_advance(hydro_sb_rstream *st, const hydro_iovec *v, size_t nitems)
{
	do {
		st->item++;
	} while (st->item < nitems && v[st->item].len == 0);
	if (st->item < nitems) {
		st->p    = (const uint8_t *) v[st->item].base;
		st->left = v[st->item].len;
	} else {
		st->p    = NULL;
		st->left = 0;
	}
}

static void
hydro_sb_writer_init(hydro_sb_wstream *st, const hydro_ovec *v, size_t nitems, size_t off)
{
	size_t i     = 0;
	size_t start = 0;

	st->p    = NULL;
	st->left = 0;
	st->item = nitems;
	while (i < nitems) {
		size_t end = start + v[i].len;

		if (off < end) {
			size_t k = off - start;

			st->item = i;
			st->p    = (uint8_t *) v[i].base + k;
			st->left = v[i].len - k;
			return;
		}
		start = end;
		i++;
	}
}

static void
hydro_sb_writer_advance(hydro_sb_wstream *st, const hydro_ovec *v, size_t nitems)
{
	do {
		st->item++;
	} while (st->item < nitems && v[st->item].len == 0);
	if (st->item < nitems) {
		st->p    = (uint8_t *) v[st->item].base;
		st->left = v[st->item].len;
	} else {
		st->p    = NULL;
		st->left = 0;
	}
}

static uint8_t
hydro_sb_next(hydro_sb_rstream *st, const hydro_iovec *v, size_t nitems)
{
	uint8_t x = *st->p;

	if (--st->left == 0) {
		hydro_sb_reader_advance(st, v, nitems);
	} else {
		st->p++;
	}
	return x;
}

static void
hydro_sb_put(hydro_sb_wstream *st, const hydro_ovec *v, size_t nitems, uint8_t x)
{
	*st->p = x;
	if (--st->left == 0) {
		hydro_sb_writer_advance(st, v, nitems);
	} else {
		st->p++;
	}
}

static int
hydro_sb_gather(const hydro_iovec *v, size_t nitems, size_t off, uint8_t *dst, size_t n)
{
	hydro_sb_rstream st;
	size_t           i;

	hydro_sb_reader_init(&st, v, nitems, off);
	for (i = 0; i < n; i++) {
		if (st.left == 0) {
			return -1;
		}
		dst[i] = hydro_sb_next(&st, v, nitems);
	}
	return 0;
}

static int
hydro_sb_scatter(const hydro_ovec *v, size_t nitems, size_t off, const uint8_t *src, size_t n)
{
	hydro_sb_wstream st;
	size_t           i;

	hydro_sb_writer_init(&st, v, nitems, off);
	for (i = 0; i < n; i++) {
		if (st.left == 0) {
			return -1;
		}
		hydro_sb_put(&st, v, nitems, src[i]);
	}
	return 0;
}

/* First secretbox pass: absorb the message into the SIV state, one Gimli rate
 * block at a time, following the exact same sequence as the single-buffer
 * code. */
static void
hydro_sb_siv_feed(uint8_t buf[gimli_BLOCKBYTES], hydro_sb_rstream *in, const hydro_iovec *iv,
				  size_t in_n, size_t mlen)
{
	size_t full     = mlen / gimli_RATE;
	size_t leftover = mlen % gimli_RATE;
	size_t i;
	size_t j;

	for (i = 0; i < full; i++) {
		for (j = 0; j < gimli_RATE; j++) {
			buf[j] ^= hydro_sb_next(in, iv, in_n);
		}
		gimli_core_u8(buf, gimli_TAG_PAYLOAD);
	}
	for (j = 0; j < leftover; j++) {
		buf[j] ^= hydro_sb_next(in, iv, in_n);
	}
	gimli_pad_u8(buf, leftover, gimli_DOMAIN_XOF);
	gimli_core_u8(buf, gimli_TAG_PAYLOAD);
}

/* Second secretbox pass (encryption): stream ciphertext into the output
 * descriptor stream. The state update is byte-for-byte identical to
 * hydro_secretbox_xor_enc. */
static void
hydro_sb_xor_enc(uint8_t buf[gimli_BLOCKBYTES], hydro_sb_rstream *in, const hydro_iovec *iv,
				 size_t in_n, hydro_sb_wstream *out, const hydro_ovec *ov, size_t out_n,
				 size_t mlen)
{
	size_t full     = mlen / gimli_RATE;
	size_t leftover = mlen % gimli_RATE;
	size_t i;
	size_t j;

	for (i = 0; i < full; i++) {
		for (j = 0; j < gimli_RATE; j++) {
			uint8_t x = (uint8_t) (hydro_sb_next(in, iv, in_n) ^ buf[j]);

			hydro_sb_put(out, ov, out_n, x);
			buf[j] = x;
		}
		gimli_core_u8(buf, gimli_TAG_PAYLOAD);
	}
	for (j = 0; j < leftover; j++) {
		uint8_t x = (uint8_t) (hydro_sb_next(in, iv, in_n) ^ buf[j]);

		hydro_sb_put(out, ov, out_n, x);
		buf[j] = x;
	}
	gimli_pad_u8(buf, leftover, gimli_DOMAIN_AEAD);
	gimli_core_u8(buf, gimli_TAG_PAYLOAD);
}

/* Second secretbox pass (decryption): mirrors hydro_secretbox_xor_dec. */
static void
hydro_sb_xor_dec(uint8_t buf[gimli_BLOCKBYTES], hydro_sb_rstream *in, const hydro_iovec *iv,
				 size_t in_n, hydro_sb_wstream *out, const hydro_ovec *ov, size_t out_n,
				 size_t mlen)
{
	size_t full     = mlen / gimli_RATE;
	size_t leftover = mlen % gimli_RATE;
	size_t i;
	size_t j;

	for (i = 0; i < full; i++) {
		for (j = 0; j < gimli_RATE; j++) {
			uint8_t c = hydro_sb_next(in, iv, in_n);

			hydro_sb_put(out, ov, out_n, (uint8_t) (c ^ buf[j]));
			buf[j] = c;
		}
		gimli_core_u8(buf, gimli_TAG_PAYLOAD);
	}
	for (j = 0; j < leftover; j++) {
		uint8_t c = hydro_sb_next(in, iv, in_n);

		hydro_sb_put(out, ov, out_n, (uint8_t) (c ^ buf[j]));
		buf[j] = c;
	}
	gimli_pad_u8(buf, leftover, gimli_DOMAIN_AEAD);
	gimli_core_u8(buf, gimli_TAG_PAYLOAD);
}

int
hydro_secretbox_encryptv(hydro_ovec *out, size_t out_nitems, size_t *written,
						 const hydro_iovec *in, size_t in_nitems, uint64_t msg_id,
						 const char    ctx[hydro_secretbox_CONTEXTBYTES],
						 const uint8_t key[hydro_secretbox_KEYBYTES])
{
	_hydro_attr_aligned_(16) uint32_t state[gimli_BLOCKBYTES / 4];
	uint8_t                          *buf = (uint8_t *) (void *) state;
	uint8_t                           iv[hydro_secretbox_IVBYTES];
	uint8_t                           siv[hydro_secretbox_SIVBYTES];
	uint8_t                           mac[hydro_secretbox_MACBYTES];
	hydro_sb_rstream                  rin;
	hydro_sb_wstream                  wout;
	size_t                            mlen;
	size_t                            out_total;

	*written = 0;
	if (in_nitems > hydro_secretbox_IOV_MAX || out_nitems > hydro_secretbox_IOV_MAX) {
		return -1;
	}
	if (hydro_sb_iovec_check(in, in_nitems, &mlen) != 0 ||
		hydro_sb_ovec_check(out, out_nitems, &out_total) != 0 ||
		hydro_sb_ovec_disjoint(out, out_nitems) != 0 ||
		hydro_sb_alias_ok(in, in_nitems, out, out_nitems, 0) != 0) {
		return -1;
	}
	if (mlen > SIZE_MAX - hydro_secretbox_HEADERBYTES ||
		out_total < mlen + hydro_secretbox_HEADERBYTES) {
		return -1;
	}
	/* All rejections above happen before any output write or random draw. */
	hydro_random_buf(iv, sizeof iv);

	/* first pass: compute the SIV over the gathered plaintext */
	hydro_secretbox_setup(buf, msg_id, ctx, key, iv, gimli_TAG_KEY0);
	hydro_sb_reader_init(&rin, in, in_nitems, 0);
	hydro_sb_siv_feed(buf, &rin, in, in_nitems, mlen);
	hydro_secretbox_final(buf, key, gimli_TAG_FINAL0);
	COMPILER_ASSERT(hydro_secretbox_SIVBYTES <= gimli_CAPACITY);
	memcpy(siv, buf + gimli_RATE, hydro_secretbox_SIVBYTES);

	/* publish the SIV; the MAC slot is filled after the payload pass */
	if (hydro_sb_scatter(out, out_nitems, 0, siv, hydro_secretbox_SIVBYTES) != 0) {
		return -1;
	}

	/* second pass: encrypt the gathered plaintext into the scattered output */
	COMPILER_ASSERT(hydro_secretbox_SIVBYTES == hydro_secretbox_IVBYTES);
	hydro_secretbox_setup(buf, msg_id, ctx, key, siv, gimli_TAG_KEY);
	hydro_sb_reader_init(&rin, in, in_nitems, 0);
	hydro_sb_writer_init(&wout, out, out_nitems, hydro_secretbox_HEADERBYTES);
	hydro_sb_xor_enc(buf, &rin, in, in_nitems, &wout, out, out_nitems, mlen);

	hydro_secretbox_final(buf, key, gimli_TAG_FINAL);
	COMPILER_ASSERT(hydro_secretbox_MACBYTES <= gimli_CAPACITY);
	memcpy(mac, buf + gimli_RATE, hydro_secretbox_MACBYTES);
	if (hydro_sb_scatter(out, out_nitems, hydro_secretbox_SIVBYTES, mac,
						 hydro_secretbox_MACBYTES) != 0) {
		return -1;
	}
	*written = mlen + hydro_secretbox_HEADERBYTES;
	return 0;
}

int
hydro_secretbox_decryptv(hydro_ovec *out, size_t out_nitems, size_t *written,
						 const hydro_iovec *in, size_t in_nitems, uint64_t msg_id,
						 const char    ctx[hydro_secretbox_CONTEXTBYTES],
						 const uint8_t key[hydro_secretbox_KEYBYTES])
{
	_hydro_attr_aligned_(16) uint32_t state[gimli_BLOCKBYTES / 4];
	uint32_t                          pub_mac[hydro_secretbox_MACBYTES / 4];
	uint8_t                          *buf = (uint8_t *) (void *) state;
	uint8_t                           hdr[hydro_secretbox_HEADERBYTES];
	uint8_t                           scratch[gimli_RATE];
	hydro_ovec                        scratch_v[1];
	hydro_sb_rstream                  rin;
	hydro_sb_wstream                  wscratch;
	hydro_sb_wstream                  wout;
	size_t                            clen;
	size_t                            plen;
	size_t                            out_total;
	size_t                            full;
	size_t                            leftover;
	size_t                            i;
	size_t                            j;
	uint32_t                          cv;

	*written = 0;
	if (in_nitems > hydro_secretbox_IOV_MAX || out_nitems > hydro_secretbox_IOV_MAX) {
		return -1;
	}
	if (hydro_sb_iovec_check(in, in_nitems, &clen) != 0 ||
		hydro_sb_ovec_check(out, out_nitems, &out_total) != 0 ||
		hydro_sb_ovec_disjoint(out, out_nitems) != 0) {
		return -1;
	}
	if (clen < hydro_secretbox_HEADERBYTES) {
		return -1;
	}
	plen = clen - hydro_secretbox_HEADERBYTES;
	if (out_total < plen) {
		return -1;
	}
	if (hydro_sb_alias_ok(in, in_nitems, out, out_nitems, 1) != 0) {
		return -1;
	}
	/* From here on the message is structurally acceptable; still no caller
	 * output byte has been touched. */
	if (hydro_sb_gather(in, in_nitems, 0, hdr, sizeof hdr) != 0) {
		return -1;
	}
	memcpy(pub_mac, hdr + hydro_secretbox_SIVBYTES, sizeof pub_mac);

	/* Verification pass: decrypted bytes only land in a fixed-size stack
	 * scratch block, never in a caller buffer. */
	scratch_v[0].base = scratch;
	scratch_v[0].len  = sizeof scratch;
	COMPILER_ASSERT(hydro_secretbox_SIVBYTES == hydro_secretbox_IVBYTES);
	hydro_secretbox_setup(buf, msg_id, ctx, key, hdr, gimli_TAG_KEY);
	hydro_sb_reader_init(&rin, in, in_nitems, hydro_secretbox_HEADERBYTES);
	full     = plen / gimli_RATE;
	leftover = plen % gimli_RATE;
	for (i = 0; i < full; i++) {
		hydro_sb_writer_init(&wscratch, scratch_v, 1, 0);
		for (j = 0; j < gimli_RATE; j++) {
			uint8_t c = hydro_sb_next(&rin, in, in_nitems);

			hydro_sb_put(&wscratch, scratch_v, 1, (uint8_t) (c ^ buf[j]));
			buf[j] = c;
		}
		gimli_core_u8(buf, gimli_TAG_PAYLOAD);
	}
	hydro_sb_writer_init(&wscratch, scratch_v, 1, 0);
	for (j = 0; j < leftover; j++) {
		uint8_t c = hydro_sb_next(&rin, in, in_nitems);

		hydro_sb_put(&wscratch, scratch_v, 1, (uint8_t) (c ^ buf[j]));
		buf[j] = c;
	}
	gimli_pad_u8(buf, leftover, gimli_DOMAIN_AEAD);
	gimli_core_u8(buf, gimli_TAG_PAYLOAD);

	hydro_secretbox_final(buf, key, gimli_TAG_FINAL);
	COMPILER_ASSERT(hydro_secretbox_MACBYTES <= gimli_CAPACITY);
	COMPILER_ASSERT(gimli_RATE % 4 == 0);
	cv = hydro_mem_ct_cmp_u32(state + gimli_RATE / 4, pub_mac, hydro_secretbox_MACBYTES / 4);
	hydro_mem_ct_zero_u32(state, gimli_BLOCKBYTES / 4);
	if (cv != 0) {
		return -1; /* nothing was published */
	}

	/* The whole message authenticated: publish with a second pass. */
	hydro_secretbox_setup(buf, msg_id, ctx, key, hdr, gimli_TAG_KEY);
	hydro_sb_reader_init(&rin, in, in_nitems, hydro_secretbox_HEADERBYTES);
	hydro_sb_writer_init(&wout, out, out_nitems, 0);
	hydro_sb_xor_dec(buf, &rin, in, in_nitems, &wout, out, out_nitems, plen);
	*written = plen;
	return 0;
}
