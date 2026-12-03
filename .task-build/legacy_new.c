/* The original non-partitioned entry keeps its exact baseline behaviour
 * (the task_support baseline fixture: non-flat I_PCM IDR + P-skip), built
 * with the shared C bit writer so the stream is byte-identical in intent. */
static int case_reference_legacy_baseline(void)
{
    static unsigned char expected[384];
    for (unsigned i = 0; i < 384; i++)
        expected[i] = (unsigned char)(i < 256 ? 32 + (i % 16) * 7 + (i / 16) * 3
                                            : i < 320 ? 64 + (i - 256) * 2
                                                      : 192 - (i - 320));

    PcBuf stream;
    PCBW b;
    PcNal nal;
    pc_buf_init(&stream);
    pc_bw_init(&b);

    /* SPS: profile 66 (Baseline), level 1.0, 1x1 MB, POC type 2 */
    pc_bw_bits(&b, 66, 8); pc_bw_bits(&b, 0, 8); pc_bw_bits(&b, 10, 8);
    pc_bw_ue(&b, 0); pc_bw_ue(&b, 0); pc_bw_ue(&b, 2); pc_bw_ue(&b, 1);
    pc_bw_bit(&b, 0); pc_bw_ue(&b, 0); pc_bw_ue(&b, 0);
    pc_bw_bit(&b, 1); pc_bw_bit(&b, 1); pc_bw_bit(&b, 0); pc_bw_bit(&b, 0);
    pc_bw_trail(&b);
    nal = pc_nal(0x67, &b); pc_buf_nal(&stream, &nal); pc_nal_free(&nal); pc_bw_free(&b);

    /* PPS: CAVLC, one slice group, constrained_intra_pred_flag=1 */
    pc_bw_init(&b);
    pc_bw_ue(&b, 0); pc_bw_ue(&b, 0); pc_bw_bit(&b, 0); pc_bw_bit(&b, 0);
    pc_bw_ue(&b, 0); pc_bw_ue(&b, 0); pc_bw_ue(&b, 0); pc_bw_bit(&b, 0);
    pc_bw_bits(&b, 0, 2);
    pc_bw_se(&b, 0); pc_bw_se(&b, 0); pc_bw_se(&b, 0);
    pc_bw_bit(&b, 1); pc_bw_bit(&b, 1); pc_bw_bit(&b, 0);
    pc_bw_trail(&b);
    nal = pc_nal(0x68, &b); pc_buf_nal(&stream, &nal); pc_nal_free(&nal); pc_bw_free(&b);

    /* IDR: single I_PCM MB carrying the non-flat expected pattern */
    pc_bw_init(&b);
    pc_bw_ue(&b, 0); pc_bw_ue(&b, 2); pc_bw_ue(&b, 0); pc_bw_bits(&b, 0, 4);
    pc_bw_ue(&b, 0); pc_bw_bit(&b, 0); pc_bw_bit(&b, 0); pc_bw_se(&b, 0);
    pc_bw_ue(&b, 1); pc_bw_ue(&b, 25);
    while (b.n % 8) pc_bw_bit(&b, 0);
    for (unsigned i = 0; i < 384; i++) pc_bw_bits(&b, expected[i], 8);
    pc_bw_trail(&b);
    nal = pc_nal(0x65, &b); pc_buf_nal(&stream, &nal); pc_nal_free(&nal); pc_bw_free(&b);

    /* P-skip referencing the IDR */
    pc_bw_init(&b);
    pc_bw_ue(&b, 0); pc_bw_ue(&b, 0); pc_bw_ue(&b, 0); pc_bw_bits(&b, 1, 4);
    pc_bw_bit(&b, 0); pc_bw_bit(&b, 0); pc_bw_bit(&b, 0); pc_bw_se(&b, 0);
    pc_bw_ue(&b, 1); pc_bw_ue(&b, 1);
    pc_bw_trail(&b);
    nal = pc_nal(0x41, &b); pc_buf_nal(&stream, &nal); pc_nal_free(&nal); pc_bw_free(&b);

    storage_t dec;
    TASK_CHECK(h264bsdInit(&dec, 1) == 0);
    unsigned at = 0, pictures = 0, headers = 0, turns = 0;
    u32 hash = 2166136261u;
    while (at < stream.len) {
        u32 read = 0, st;
        TASK_CHECK(++turns < 30);
        st = h264bsdDecode(&dec, stream.p + at, stream.len - at, 71, &read);
        TASK_CHECK(read <= stream.len - at);
        at += read;
        TASK_CHECK(st <= H264BSD_HDRS_RDY);
        if (st == H264BSD_HDRS_RDY) {
            TASK_CHECK(h264bsdPicWidth(&dec) == 1 && h264bsdPicHeight(&dec) == 1);
            headers++;
        }
        u32 id, idr, err; u8 *p;
        while ((p = h264bsdNextOutputPicture(&dec, &id, &idr, &err))) {
            TASK_CHECK(err == 0 && id == 71);
            TASK_CHECK(memcmp(p, expected, 384) == 0);
            for (unsigned i = 0; i < 384; i++) { hash ^= p[i]; hash *= 16777619u; }
            pictures++;
        }
    }
    h264bsdFlushBuffer(&dec);
    u32 id, idr, err; u8 *p;
    while ((p = h264bsdNextOutputPicture(&dec, &id, &idr, &err)))
        TASK_CHECK(memcmp(p, expected, 384) == 0);
    TASK_CHECK(headers == 1 && pictures == 2);
    TASK_CHECK(hash == 0xb2b6ffc5u);
    h264bsdShutdown(&dec);
    pc_buf_free(&stream);
    return 0;
}
