/*
 * Media group: real CLI stitching followed by single-context h264bsd
 * boundary decoding. Every output frame's cropped visible hash is compared
 * against the independently decoded reference segments.
 */

static int media_compare_two(const char *a, const char *b,
                             unsigned da, unsigned db) {
    uint64_t ha[SD_MAX_TAGS], hb[SD_MAX_TAGS], hout[SD_MAX_TAGS];
    unsigned na, nb, nout, flushes, i;
    unsigned boundaries[2];

    na = sd_visible_reference(a, ha, SD_MAX_TAGS);
    nb = sd_visible_reference(b, hb, SD_MAX_TAGS);
    REQUIRE(na > 0 && nb > 0);

    boundaries[0] = da;
    nout = sd_boundary_decode(WORKDIR "/out.flv", boundaries, 1,
                               hout, SD_MAX_TAGS, &flushes);
    TASK_CHECK(nout == na + nb);
    TASK_CHECK(flushes == 1);
    for (i = 0; i < na; i++)
        TASK_CHECK(hout[i] == ha[i]);
    for (i = 0; i < nb; i++)
        TASK_CHECK(hout[na + i] == hb[i]);
    (void)db;
    return 0;
}

static int case_media_red_blue_eight_frames(void) {
    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", "task_assets/red.flv", 400,
                   "task_assets/blue.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");
    media_compare_two("task_assets/red.flv", "task_assets/blue.flv", 400, 400);
    return 0;
}

static int case_media_poc_type_zero(void) {
    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", FIX "/red_poc0.flv", 400,
                   FIX "/blue_poc0.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");
    media_compare_two(FIX "/red_poc0.flv", FIX "/blue_poc0.flv", 400, 400);
    return 0;
}

static int case_media_dpb_capacity_change(void) {
    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", FIX "/dpb_lo_strip.flv", 400,
                   FIX "/dpb_hi_strip.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");
    media_compare_two(FIX "/dpb_lo_strip.flv", FIX "/dpb_hi_strip.flv",
                      400, 400);
    return 0;
}

static int case_media_coded_size_crop_change(void) {
    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", FIX "/crop_red.flv", 400,
                   FIX "/crop_blue.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");
    media_compare_two(FIX "/crop_red.flv", FIX "/crop_blue.flv", 400, 400);
    return 0;
}

static int case_media_length_field_widths(void) {
    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", FIX "/red_l1.flv", 400,
                   FIX "/blue_l2.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");
    media_compare_two(FIX "/red_l1.flv", FIX "/blue_l2.flv", 400, 400);
    return 0;
}

static int case_media_single_context_contract(void) {
    uint64_t hout[SD_MAX_TAGS], href[SD_MAX_TAGS];
    unsigned nout, flushes, nref, i;
    unsigned boundaries[1] = {400};

    setup_workdir();
    write_manifest(WORKDIR "/m.tsv", "task_assets/red.flv", 400,
                   "task_assets/blue.flv", 400);
    stitch_ok(WORKDIR "/m.tsv", WORKDIR "/out.flv");

    nout = sd_boundary_decode(WORKDIR "/out.flv", boundaries, 1,
                               hout, SD_MAX_TAGS, &flushes);
    TASK_CHECK(flushes == 1 && nout == 8);

    nref = sd_visible_reference("task_assets/red.flv", href, SD_MAX_TAGS);
    TASK_CHECK(nref == 4);
    for (i = 0; i < 4; i++) TASK_CHECK(hout[i] == href[i]);
    nref = sd_visible_reference("task_assets/blue.flv", href, SD_MAX_TAGS);
    TASK_CHECK(nref == 4);
    for (i = 0; i < 4; i++) TASK_CHECK(hout[4 + i] == href[i]);
    return 0;
}

#define MEDIA_CASES \
    CASE(media, media, red_blue_eight_frames) \
    CASE(media, media, poc_type_zero) \
    CASE(media, media, dpb_capacity_change) \
    CASE(media, media, coded_size_crop_change) \
    CASE(media, media, length_field_widths) \
    CASE(media, media, single_context_contract)
