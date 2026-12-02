/*
 * Preview snapshot API test.
 *
 * Builds a small synthetic SMK in memory (palette deltas, an empty-audio
 * record, a ring transition block and several keyframes) and compares the
 * preview snapshots against the reference linear playback, across:
 *   - smk_open_memory            (all chunks resident)
 *   - smk_open_filepointer DISK  (FILE* + chunk offsets)
 *   - smk_open_memory_stream     (chunks fed one at a time via smk_set_chunk)
 *
 * Replay-count expectations are hand-traced: every entry into a compressed
 * block counts (anchor palette probes included); serving a complete cache
 * costs zero.
 */
#include "smacker.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

using V = std::vector<unsigned char>;

struct Bits {
	V v;
	unsigned n = 0;
	void put(int x) { if (n % 8 == 0) v.push_back(0); v.back() |= (x & 1) << (n++ % 8); }
	void val(unsigned x, int k) { for (int i = 0; i < k; i++) put(x >> i); }
};

static void u32(V & v, unsigned x) { for (int i = 0; i < 4; i++) v.push_back((x >> (8 * i)) & 0xFF); }

static const unsigned W = 4, H = 4, NF = 5; /* logical frames; +1 ring block */

/* full, self-contained palette record (256 direct set-color entries) */
static V pal_full(unsigned char tag)
{
	V r;
	r.push_back(193); /* (1 + 256*3 + 3 pad) / 4 = 193 */
	for (int i = 0; i < 256; i++) {
		r.push_back((unsigned char)((i + tag) & 0x3F));
		r.push_back((unsigned char)((i * 2 + tag) & 0x3F));
		r.push_back((unsigned char)(tag & 0x3F));
	}
	while (r.size() < 772) r.push_back(0);
	return r;
}

/* incremental palette: skip entry 0 (inherit), direct-set the other 255.
	It sits on a video keyframe but is NOT a self-contained anchor. */
static V pal_increment()
{
	V r;
	r.push_back(192); /* (1 + 1 + 255*3 + 1 pad) / 4 = 192 */
	r.push_back(0x80); /* skip block: entry 0 inherited from previous palette */
	for (int i = 1; i < 256; i++) {
		r.push_back(0x20);
		r.push_back(0x10);
		r.push_back(0x05);
	}
	while (r.size() < 768) r.push_back(0);
	return r;
}

/* one-bit video block: 0 -> solid color 5, 1 -> solid color 9 */
static V video_block(unsigned color9)
{
	Bits b;
	b.put(color9 ? 1 : 0);
	V r = b.v;
	while (r.size() < 4) r.push_back(0);
	return r;
}

static V build_smk()
{
	/* huffman tree chunk: three empty trees + a TYPE tree whose two leaves
		are solid blocks 0x0503 (color 5) and 0x0903 (color 9). */
	Bits t;
	for (int i = 0; i < 3; i++) { t.put(0); t.put(0); } /* absent trees: present=0,end=0 */
	t.put(1);                                   /* TYPE tree present */
	/* low8 tree: single leaf = 3 (present, leaf, value 3, end) */
	t.put(1); t.put(0); t.val(3, 8); t.put(0);
	/* hi8 tree: root branch, leaves 5 (left) and 9 (right) */
	t.put(1);
	t.put(1); t.put(0); t.val(5, 8); t.put(0); t.val(9, 8);
	t.put(0);
	for (int i = 0; i < 6; i++) t.val(0xFF, 8);   /* escape cache values */
	/* huff16 rec: root branch; left leaf (hi8 select 0 -> 5);
		right leaf (hi8 select 1 -> 9); end tag */
	t.put(1);
	t.put(0); t.put(0);
	t.put(0); t.put(1);
	t.put(0);

	V data;
	data.insert(data.end(), {'S', 'M', 'K', '4'});
	u32(data, W); u32(data, H); u32(data, NF);
	u32(data, 100);                 /* frame rate */
	u32(data, 0x01);                /* flags: ring frame present */
	for (int i = 0; i < 7; i++) u32(data, 0);  /* max audio buffers */
	u32(data, (unsigned)t.v.size());
	u32(data, 0); u32(data, 0); u32(data, 0); u32(data, 24); /* tree alloc sizes */
	for (int i = 0; i < 8; i++) u32(data, 0);  /* audio rates + dummy */

	V chunks[6];
	bool key[6] = {true, false, true, true, true, false};
	/* frame 4 carries a palette plus a header-only (zero-data) audio
		record: the empty-audio case, whose reported size must be 0 */
	unsigned char ftype[6] = {0x01, 0x02, 0x01, 0x01, 0x03, 0x00};

	chunks[0] = pal_full(1);
	{ V v = video_block(0); chunks[0].insert(chunks[0].end(), v.begin(), v.end()); }
	/* frame 1: audio record for track 0 (12-byte record = 4 hdr + 8 data),
		no palette: exercises non-empty audio-metadata parsing */
	u32(chunks[1], 12);
	for (int i = 0; i < 8; i++) chunks[1].push_back((unsigned char)(0xA0 + i));
	{ V v = video_block(1); chunks[1].insert(chunks[1].end(), v.begin(), v.end()); }
	chunks[2] = pal_increment();
	{ V v = video_block(0); chunks[2].insert(chunks[2].end(), v.begin(), v.end()); }
	chunks[3] = pal_full(7);
	{ V v = video_block(1); chunks[3].insert(chunks[3].end(), v.begin(), v.end()); }
	chunks[4] = pal_full(13);
	u32(chunks[4], 4); /* empty audio record: header only, zero payload bytes */
	{ V v = video_block(0); chunks[4].insert(chunks[4].end(), v.begin(), v.end()); }
	chunks[5] = video_block(1);        /* ring transition block */

	for (int i = 0; i < 6; i++)
		while (chunks[i].size() % 4) chunks[i].push_back(0);

	for (int i = 0; i < 6; i++)
		u32(data, (unsigned)chunks[i].size() | (key[i] ? 1 : 0));
	for (int i = 0; i < 6; i++)
		data.push_back(ftype[i]);

	data.insert(data.end(), t.v.begin(), t.v.end());
	for (int i = 0; i < 6; i++)
		data.insert(data.end(), chunks[i].begin(), chunks[i].end());

	return data;
}

struct Ref { std::vector<V> img, pal; };

/* decode every logical frame linearly with the playback handle.
	The handle is left positioned at the last logical frame (NF-1). */
static Ref linear_reference(smk s)
{
	Ref r;
	assert(smk_enable_video(s, 1) == 0);
	assert(smk_first(s) == SMK_MORE);
	for (unsigned long f = 0; f < NF; f++) {
		const unsigned char * im = smk_get_video(s);
		const unsigned char * pa = smk_get_palette(s);
		r.img.emplace_back(im, im + W * H);
		r.pal.emplace_back(pa, pa + 768);
		if (f + 1 < NF) assert(smk_next(s) == SMK_MORE);
	}
	return r;
}

/* expect_replayed < 0 means "do not assert the exact count" */
static void check_frame(smk_preview pv, const Ref & ref, unsigned long frame,
	unsigned long budget, char expect, long expect_replayed,
	unsigned long expect_audio0)
{
	smk_preview_result * res = nullptr;
	unsigned long replayed = 999;
	char rc = smk_preview_get(pv, frame, budget, &res, &replayed);
	assert(rc == expect);
	assert(replayed <= budget || rc != SMK_PREVIEW_OK);
	if (rc != SMK_PREVIEW_OK) {
		assert(res == nullptr);
		return;
	}
	assert(res);
	if (expect_replayed >= 0)
		assert((long)replayed == expect_replayed);
	assert(res->frame == frame && res->w == W && res->h == H);
	assert(res->image && res->palette);
	assert(memcmp(res->image, ref.img[frame].data(), W * H) == 0);
	assert(memcmp(res->palette, ref.pal[frame].data(), 768) == 0);
	assert(res->audio_size[0] == expect_audio0);
	for (int t = 1; t < 7; t++) assert(res->audio_size[t] == 0);
	smk_preview_result_free(res);
}

static void run_scenarios(const V & blob, const Ref & ref)
{
	smk s = smk_open_memory(blob.data(), (unsigned long)blob.size());
	assert(s);

	/* drive real playback first so the handle has a position and buffers
		that the preview work must not disturb */
	assert(smk_enable_video(s, 1) == 0);
	assert(smk_first(s) == SMK_MORE);
	for (unsigned long f = 1; f < NF; f++)
		assert(smk_next(s) == SMK_MORE);

	smk_preview pv = smk_preview_open(s);
	assert(pv);

	/* ring block is not a logical frame; bad args are rejected */
	smk_preview_result * res = nullptr;
	assert(smk_preview_get(pv, NF, 100, &res, nullptr) == SMK_PREVIEW_BADARG);
	assert(smk_preview_get(nullptr, 0, 100, &res, nullptr) == SMK_PREVIEW_BADARG);

	/* forward previews on a fresh instance */
	check_frame(pv, ref, 0, 10, SMK_PREVIEW_OK, 1, 0);  /* replay block 0, cache anchor */
	check_frame(pv, ref, 1, 10, SMK_PREVIEW_OK, 1, 8);  /* anchor 0 cached: 1 replay */
	check_frame(pv, ref, 2, 10, SMK_PREVIEW_OK, 3, 0);  /* probe(1) + replay 1..2 (2) */
	check_frame(pv, ref, 3, 10, SMK_PREVIEW_OK, 2, 0);  /* probe(1) + replay(1) */
	check_frame(pv, ref, 4, 10, SMK_PREVIEW_OK, 2, 0);

	/* zero budget: only a fully cached frame may be served */
	check_frame(pv, ref, 4, 0, SMK_PREVIEW_OK, 0, 0);
	check_frame(pv, ref, 2, 0, SMK_PREVIEW_BUDGET, 0, 0);

	/* budget pressure on a fresh instance: frame 3 needs probe + replay */
	smk_preview_close(pv);
	pv = smk_preview_open(s);
	check_frame(pv, ref, 3, 0, SMK_PREVIEW_BUDGET, 0, 0);
	check_frame(pv, ref, 3, 1, SMK_PREVIEW_BUDGET, 1, 0); /* probe only */
	/* the anchor proven above is retained metadata: this request enters
		only the one replay block and honestly reports 1 */
	check_frame(pv, ref, 3, 2, SMK_PREVIEW_OK, 1, 0);
	check_frame(pv, ref, 3, 0, SMK_PREVIEW_OK, 0, 0); /* now complete cache */

	/* backward previews on a fresh instance */
	smk_preview_close(pv);
	pv = smk_preview_open(s);
	check_frame(pv, ref, 4, 10, SMK_PREVIEW_OK, 2, 0);
	check_frame(pv, ref, 3, 10, SMK_PREVIEW_OK, 2, 0);
	check_frame(pv, ref, 2, 10, SMK_PREVIEW_OK, 4, 0); /* probe(1)+replay 0..2 (3) */
	check_frame(pv, ref, 1, 10, SMK_PREVIEW_OK, 1, 8); /* anchor 0 cached */
	check_frame(pv, ref, 0, 10, SMK_PREVIEW_OK, 0, 0); /* anchor served from cache */

	/* two-slot LRU eviction across the three anchors (0, 3, 4) */
	smk_preview_close(pv);
	pv = smk_preview_open(s);
	check_frame(pv, ref, 4, 10, SMK_PREVIEW_OK, 2, 0);
	check_frame(pv, ref, 3, 10, SMK_PREVIEW_OK, 2, 0);
	check_frame(pv, ref, 0, 10, SMK_PREVIEW_OK, 1, 0); /* evicts anchor 4 */
	check_frame(pv, ref, 4, 1,  SMK_PREVIEW_OK, 1, 0); /* metadata known: 1 replay */
	check_frame(pv, ref, 3, 1,  SMK_PREVIEW_OK, 1, 0);

	/* result independence: hold a result across cache churn and close */
	smk_preview_result * kept = nullptr;
	unsigned long rep = 0;
	assert(smk_preview_get(pv, 1, 10, &kept, &rep) == SMK_PREVIEW_OK);
	V kept_img(kept->image, kept->image + W * H);
	V kept_pal(kept->palette, kept->palette + 768);
	for (unsigned long f = 0; f < NF; f++) {
		smk_preview_result * tmp = nullptr;
		assert(smk_preview_get(pv, f, 10, &tmp, nullptr) == SMK_PREVIEW_OK);
		smk_preview_result_free(tmp);
	}
	smk_preview_close(pv);
	assert(memcmp(kept_img.data(), ref.img[1].data(), W * H) == 0);
	assert(memcmp(kept_pal.data(), ref.pal[1].data(), 768) == 0);
	smk_preview_result_free(kept);

	/* playback handle cursor and buffers were never disturbed by previews */
	unsigned long cur = 999;
	assert(smk_info_all(s, &cur, nullptr, nullptr, nullptr) == 0);
	assert(cur == NF - 1);
	assert(memcmp(smk_get_video(s), ref.img[NF - 1].data(), W * H) == 0);
	assert(memcmp(smk_get_palette(s), ref.pal[NF - 1].data(), 768) == 0);

	smk_close(s);
	printf("PREVIEW_SCENARIOS_OK (memory)\n");
}

static void test_memory_stream(const V & blob, const Ref & ref)
{
	smk s = smk_open_memory_stream(blob.data(), (unsigned long)blob.size());
	assert(s);
	smk_preview pv = smk_preview_open(s);

	/* nothing supplied yet: missing chunk, no block parsed */
	check_frame(pv, ref, 2, 10, SMK_PREVIEW_MISSING, 0, 0);

	/* parse chunk boundaries straight from the synthesized header */
	const unsigned char * p = blob.data();
	unsigned long off = 4 + 13 * 4 + 4 * 4 + 8 * 4; /* first frame-size dword */
	unsigned long sizes[6];
	for (int i = 0; i < 6; i++) {
		unsigned long v = (unsigned long)p[off] | (p[off+1]<<8) | (p[off+2]<<16) | ((unsigned long)p[off+3]<<24);
		sizes[i] = v & ~3ul; off += 4;
	}
	off += 6; /* frame type bytes */
	/* huff-tree size dword follows the 5 video + 7 audio-max dwords (12) */
	unsigned long tree_sz = (unsigned long)p[4 + 12*4] | (p[4+12*4+1]<<8) |
		(p[4+12*4+2]<<16) | ((unsigned long)p[4+12*4+3]<<24);
	off += tree_sz;
	unsigned long chunk_off[6];
	for (int i = 0; i < 6; i++) { chunk_off[i] = off; off += sizes[i]; }

	/* feed only chunks 0..1 dynamically: frame 2 stays unreachable */
	for (int i = 0; i <= 1; i++)
		assert(smk_set_chunk(s, i, const_cast<unsigned char *>(blob.data() + chunk_off[i])) == 0);
	check_frame(pv, ref, 2, 10, SMK_PREVIEW_MISSING, -1, 0);

	/* supply the rest: every frame now matches the linear reference */
	for (int i = 2; i < 6; i++)
		assert(smk_set_chunk(s, i, const_cast<unsigned char *>(blob.data() + chunk_off[i])) == 0);
	for (unsigned long f = 0; f < NF; f++)
		check_frame(pv, ref, f, 10, SMK_PREVIEW_OK, -1, f == 1 ? 8 : 0);

	/* a late-arriving chunk on a fresh stream instance */
	smk_preview_close(pv);
	smk_close(s);
	s = smk_open_memory_stream(blob.data(), (unsigned long)blob.size());
	assert(s);
	pv = smk_preview_open(s);
	check_frame(pv, ref, 4, 10, SMK_PREVIEW_MISSING, 0, 0);
	for (int i = 0; i < 6; i++)
		smk_set_chunk(s, i, const_cast<unsigned char *>(blob.data() + chunk_off[i]));
	check_frame(pv, ref, 4, 10, SMK_PREVIEW_OK, -1, 0);

	smk_preview_close(pv);
	smk_close(s);
	printf("PREVIEW_MEMORY_STREAM_OK\n");
}

static void test_disk(const V & blob, const Ref & ref)
{
	const char * tmpdir = getenv("TMPDIR");
	std::string base = std::string(tmpdir ? tmpdir : "/tmp") + "/smk_preview_XXXXXX";
	char tmpl[256];
	snprintf(tmpl, sizeof(tmpl), "%s", base.c_str());
	int fd = mkstemp(tmpl);
	assert(fd >= 0);
	FILE * fp = fdopen(fd, "wb");
	assert(fp);
	fwrite(blob.data(), 1, blob.size(), fp);
	fclose(fp);

	fp = fopen(tmpl, "rb");
	assert(fp);
	smk s = smk_open_filepointer(fp, SMK_MODE_DISK);
	assert(s);
	smk_preview pv = smk_preview_open(s);

	for (unsigned long f = 0; f < NF; f++)
		check_frame(pv, ref, f, 10, SMK_PREVIEW_OK, -1, f == 1 ? 8 : 0);

	/* a cached re-serve performs no file IO and does not move the cursor */
	long pos_before = ftell(fp);
	check_frame(pv, ref, 4, 0, SMK_PREVIEW_OK, 0, 0);
	assert(ftell(fp) == pos_before);

	/* disk mode still honors budgets and reports honest counts */
	smk_preview_close(pv);
	pv = smk_preview_open(s);
	check_frame(pv, ref, 2, 2, SMK_PREVIEW_BUDGET, -1, 0);
	check_frame(pv, ref, 2, 10, SMK_PREVIEW_OK, -1, 0);

	smk_preview_close(pv);
	smk_close(s); /* closes fp */
	remove(tmpl);
	printf("PREVIEW_DISK_OK\n");
}

int main()
{
	V blob = build_smk();

	smk ref_smk = smk_open_memory(blob.data(), (unsigned long)blob.size());
	assert(ref_smk);
	Ref ref = linear_reference(ref_smk);
	/* solid-color frames: 5,9,5,9,5 */
	const unsigned char expect_color[NF] = {5, 9, 5, 9, 5};
	for (unsigned long f = 0; f < NF; f++)
		for (unsigned i = 0; i < W * H; i++)
			assert(ref.img[f][i] == expect_color[f]);
	smk_close(ref_smk);

	run_scenarios(blob, ref);
	test_memory_stream(blob, ref);
	test_disk(blob, ref);
	printf("ALL_PREVIEW_TESTS_PASS frames=%u ring=1\n", NF);
	return 0;
}
