/*
 * Index group: AMF keyframe indices, rewritten tag lengths, timing rules,
 * the single-merged-avcC layout and the failed-stitch preservation rule.
 */

static int parse_kf_object(const unsigned char *p, const unsigned char *end,
                           const unsigned char **times,
                           const unsigned char **positions);

static const unsigned char *find_metadata_payload(const flv_scan *s,
                                                  size_t *plen) {
    unsigned i;
    for (i = 0; i < s->count; i++) {
        const unsigned char *b = s->pk[i].body;
        unsigned nlen;
        if (s->pk[i].type != 18) continue;
        if (s->pk[i].body_len < 3 + 10) continue;
        /* AMF string marker 0x02 precedes the 2-byte name length */
        if (b[0] != 0x02) continue;
        nlen = (b[1] << 8) | b[2];
        if (3 + nlen <= s->pk[i].body_len
            && nlen == 10 && !memcmp(b + 3, "onMetaData", 10)) {
            *plen = s->pk[i].body_len - 3 - nlen;
            return b + 3 + nlen;
        }
    }
    return NULL;
}

static int find_keyframe_arrays(const unsigned char *p, size_t len,
                                const unsigned char **times,
                                const unsigned char **positions) {
    const unsigned char *end = p + len;
    const unsigned char *q = p;
    /* the metadata payload is an AMF0 ECMA array: marker + 4-byte count */
    REQUIRE(q + 5 <= end && *q == 0x08);
    q += 5;
    while (q + 2 < end) {
        unsigned nlen;
        if (q[0] == 0 && q[1] == 0 && q[2] == 9) return 0;
        nlen = (q[0] << 8) | q[1];
        q += 2;
        if (q + nlen > end) return 0;
        if (nlen == 9 && !memcmp(q, "keyframes", 9)) {
            q += nlen;
            REQUIRE(q < end && *q == 0x03);
            q++;
            return parse_kf_object(q, end, times, positions);
        }
        q = amf_skip(q + nlen, end);
        if (q == NULL) return 0;
    }
    return 0;
}

static int parse_kf_object(const unsigned char *p, const unsigned char *end,
                           const unsigned char **times,
                           const unsigned char **positions) {
    const unsigned char *t = NULL, *f = NULL;
    while (p + 3 <= end) {
        unsigned nlen;
        const unsigned char **target;
        if (p[0] == 0 && p[1] == 0 && p[2] == 9) break;
        nlen = (p[0] << 8) | p[1];
        p += 2;
        if (p + nlen > end) return 0;
        if (nlen == 5 && !memcmp(p, "times", 5)) target = &t;
        else if (nlen == 13 && !memcmp(p, "filepositions", 13)) target = &f;
        else target = NULL;
        p += nlen;
        if (p >= end || *p != 0x0A) return 0;
        p++;                                    /* strict-array marker */
        if (p + 4 > end) return 0;
        if (target) *target = p;                /* 4-byte count location */
        {
            unsigned long c = ((unsigned long)p[0] << 24) | (p[1] << 16)
                            | (p[2] << 8) | p[3];
            p += 4;                             /* first number element */
            while (c--) {
                if (p + 9 > end || *p != 0x00) return 0;
                p += 9;
            }
        }
    }
    if (t == NULL || f == NULL)
        return 0;
    *times = t;
    *positions = f;
    return 1;
}

/* stored pointers target the 4-byte count that precedes the elements */
static unsigned strict_array_count(const unsigned char *p) {
    return ((unsigned)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}
static double array_number(const unsigned char *p, unsigned idx) {
    const unsigned char *q = p + 4 + (size_t)idx * 9;
    unsigned long long bits = 0;
    int k;
    REQUIRE(*q == 0x00);
    for (k = 0; k < 8; k++) bits = (bits << 8) | q[1 + k];
    {
        double d;
        memcpy(&d, &bits, 8);
        return d;
    }
}

static int case_index_keyframe_positions(void) {
    size_t len, plen;
    unsigned char *buf;
    flv_scan s;
    const unsigned char *payload, *times, *positions;
    unsigned i, idr_tags = 0, idr_seen = 0;

    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", "task_assets/red.flv", 400,
                   "task_assets/blue.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");

    buf = read_all(WORKDIR "/out.flv", &len);
    s = scan_flv(buf, len);
    for (i = 0; i < s.count; i++)
        if (s.pk[i].type == 9 && s.pk[i].body[1] == 1
            && (s.pk[i].body[0] >> 4) == 1) idr_tags++;

    payload = find_metadata_payload(&s, &plen);
    TASK_CHECK(payload != NULL);
    TASK_CHECK(find_keyframe_arrays(payload, plen, &times, &positions));
    TASK_CHECK(strict_array_count(times) == idr_tags);
    TASK_CHECK(strict_array_count(positions) == idr_tags);
    TASK_CHECK(idr_tags == 2);

    TASK_CHECK(array_number(times, 0) == 0.0);
    TASK_CHECK(double_near(array_number(times, 1), 0.4));

    for (i = 0; i < idr_tags; i++) {
        double pos = array_number(positions, i);
        size_t off = (size_t)pos;
        TASK_CHECK(off + 11 < len);
        TASK_CHECK(buf[off] == 9);
        TASK_CHECK((buf[off + 11] >> 4) == 1);
        TASK_CHECK(buf[off + 12] == 1);
        idr_seen++;
    }
    TASK_CHECK(idr_seen == 2);
    free(buf);
    return 0;
}

static int case_index_rewritten_lengths_prevsize(void) {
    size_t len, avcc_len;
    unsigned char *buf;
    flv_scan s;
    avcc_parse a;
    unsigned i;

    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", "task_assets/red.flv", 400,
                   "task_assets/blue.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");

    buf = read_all(WORKDIR "/out.flv", &len);
    s = scan_flv(buf, len);
    a = parse_avcc(find_avcc(&s, &avcc_len), avcc_len);

    for (i = 0; i < s.count; i++) {
        const unsigned char *b = s.pk[i].body;
        size_t pos = 5, n = s.pk[i].body_len;
        if (s.pk[i].type != 9 || b[1] != 1) continue;
        while (pos < n) {
            unsigned L = be32(b + pos);
            pos += 4;
            TASK_CHECK(L > 0 && pos + L <= n);
            pos += L;
        }
        TASK_CHECK(pos == n);
    }
    TASK_CHECK(a.nal_len_size == 4);
    free(buf);
    return 0;
}

static int case_index_timing_offsets(void) {
    size_t len;
    unsigned char *buf;
    flv_scan s;
    unsigned i, video = 0;
    int32_t first_cts = 0;
    int have_cts = 0;

    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", "task_assets/red.flv", 400,
                   "task_assets/blue.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");

    buf = read_all(WORKDIR "/out.flv", &len);
    s = scan_flv(buf, len);
    for (i = 0; i < s.count; i++) {
        const unsigned char *b = s.pk[i].body;
        if (s.pk[i].type != 9 || b[1] != 1) continue;
        if (video == 0) {
            TASK_CHECK(s.pk[i].ts == 0);
            first_cts = sbe24(b + 2);
            have_cts = 1;
        }
        if (video == 4)
            TASK_CHECK(s.pk[i].ts == 400);
        TASK_CHECK(have_cts && sbe24(b + 2) == first_cts);
        video++;
    }
    TASK_CHECK(video == 8);
    TASK_CHECK(s.pk[s.count - 1].ts < 800);
    free(buf);
    return 0;
}

static int case_index_metadata_values(void) {
    size_t len, plen;
    unsigned char *buf;
    flv_scan s;
    const unsigned char *payload;
    double duration, filesize, width, height;

    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", "task_assets/red.flv", 400,
                   "task_assets/blue.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");

    buf = read_all(WORKDIR "/out.flv", &len);
    s = scan_flv(buf, len);
    payload = find_metadata_payload(&s, &plen);
    TASK_CHECK(payload != NULL);
    TASK_CHECK(amf_find_number(payload, payload + plen, "duration",
                               &duration));
    TASK_CHECK(amf_find_number(payload, payload + plen, "filesize",
                               &filesize));
    TASK_CHECK(amf_find_number(payload, payload + plen, "width", &width));
    TASK_CHECK(amf_find_number(payload, payload + plen, "height", &height));
    TASK_CHECK(double_near(duration, 0.8));
    TASK_CHECK((uint64_t)filesize == len);
    TASK_CHECK(width == 32 && height == 32);
    free(buf);
    return 0;
}

static int case_index_rejected_stitch_keeps_output(void) {
    size_t old_len, new_len;
    unsigned char *old_buf, *new_buf;

    setup_workdir();
    write_manifest(WORKDIR "/ok.tsv", "task_assets/red.flv", 400,
                   "task_assets/blue.flv", 400);
    stitch_ok(WORKDIR "/ok.tsv", WORKDIR "/keep.flv");
    old_buf = read_all(WORKDIR "/keep.flv", &old_len);

    write_manifest(WORKDIR "/bad.tsv", "task_assets/red.flv", 400,
                   FIX "/blue_idrflag.flv", 400);
    stitch_fail(WORKDIR "/bad.tsv", WORKDIR "/keep.flv");

    new_buf = read_all(WORKDIR "/keep.flv", &new_len);
    TASK_CHECK(new_len == old_len);
    TASK_CHECK(!memcmp(old_buf, new_buf, old_len));
    free(old_buf);
    free(new_buf);
    return 0;
}

#define INDEX_CASES \
    CASE(index, index, keyframe_positions) \
    CASE(index, index, rewritten_lengths_prevsize) \
    CASE(index, index, timing_offsets) \
    CASE(index, index, metadata_values) \
    CASE(index, index, rejected_stitch_keeps_output)
