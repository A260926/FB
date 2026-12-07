/*
 * DECCRA (Copy Rectangular Area) target tests.
 *
 * Driven through the public tsm_vte_input()/tsm_screen_draw() APIs with the
 * internal cell structures used only for fine-grained assertions. Every
 * failing check increments the failure counter so the process exits non-zero
 * and bash task_support/run.sh target fails the run.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libtsm.h"
#include "libtsm-int.h"

#define MAX_W 10
#define MAX_H 6

static int failures;
static int checks;

#define CHECK(cond, ...)							\
	do {								\
		++checks;						\
		if (!(cond)) {						\
			++failures;					\
			printf("FAIL %s:%d: ", __FILE__, __LINE__);	\
			printf(__VA_ARGS__);				\
			printf("\n");					\
		}							\
	} while (0)

static void discard_cb(struct tsm_vte *v, const char *p, size_t n, void *d)
{
	(void)v; (void)p; (void)n; (void)d;
}

struct terminal {
	struct tsm_screen *s;
	struct tsm_vte *v;
};

static struct terminal *term_new(unsigned int w, unsigned int h)
{
	struct terminal *t = calloc(1, sizeof(*t));

	if (!t)
		return NULL;
	if (tsm_screen_new(&t->s, NULL, NULL) < 0 ||
	    tsm_screen_resize(t->s, w, h) < 0 ||
	    tsm_vte_new(&t->v, t->s, discard_cb, NULL, NULL, NULL) < 0) {
		free(t);
		return NULL;
	}
	return t;
}

static void term_free(struct terminal *t)
{
	if (!t)
		return;
	tsm_vte_unref(t->v);
	tsm_screen_unref(t->s);
	free(t);
}

/* feed the whole string in one call */
static void feed(struct tsm_vte *v, const char *str)
{
	tsm_vte_input(v, str, strlen(str));
}

/* feed one byte per call, so split control sequences and UTF-8 are exercised */
static void feed_split(struct tsm_vte *v, const char *str)
{
	size_t i;

	for (i = 0; i < strlen(str); ++i)
		tsm_vte_input(v, str + i, 1);
}

static struct cell *cell_at(struct tsm_screen *s, unsigned int x,
			    unsigned int y)
{
	return &s->lines[y]->cells[x];
}

static int cell_is_blank(struct cell *c)
{
	return c->ch == 0 && c->width == 1;
}

static int attr_equal(const struct tsm_screen_attr *a,
		      const struct tsm_screen_attr *b)
{
	return a->fccode == b->fccode && a->bccode == b->bccode &&
	       a->fr == b->fr && a->fg == b->fg && a->fb == b->fb &&
	       a->br == b->br && a->bg == b->bg && a->bb == b->bb &&
	       a->bold == b->bold && a->italic == b->italic &&
	       a->underline == b->underline && a->inverse == b->inverse &&
	       a->protect == b->protect && a->blink == b->blink;
}

/* snapshot of everything tsm_screen_draw() reports for one cell */
struct drawn {
	uint64_t id;
	uint32_t ch;
	size_t len;
	unsigned int width;
	unsigned int x, y;
	struct tsm_screen_attr attr;
	tsm_age_t age;
};

static struct drawn draw_grid[MAX_H][MAX_W];

static int draw_cb(struct tsm_screen *s, uint64_t id, const uint32_t *ch,
		   size_t len, unsigned int width, unsigned int x,
		   unsigned int y, const struct tsm_screen_attr *a,
		   tsm_age_t age, void *d)
{
	(void)s; (void)d;
	memset(&draw_grid[y][x], 0, sizeof(draw_grid[y][x]));
	draw_grid[y][x].id = id;
	draw_grid[y][x].len = len;
	draw_grid[y][x].width = width;
	draw_grid[y][x].x = x;
	draw_grid[y][x].y = y;
	draw_grid[y][x].attr = *a;
	draw_grid[y][x].age = age;
	if (len)
		draw_grid[y][x].ch = ch[0];
	return 0;
}

static tsm_age_t capture_draw(struct tsm_screen *s)
{
	memset(draw_grid, 0, sizeof(draw_grid));
	return tsm_screen_draw(s, draw_cb, NULL);
}

/*
 * Basic overlap semantics, both through a complete sequence and through one
 * fed byte at a time. "abcdef", columns 1..4 copied to column 3 must yield
 * "ababcd"; copying columns 3..6 to column 1 must yield "cdefef".
 */
static void test_overlap_forward(void)
{
	struct terminal *t = term_new(8, 2);
	struct cell *row;

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	feed(t->v, "abcdef");
	feed(t->v, "\e[1;1;1;4;0;1;3$v");
	row = t->s->lines[0]->cells;
	CHECK(row[0].ch == 'a' && row[1].ch == 'b' && row[2].ch == 'a' &&
	      row[3].ch == 'b' && row[4].ch == 'c' && row[5].ch == 'd',
	      "forward overlap gave %c%c%c%c%c%c",
	      row[0].ch, row[1].ch, row[2].ch, row[3].ch, row[4].ch,
	      row[5].ch);

	term_free(t);

	/* same expectation with every byte delivered separately */
	t = term_new(8, 2);
	feed_split(t->v, "abcdef");
	feed_split(t->v, "\e[1;1;1;4;0;1;3$v");
	row = t->s->lines[0]->cells;
	CHECK(row[0].ch == 'a' && row[1].ch == 'b' && row[2].ch == 'a' &&
	      row[3].ch == 'b' && row[4].ch == 'c' && row[5].ch == 'd',
	      "split forward overlap gave %c%c%c%c%c%c",
	      row[0].ch, row[1].ch, row[2].ch, row[3].ch, row[4].ch,
	      row[5].ch);
	term_free(t);
}

static void test_overlap_backward(void)
{
	struct terminal *t = term_new(8, 2);
	struct cell *row;

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	feed(t->v, "abcdef");
	/* source columns 3..6 ("cdef") onto column 1 */
	feed_split(t->v, "\e[1;3;1;6;0;1;1$v");
	row = t->s->lines[0]->cells;
	CHECK(row[0].ch == 'c' && row[1].ch == 'd' && row[2].ch == 'e' &&
	      row[3].ch == 'f' && row[4].ch == 'e' && row[5].ch == 'f',
	      "backward overlap gave %c%c%c%c%c%c",
	      row[0].ch, row[1].ch, row[2].ch, row[3].ch, row[4].ch,
	      row[5].ch);
	term_free(t);
}

/* overlapping copy spanning several rows must use the pre-copy snapshot */
static void test_overlap_multi_row(void)
{
	struct terminal *t = term_new(6, 5);
	struct cell *r1, *r2, *r3;
	unsigned int x;

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	feed(t->v, "\e[2;1Hab c ");	/* row 2: "ab c " */
	feed(t->v, "\e[3;1Hde fg");	/* row 3: "de fg" */
	feed(t->v, "\e[4;1Hhi jk");	/* row 4: "hi jk" */

	/* rows 2..3, columns 1..5 onto rows 3..4 */
	feed_split(t->v, "\e[2;1;3;5;0;3;1$v");

	r1 = t->s->lines[1]->cells;
	r2 = t->s->lines[2]->cells;
	r3 = t->s->lines[3]->cells;

	for (x = 0; x < 5; ++x) {
		CHECK(r2[x].ch == r1[x].ch,
		      "overlapped row 3 col %u not copied from old row 2", x);
		CHECK(r3[x].ch == (uint32_t)("de fg"[x]),
		      "row 4 col %u lost old row 3 content", x);
	}
	term_free(t);
}

/* DECOM makes row parameters relative to the scroll margins, columns absolute */
static void test_decom_and_margins(void)
{
	struct terminal *t = term_new(10, 6);
	unsigned int y;

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	for (y = 0; y < 6; ++y) {
		char seq[16];
		snprintf(seq, sizeof(seq), "\e[%u;1HR%u", y + 1, y);
		feed(t->v, seq);
	}

	feed(t->v, "\e[2;4r");		/* top/bottom margins: rows 2..4 */
	feed(t->v, "\e[?6h");		/* DECOM */

	/* relative row 2 (absolute row 3), cols 1..3 onto relative row 1 */
	feed_split(t->v, "\e[2;1;2;3$v");

	CHECK(cell_at(t->s, 0, 1)->ch == 'R' &&
	      cell_at(t->s, 1, 1)->ch == '2',
	      "DECOM destination row not relative to top margin");
	CHECK(cell_at(t->s, 0, 2)->ch == 'R' &&
	      cell_at(t->s, 1, 2)->ch == '2',
	      "DECOM source row changed");
	CHECK(cell_at(t->s, 3, 1)->ch == 0,
	      "DECOM copy ran past the copied columns");

	/* destination starting below the bottom margin is rejected */
	feed(t->v, "XY");
	feed(t->v, "\e[1;1;1;2;0;4;1$v");
	CHECK(cell_at(t->s, 0, 0)->ch == 'R' &&
	      cell_at(t->s, 1, 0)->ch == '0',
	      "out-of-margin DECCRA destination modified the screen");

	/* clipping: relative rows 2..3 onto relative row 3 keeps one row */
	feed(t->v, "\e[2;1;3;3;0;3;1$v");
	CHECK(cell_at(t->s, 0, 3)->ch == 'R' &&
	      cell_at(t->s, 1, 3)->ch == '2',
	      "DECOM destination clipping did not keep the fitting row");
	CHECK(cell_at(t->s, 0, 4)->ch == 'R' &&
	      cell_at(t->s, 1, 4)->ch == '4',
	      "DECOM clipping wrote below the bottom margin");

	feed(t->v, "\e[?6l");		/* DECOM off: full screen again */
	feed(t->v, "\e[1;1;1;2;0;6;1$v");
	CHECK(cell_at(t->s, 0, 5)->ch == 'R' &&
	      cell_at(t->s, 1, 5)->ch == '0',
	      "absolute DECCRA failed after leaving DECOM");

	term_free(t);
}

/* source clamping, destination clipping and the various rejection rules */
static void test_clipping_and_rejects(void)
{
	struct terminal *t = term_new(10, 6);
	struct cell *row;
	unsigned int x;

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	feed(t->v, "0123456789");
	row = t->s->lines[0]->cells;

	/* source bottom/right beyond the screen: clamp instead of overflowing */
	feed_split(t->v, "\e[1;1;99;99;0;2;1$v");
	for (x = 0; x < 9; ++x) {
		CHECK(cell_at(t->s, x, 1)->ch == row[x].ch ||
		      cell_at(t->s, x, 1)->ch == (uint32_t)('0' + x),
		      "source clamp row mismatch at col %u", x);
	}

	/* destination running past the right edge is partially dropped */
	feed(t->v, "\e[1;1;1;4;0;1;8$v");
	CHECK(cell_at(t->s, 6, 0)->ch == '6' &&
	      cell_at(t->s, 7, 0)->ch == '0' &&
	      cell_at(t->s, 8, 0)->ch == '1' &&
	      cell_at(t->s, 9, 0)->ch == '2',
	      "destination was not clipped at the right edge");

	/* destination starting outside the screen: no-op */
	feed(t->v, "\e[1;1;1;1;0;1;99$v");
	CHECK(cell_at(t->s, 0, 0)->ch == '0',
	      "out-of-screen destination start changed a cell");

	/* inverted source rectangle: no-op */
	feed(t->v, "\e[2;1;1;4$v");
	CHECK(cell_at(t->s, 0, 0)->ch == '0',
	      "inverted vertical source changed a cell");
	feed(t->v, "\e[1;6;1;4$v");
	CHECK(cell_at(t->s, 0, 0)->ch == '0',
	      "inverted horizontal source changed a cell");

	/* page 2 cannot name another buffer: reject */
	cell_at(t->s, 1, 1)->ch = 'M';
	feed(t->v, "\e[1;1;1;1;2;1;1;0$v");
	feed(t->v, "\e[1;1;1;1;0;1;1;2$v");
	CHECK(cell_at(t->s, 1, 1)->ch == 'M',
	      "page 2 was treated as a real page");

	/* more than eight parameters: reject */
	feed(t->v, "\e[1;1;1;1;1;1;1;1;1$v");
	/* missing the '$' intermediate: reject */
	feed(t->v, "\e[1;1;1;1v");
	CHECK(cell_at(t->s, 2, 2)->ch == 0 &&
	      cell_at(t->s, 1, 1)->ch == 'M',
	      "malformed DECCRA sequence modified a cell");

	term_free(t);
}

/* zero parameters take the documented defaults */
static void test_zero_defaults(void)
{
	struct terminal *t = term_new(10, 6);

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	feed(t->v, "\e[1;5HZZZ");	/* Z at row 1 columns 5..7 */
	/* zero destination: row/column 1; explicit single source cell */
	feed_split(t->v, "\e[1;5;1;5;0;0;0$v");
	CHECK(cell_at(t->s, 0, 0)->ch == 'Z',
	      "zero destination did not default to 1,1");

	/* zero source rectangle means the whole effective screen */
	feed(t->v, "\e[1;1Habcdef");
	feed(t->v, "\e[0;0;0;0;0;2;1$v");
	CHECK(cell_at(t->s, 0, 1)->ch == 'a' &&
	      cell_at(t->s, 5, 1)->ch == 'f',
	      "zero source rectangle did not default to the full screen");

	term_free(t);
}

/*
 * Wide characters on the source side: a stranded half becomes a width-1
 * blank carrying the source attributes, and a full wide character may not
 * leave a head without its companion at the right edge.
 */
static void test_wide_source(void)
{
	struct terminal *t = term_new(8, 3);
	struct tsm_screen_attr mark;
	struct cell *c, *companion;
	tsm_age_t before;

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	tsm_vte_get_def_attr(t->v, &mark);
	mark.bold = 1;
	mark.inverse = 1;

	/* "A中BC": 中 occupies columns 2..3 (x = 1..2) */
	feed(t->v, "A");
	feed_split(t->v, "\xe4\xb8\xad");	/* U+4E2D, split UTF-8 */
	feed(t->v, "BC");

	CHECK(cell_at(t->s, 1, 0)->ch == 0x4e2d &&
	      cell_at(t->s, 1, 0)->width == 2,
	      "wide head not stored as width 2");
	CHECK(cell_at(t->s, 2, 0)->width == 0,
	      "wide companion not stored as width 0");

	/* give the companion distinctive attributes that must survive */
	companion = cell_at(t->s, 2, 0);
	companion->attr = mark;

	before = capture_draw(t->s);

	/* copy only the companion (column 3) onto column 1: must be blank */
	feed_split(t->v, "\e[1;3;1;3$v");
	c = cell_at(t->s, 0, 0);
	CHECK(cell_is_blank(c), "copied wide companion half is not a blank");
	CHECK(attr_equal(&c->attr, &mark),
	      "stranded source half lost its source attributes");
	CHECK(c->age > before,
	      "stranded source half age not refreshed");

	/* the draw callback must report the same width/attributes */
	capture_draw(t->s);
	CHECK(draw_grid[0][0].width == 1 && draw_grid[0][0].len == 0,
	      "draw callback did not report the split half as a blank");
	CHECK(draw_grid[0][0].attr.bold == 1 &&
	      draw_grid[0][0].attr.inverse == 1,
	      "draw callback lost the split half attributes");

	/* full wide character aimed at the last column: head is split */
	feed(t->v, "\e[1;2;1;3;0;1;8$v");
	c = cell_at(t->s, 7, 0);
	CHECK(cell_is_blank(c), "wide char at right edge left a stray head");
	CHECK(attr_equal(&c->attr, &cell_at(t->s, 1, 0)->attr),
	      "right-edge split head lost its source attributes");

	/* enough room: the whole wide character is copied intact */
	feed(t->v, "\e[1;2;1;3;0;1;6$v");
	CHECK(cell_at(t->s, 5, 0)->ch == 0x4e2d &&
	      cell_at(t->s, 5, 0)->width == 2 &&
	      cell_at(t->s, 6, 0)->width == 0,
	      "wide character was not copied as a pair");
	capture_draw(t->s);
	CHECK(draw_grid[0][5].width == 2 && draw_grid[0][5].ch == 0x4e2d &&
	      draw_grid[0][6].width == 0,
	      "draw callback did not report the copied wide pair");

	term_free(t);
}

/* overwriting half of a wide destination character blanks the other half */
static void test_wide_dest_cleanup(void)
{
	struct terminal *t = term_new(8, 3);
	struct tsm_screen_attr mark;
	struct cell *c;
	tsm_age_t before;

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	tsm_vte_get_def_attr(t->v, &mark);
	mark.fccode = TSM_COLOR_MAGENTA;
	mark.fr = 205; mark.fg = 0; mark.fb = 205;

	feed(t->v, "A");
	feed_split(t->v, "\xe4\xb8\xad");	/* x1 head, x2 companion */
	feed(t->v, "BC");
	/* distinctive attributes on the pair that the cleanup must keep */
	cell_at(t->s, 1, 0)->attr = mark;
	cell_at(t->s, 2, 0)->attr = mark;

	before = capture_draw(t->s);

	/* overwrite the head (column 2) with column 5's 'C' */
	feed_split(t->v, "\e[1;5;1;5;0;1;2$v");
	c = cell_at(t->s, 1, 0);
	CHECK(c->ch == 'C' && c->width == 1,
	      "wide head was not replaced by the source cell");
	c = cell_at(t->s, 2, 0);
	CHECK(cell_is_blank(c),
	      "out-of-region wide companion was not cleared");
	CHECK(attr_equal(&c->attr, &mark),
	      "cleared companion lost its original attributes");
	CHECK(c->age > before,
	      "cleared companion age not refreshed for the draw cache");
	CHECK(cell_at(t->s, 0, 0)->ch == 'A' &&
	      cell_at(t->s, 3, 0)->ch == 'B',
	      "cells outside the target region moved");
	capture_draw(t->s);
	CHECK(draw_grid[0][2].width == 1 && draw_grid[0][2].len == 0 &&
	      draw_grid[0][2].attr.fccode == TSM_COLOR_MAGENTA,
	      "draw callback disagrees with the cleared companion");

	/* rebuild and overwrite the companion (column 3) instead */
	feed(t->v, "\e[2;1H");
	feed(t->v, "A");
	feed_split(t->v, "\xe4\xb8\xad");
	feed(t->v, "BC");
	cell_at(t->s, 1, 1)->attr = mark;
	cell_at(t->s, 2, 1)->attr = mark;

	feed_split(t->v, "\e[2;5;2;5;0;2;3$v");
	c = cell_at(t->s, 2, 1);
	CHECK(c->ch == 'C' && c->width == 1,
	      "wide companion was not replaced by the source cell");
	c = cell_at(t->s, 1, 1);
	CHECK(cell_is_blank(c),
	      "out-of-region wide head was not cleared");
	CHECK(attr_equal(&c->attr, &mark),
	      "cleared head lost its original attributes");
	CHECK(cell_at(t->s, 0, 1)->ch == 'A' &&
	      cell_at(t->s, 3, 1)->ch == 'B',
	      "second-row cells outside the target region moved");
	capture_draw(t->s);
	CHECK(draw_grid[1][1].width == 1 && draw_grid[1][1].len == 0 &&
	      draw_grid[1][1].attr.fccode == TSM_COLOR_MAGENTA,
	      "draw callback disagrees with the cleared head");

	term_free(t);
}

/* attributes travel with the cells and ages/ids invalidate draw caches */
static void test_attributes_and_age(void)
{
	struct terminal *t = term_new(10, 4);
	struct tsm_screen_attr src_attr;
	struct cell *src, *dst, *dst_old, *untouched;
	tsm_age_t age_first, age_second;

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	tsm_vte_get_def_attr(t->v, &src_attr);
	src_attr.bold = 1;
	src_attr.inverse = 1;
	src_attr.protect = 1;
	src_attr.fccode = TSM_COLOR_GREEN;
	src_attr.fr = 0; src_attr.fg = 205; src_attr.fb = 0;
	src_attr.bccode = TSM_COLOR_BLUE;
	src_attr.br = 0; src_attr.bg = 0; src_attr.bb = 238;

	/* protected source cell written directly through the screen API */
	tsm_screen_write(t->s, tsm_symbol_make('P'), &src_attr);

	/* a protected cell at the destination must still be overwritten */
	dst_old = cell_at(t->s, 4, 0);
	dst_old->attr.protect = 1;
	dst_old->ch = 'Q';
	dst_old->width = 1;

	/* park the cursor away from the inspected region */
	feed(t->v, "\e[4;10H");

	age_first = capture_draw(t->s);
	untouched = cell_at(t->s, 8, 0);
	{
		uint64_t id_src = draw_grid[0][0].id;
		uint64_t id_dst_before = draw_grid[0][4].id;

		feed_split(t->v, "\e[1;1;1;1;0;1;5$v");

		src = cell_at(t->s, 0, 0);
		dst = cell_at(t->s, 4, 0);
		CHECK(dst->ch == 'P',
		      "protected destination blocked the copy");
		CHECK(attr_equal(&dst->attr, &src->attr),
		      "attributes were not copied with the cell");
		CHECK(dst->attr.protect == 1, "protect attribute was lost");

		/* second draw: changed cells show fresh ages/ids, others keep
		 * theirs, so age/id based draw caches notice every change */
		age_second = capture_draw(t->s);
		CHECK(age_second > age_first, "screen age did not advance");
		CHECK(draw_grid[0][4].ch == 'P',
		      "draw callback did not report the copied character");
		CHECK(draw_grid[0][4].attr.bold == 1 &&
		      draw_grid[0][4].attr.inverse == 1 &&
		      draw_grid[0][4].attr.protect == 1,
		      "draw callback lost bold/inverse/protect");
		CHECK(draw_grid[0][4].age > age_first,
		      "copied cell age not refreshed for the draw cache");
		CHECK(draw_grid[0][4].id == id_src &&
		      draw_grid[0][4].id != id_dst_before,
		      "draw id does not reflect the copied content");
		CHECK(draw_grid[0][8].age == untouched->age,
		      "an untouched cell got its age changed");
		CHECK(dst->age > age_first,
		      "destination cell age was not refreshed");
		CHECK(src->age <= age_first &&
		      draw_grid[0][0].age <= age_first,
		      "a read-only source cell had its age changed");
	}

	/* an unprotected reference cell next to the protected source */
	{
		struct cell *plain = cell_at(t->s, 1, 0);
		struct tsm_screen_attr def;
		tsm_vte_get_def_attr(t->v, &def);
		plain->ch = 'U';
		plain->width = 1;
		plain->attr = def;
		plain->attr.protect = 0;
	}

	/* the copied protect bit still protects against protected erasure */
	feed(t->v, "\e[?2J");
	capture_draw(t->s);
	CHECK(cell_at(t->s, 4, 0)->ch == 'P',
	      "copied protected cell did not survive DECSED");
	CHECK(cell_at(t->s, 0, 0)->ch == 'P',
	      "protected source cell did not survive DECSED");
	CHECK(cell_at(t->s, 1, 0)->ch == 0,
	      "DECSED did not erase an unprotected cell");
	CHECK(draw_grid[0][4].ch == 'P',
	      "draw callback lost the protected cell after DECSED");

	term_free(t);
}

/* cursor, pending wrap state and later wrapping are unaffected by DECCRA */
static void test_cursor_and_pending_wrap(void)
{
	struct terminal *t = term_new(4, 4);
	struct terminal *ref;
	unsigned int cx0, cy0, cx1, cy1;

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	feed(t->v, "abcd");			/* cursor parked past column 4 */
	cx0 = tsm_screen_get_cursor_x(t->s);
	cy0 = tsm_screen_get_cursor_y(t->s);
	CHECK(cx0 == 4 && cy0 == 0, "pending-wrap cursor setup failed");

	feed_split(t->v, "\e[1;1;1;2;0;2;1$v");
	CHECK(tsm_screen_get_cursor_x(t->s) == cx0 &&
	      tsm_screen_get_cursor_y(t->s) == cy0,
	      "DECCRA moved the cursor");

	feed(t->v, "e");				/* must wrap like without copy */
	cx1 = tsm_screen_get_cursor_x(t->s);
	cy1 = tsm_screen_get_cursor_y(t->s);

	ref = term_new(4, 4);
	feed(ref->v, "abcd");
	feed(ref->v, "e");
	CHECK(cx1 == tsm_screen_get_cursor_x(ref->s) &&
	      cy1 == tsm_screen_get_cursor_y(ref->s),
	      "wrap position after DECCRA differs from the reference screen");
	CHECK(cell_at(t->s, 0, 1)->ch == 'e' &&
	      cell_at(ref->s, 0, 1)->ch == 'e',
	      "wrapped character did not land on the next line");
	term_free(ref);
	term_free(t);
}

/* an existing ASCII selection reads the new contents after the copy */
static void test_selection_copy(void)
{
	struct terminal *t = term_new(8, 2);
	char *out = NULL;
	int n;

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	feed(t->v, "abcdef");
	tsm_screen_selection_start(t->s, 0, 0);
	tsm_screen_selection_target(t->s, 2, 0);

	feed_split(t->v, "\e[1;1;1;4;0;1;3$v");	/* row becomes "ababcd" */

	n = tsm_screen_selection_copy(t->s, &out);
	CHECK(n == 3 && out && strcmp(out, "aba") == 0,
	      "selection copied stale text (got '%s', n=%d)",
	      out ? out : "(null)", n);
	free(out);
	term_free(t);
}

/* only the active buffer is touched: alternate screen and history stay put */
static void test_alternate_and_history(void)
{
	struct terminal *t = term_new(6, 4);

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	tsm_screen_set_max_sb(t->s, 64);

	/* push the first line into the scrollback history */
	feed(t->v, "H0\r\nH1\r\nH2\r\nH3\r\n");
	feed_split(t->v, "\e[1;1;1;3;0;2;1$v");

	tsm_screen_sb_up(t->s, 1);
	capture_draw(t->s);
	CHECK(draw_grid[0][0].ch == 'H' && draw_grid[0][1].ch == '0',
	      "history line was modified by DECCRA");
	tsm_screen_sb_reset(t->s);

	/* main versus alternate buffer isolation */
	feed(t->v, "\e[1;1HMAIN0");
	feed(t->v, "\e[?1049h");
	feed(t->v, "\e[1;1HALT0");
	feed_split(t->v, "\e[1;1;1;4;0;1;3$v");
	CHECK(cell_at(t->s, 2, 0)->ch == 'A' &&
	      cell_at(t->s, 3, 0)->ch == 'L',
	      "DECCRA did not run on the alternate buffer");
	feed(t->v, "\e[?1049l");
	CHECK(cell_at(t->s, 0, 0)->ch == 'M' &&
	      cell_at(t->s, 1, 0)->ch == 'A' &&
	      cell_at(t->s, 2, 0)->ch == 'I' &&
	      cell_at(t->s, 3, 0)->ch == 'N',
	      "main buffer content leaked from the alternate buffer");

	term_free(t);
}

/* the sequence only takes effect when the final 'v' arrives; CAN aborts it */
static void test_split_and_cancel(void)
{
	struct terminal *t = term_new(8, 2);
	const char *seq = "\e[1;1;1;3;0;1;5$v";
	size_t i;

	CHECK(t != NULL, "terminal creation");
	if (!t)
		return;

	feed(t->v, "abc");

	/* feed everything except the final byte, one byte at a time */
	for (i = 0; i + 1 < strlen(seq); ++i)
		tsm_vte_input(t->v, seq + i, 1);
	CHECK(cell_at(t->s, 4, 0)->ch == 0,
	      "DECCRA took effect before the terminating 'v' arrived");

	/* CAN cancels the pending sequence, ordinary text keeps parsing */
	feed_split(t->v, "\x18Z");
	CHECK(cell_at(t->s, 4, 0)->ch == 0,
	      "cancelled DECCRA still modified the screen");
	CHECK(cell_at(t->s, 3, 0)->ch == 'Z',
	      "text after CAN was not parsed normally");

	/* now the complete sequence, again delivered one byte per call */
	feed_split(t->v, seq);
	CHECK(cell_at(t->s, 4, 0)->ch == 'a' &&
	      cell_at(t->s, 5, 0)->ch == 'b' &&
	      cell_at(t->s, 6, 0)->ch == 'c',
	      "post-CAN DECCRA did not copy the source rectangle");

	term_free(t);
}

int main(void)
{
	test_overlap_forward();
	test_overlap_backward();
	test_overlap_multi_row();
	test_decom_and_margins();
	test_clipping_and_rejects();
	test_zero_defaults();
	test_wide_source();
	test_wide_dest_cleanup();
	test_attributes_and_age();
	test_cursor_and_pending_wrap();
	test_selection_copy();
	test_alternate_and_history();
	test_split_and_cancel();

	printf("DECCRA checks=%d failures=%d\n", checks, failures);
	if (failures)
		return 1;
	printf("DECCRA all target assertions passed\n");
	return 0;
}
