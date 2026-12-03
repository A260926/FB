/*
 * Namespace group: independently parse the merged configuration record,
 * parameter set identifiers and every slice's PPS reference. The parser is
 * deliberately self-contained (no production headers) so it validates the
 * output rather than reusing the code that produced it.
 */

static size_t t_unescape(const unsigned char *eb, size_t n,
                        unsigned char *rb) {
    size_t i, o = 0; int zeros = 0;
    for (i = 0; i < n; i++) {
        if (zeros >= 2 && eb[i] <= 3) {
            REQUIRE(eb[i] == 3);
            zeros = 0;
            continue;
        }
        rb[o++] = eb[i];
        zeros = eb[i] ? 0 : zeros + 1;
    }
    return o;
}

typedef struct t_bitrd { const unsigned char *b; size_t pos; } t_bitrd;

static unsigned t_ue(t_bitrd *r) {
    unsigned zeros = 0, suffix = 0, i;
    while (((r->b[r->pos >> 3] >> (7 - (r->pos & 7))) & 1) == 0) {
        zeros++;
        r->pos++;
        REQUIRE(zeros <= 31);
    }
    r->pos++;
    for (i = 0; i < zeros; i++) {
        suffix = (suffix << 1)
               | ((r->b[r->pos >> 3] >> (7 - (r->pos & 7))) & 1);
        r->pos++;
    }
    return (1u << zeros) - 1 + suffix;
}

static unsigned t_sps_id(const unsigned char *nal, unsigned n) {
    unsigned char rb[4096];
    t_bitrd r;
    t_unescape(nal, n, rb);
    REQUIRE((nal[0] & 31) == 7);
    r.b = rb; r.pos = 32; /* header + profile/compat/level */
    return t_ue(&r);
}

static void t_pps_ids(const unsigned char *nal, unsigned n,
                      unsigned *pps_id, unsigned *sps_id) {
    unsigned char rb[4096];
    t_bitrd r;
    t_unescape(nal, n, rb);
    REQUIRE((nal[0] & 31) == 8);
    r.b = rb; r.pos = 8;
    *pps_id = t_ue(&r);
    *sps_id = t_ue(&r);
}

static unsigned t_slice_pps(const unsigned char *nal, unsigned n) {
    unsigned char rb[65536];
    t_bitrd r;
    unsigned t = nal[0] & 31;
    t_unescape(nal, n, rb);
    REQUIRE(t == 1 || t == 5);
    r.b = rb; r.pos = 8;
    (void)t_ue(&r); /* first_mb_in_slice */
    (void)t_ue(&r); /* slice_type */
    return t_ue(&r); /* pic_parameter_set_id */
}

typedef struct t_nal { unsigned char type; unsigned len; unsigned pps; } t_nal;

static unsigned t_media_nals(const flv_scan *s, const avcc_parse *a,
                             t_nal *out, unsigned max) {
    unsigned i, count = 0;
    for (i = 0; i < s->count; i++) {
        const unsigned char *body = s->pk[i].body;
        size_t pos = 5, n = s->pk[i].body_len;
        if (s->pk[i].type != 9 || body[1] != 1) continue;
        while (pos < n) {
            unsigned L;
            if (a->nal_len_size == 1) L = body[pos];
            else if (a->nal_len_size == 2)
                L = ((unsigned)body[pos] << 8) | body[pos + 1];
            else L = be32(body + pos);
            pos += a->nal_len_size;
            REQUIRE(L > 0 && pos + L <= n);
            REQUIRE(count < max);
            out[count].type = body[pos] & 31;
            out[count].len = L;
            out[count].pps = (out[count].type == 1 || out[count].type == 5)
                ? t_slice_pps(body + pos, L) : 0;
            count++;
            pos += L;
        }
        REQUIRE(pos == n);
    }
    return count;
}

static int case_ns_single_config(void) {
    size_t len, avcc_len;
    unsigned char *buf;
    flv_scan s;
    const unsigned char *avcc;
    unsigned i, configs = 0, ends = 0;

    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", "task_assets/red.flv", 400,
                   "task_assets/blue.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");

    buf = read_all(WORKDIR "/out.flv", &len);
    s = scan_flv(buf, len);
    for (i = 0; i < s.count; i++) {
        if (s.pk[i].type == 9 && s.pk[i].body[1] == 0) configs++;
        if (s.pk[i].type == 9 && s.pk[i].body[1] == 2) ends++;
    }
    TASK_CHECK(configs == 1);
    TASK_CHECK(ends == 0);

    avcc = find_avcc(&s, &avcc_len);
    TASK_CHECK(avcc != NULL);
    TASK_CHECK((avcc[4] & 3) == 3);
    TASK_CHECK(avcc[4] == 0xFF);
    free(buf);
    return 0;
}

static int case_ns_sps_identifiers(void) {
    size_t len, avcc_len, i;
    unsigned char *buf;
    flv_scan s;
    avcc_parse a;

    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", "task_assets/red.flv", 400,
                   "task_assets/blue.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");

    buf = read_all(WORKDIR "/out.flv", &len);
    s = scan_flv(buf, len);
    a = parse_avcc(find_avcc(&s, &avcc_len), avcc_len);
    TASK_CHECK(a.nsps == 2);
    for (i = 0; i < a.nsps; i++)
        TASK_CHECK(t_sps_id(a.sps[i].nal, a.sps[i].len) == i);
    free(buf);
    return 0;
}

static int case_ns_pps_links(void) {
    size_t len, avcc_len, i;
    unsigned char *buf;
    flv_scan s;
    avcc_parse a;
    unsigned sps_seen[32];

    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", "task_assets/red.flv", 400,
                   "task_assets/blue.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");

    buf = read_all(WORKDIR "/out.flv", &len);
    s = scan_flv(buf, len);
    a = parse_avcc(find_avcc(&s, &avcc_len), avcc_len);
    TASK_CHECK(a.npps == 2);
    memset(sps_seen, 0, sizeof(sps_seen));
    for (i = 0; i < a.nsps; i++)
        sps_seen[t_sps_id(a.sps[i].nal, a.sps[i].len)] = 1;
    for (i = 0; i < a.npps; i++) {
        unsigned pps_id, sps_id;
        t_pps_ids(a.pps[i].nal, a.pps[i].len, &pps_id, &sps_id);
        TASK_CHECK(pps_id == i);
        TASK_CHECK(sps_id < 32 && sps_seen[sps_id]);
    }
    free(buf);
    return 0;
}

static int case_ns_slice_refs(void) {
    size_t len, avcc_len, i;
    unsigned char *buf;
    flv_scan s;
    avcc_parse a;
    t_nal nals[1024];
    unsigned n, valid_pps[256];

    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", "task_assets/red.flv", 400,
                   "task_assets/blue.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");

    buf = read_all(WORKDIR "/out.flv", &len);
    s = scan_flv(buf, len);
    a = parse_avcc(find_avcc(&s, &avcc_len), avcc_len);
    memset(valid_pps, 0, sizeof(valid_pps));
    for (i = 0; i < a.npps; i++) {
        unsigned pps_id, sps_id;
        t_pps_ids(a.pps[i].nal, a.pps[i].len, &pps_id, &sps_id);
        valid_pps[pps_id] = 1;
    }
    n = t_media_nals(&s, &a, nals, 1024);
    TASK_CHECK(n >= 8);
    for (i = 0; i < n; i++) {
        if (nals[i].type == 1 || nals[i].type == 5)
            TASK_CHECK(nals[i].pps < 256 && valid_pps[nals[i].pps]);
        TASK_CHECK(nals[i].type == 1 || nals[i].type == 5
                   || nals[i].type == 6 || nals[i].type == 9
                   || nals[i].type == 12);
    }
    free(buf);
    return 0;
}

static int case_ns_length_variants(void) {
    size_t len, avcc_len;
    unsigned char *buf;
    flv_scan s;
    avcc_parse a;
    t_nal nals[1024];
    unsigned n;

    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", FIX "/red_l1.flv", 400,
                   FIX "/blue_l2.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");

    buf = read_all(WORKDIR "/out.flv", &len);
    s = scan_flv(buf, len);
    a = parse_avcc(find_avcc(&s, &avcc_len), avcc_len);
    TASK_CHECK(a.nal_len_size == 4);
    n = t_media_nals(&s, &a, nals, 1024);
    TASK_CHECK(n >= 8);
    free(buf);
    return 0;
}

static int case_ns_multi_param_sets(void) {
    size_t len, avcc_len, i;
    unsigned char *buf;
    flv_scan s;
    avcc_parse a;
    t_nal nals[1024];
    unsigned n, saw0 = 0, saw2 = 0;

    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", FIX "/red_multi.flv", 400,
                   "task_assets/blue.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");

    buf = read_all(WORKDIR "/out.flv", &len);
    s = scan_flv(buf, len);
    a = parse_avcc(find_avcc(&s, &avcc_len), avcc_len);
    TASK_CHECK(a.nsps == 3 && a.npps == 3);
    for (i = 0; i < a.nsps; i++)
        TASK_CHECK(t_sps_id(a.sps[i].nal, a.sps[i].len) == i);
    n = t_media_nals(&s, &a, nals, 1024);
    for (i = 0; i < n; i++) {
        if (nals[i].type == 1 || nals[i].type == 5) {
            TASK_CHECK(nals[i].pps == 0 || nals[i].pps == 2);
            if (nals[i].pps == 0) saw0 = 1;
            if (nals[i].pps == 2) saw2 = 1;
        }
    }
    TASK_CHECK(saw0 && saw2);
    free(buf);
    return 0;
}

#define NAMESPACE_CASES \
    CASE(namespace, ns, single_config) \
    CASE(namespace, ns, sps_identifiers) \
    CASE(namespace, ns, pps_links) \
    CASE(namespace, ns, slice_refs) \
    CASE(namespace, ns, length_variants) \
    CASE(namespace, ns, multi_param_sets)
