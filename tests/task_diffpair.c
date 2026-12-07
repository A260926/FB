/*
 *	Task tests for diffpair / diffunpair paired editing windows.
 *
 *	These drive the real JOE buffer, window and screen code: real B
 *	buffers are edited through binsm()/bdel()/uundo(), real BW windows are
 *	generated with bwgen() into a real (terminal-less) SCRN, and the
 *	diffpair commands are invoked through the same W dispatch used by the
 *	editor.
 */
#include "types.h"
#include "task_support/check.h"

/* ---------- tiny terminal-less screen/window harness ---------- */

static int initialized;
static void ensure_init(void)
{
	if (initialized)
		return;
	initialized = 1;
	joe_iswinit();
	joe_locale();
	vmem = vtmp();
	obufsiz = 4096;
	obuf = (char *) joe_malloc(obufsiz);
	obufp = 0;
}

static Screen *make_screen(ptrdiff_t w, ptrdiff_t h)
{
	SCRN *t = (SCRN *) joe_calloc(1, SIZEOF(SCRN));

	ensure_init();
	t->xn = 1;			/* keep the requested width */
	nresize(t, w, h);
	return screate(t);
}

static W *make_w(Screen *s, B *b, ptrdiff_t y, ptrdiff_t h)
{
	W *w = (W *) joe_calloc(1, SIZEOF(W));
	BW *bw;

	++b->count;			/* mirror wmktw()/usplitw() */
	w->t = s;
	w->x = 0;
	w->y = y;
	w->w = s->w;
	w->h = h;
	w->watom = &watomtw;
	w->main = w;
	w->kbd = mkkbd(kmap_getcontext("main"));
	bw = bwmk(w, b, 0);
	w->object = bw;
	bw->o.linums = 1;
	bw->lincols = calclincols(bw);
	bwmove(bw, bw->lincols, y + 1);
	bwresz(bw, w->w - bw->lincols, h - 1);
	return w;
}

static void ring_two(W *a, W *b)
{
	a->link.next = b;
	a->link.prev = b;
	b->link.next = a;
	b->link.prev = a;
	a->t->topwin = a;
	a->t->curwin = a;
}

static void ring_three(W *a, W *b, W *c, ptrdiff_t h)
{
	a->link.next = b;
	a->link.prev = c;
	b->link.next = c;
	b->link.prev = a;
	c->link.next = a;
	c->link.prev = b;
	a->y = 0;
	b->y = h;
	c->y = 2 * h;
	a->t->topwin = a;
	a->t->curwin = a;
}

static B *make_buffer(const char *text)
{
	B *b;

	ensure_init();
	b = bmk(NULL);
	b->o = fdefault;		/* gives the "main" editor context */
	b->o.charmap = utf8_map;
	b->o.tab = 4;
	if (text && *text)
		binsm(b->bof, text, zlen(text));
	/* Files loaded by the editor start with no undo history; drop the
	 * records created while filling the test buffer. */
	undorm(b->undo);
	b->undo = undomk(b);
	return b;
}

static void draw(BW *bw)
{
	obufp = 0;			/* discard terminal escape output */
	msetI(bw->t->t->updtab + bw->y, 1, bw->h);
	bwgen(bw, 1, 0);
	obufp = 0;
}

/* Text shown on a screen-relative row (cells after the line number gutter) */
static void row_text(BW *bw, ptrdiff_t row, char *out, ptrdiff_t outsz)
{
	SCRN *t = bw->t->t;
	ptrdiff_t x, z = 0;
	ptrdiff_t y = bw->y + row;

	for (x = bw->x; x < t->co && z < outsz - 1; ++x) {
		int c = t->scrn[y * t->co + x][0];
		if (c == ' ' || c == '\n' || c == 0 || c == -1)
			break;
		out[z++] = (char) c;
	}
	out[z] = 0;
}

static int row_is_blank(BW *bw, ptrdiff_t row)
{
	SCRN *t = bw->t->t;
	ptrdiff_t x;
	ptrdiff_t y = bw->y + row;

	for (x = bw->x; x < t->co; ++x) {
		int c = t->scrn[y * t->co + x][0];
		if (c != ' ' && c != '\n' && c != 0 && c != -1)
			return 0;
	}
	return 1;
}

/* Contents of the line number gutter on a screen row */
static void gutter_text(BW *bw, ptrdiff_t row, char *out, ptrdiff_t outsz)
{
	SCRN *t = bw->t->t;
	ptrdiff_t x, z = 0;
	ptrdiff_t y = bw->y + row;

	for (x = 0; x < bw->x && z < outsz - 1; ++x) {
		int c = t->scrn[y * t->co + x][0];
		if (c != ' ' && c != '\n' && c != 0 && c != -1)
			out[z++] = (char) c;
	}
	out[z] = 0;
}

static struct diff_pair *pair_of(W *w)
{
	return bwdiffpair((BW *) w->object);
}

/* ---------- alignment group ---------- */

/* The example from the specification */
static int alignment_example(void)
{
	Screen *s = make_screen(40, 12);
	B *a = make_buffer("A\nB\nC");
	B *b = make_buffer("A\nX\nY\nB\nC");
	W *wa = make_w(s, a, 0, 6);
	W *wb = make_w(s, b, 6, 6);
	struct diff_pair *dp;
	static const off_t expect_l[5] = { 0, -1, -1, 1, 2 };
	static const off_t expect_r[5] = { 0, 1, 2, 3, 4 };
	int i;

	ensure_init();
	ring_two(wa, wb);
	TASK_CHECK(udiffpair(wa, 0) == 0);
	dp = pair_of(wa);
	TASK_CHECK(dp != NULL && dp->nrows == 5);
	for (i = 0; i < 5; ++i) {
		TASK_CHECK(diffpair_line_at(dp, 0, i) == expect_l[i]);
		TASK_CHECK(diffpair_line_at(dp, 1, i) == expect_r[i]);
	}
	/* Row lookup in both directions */
	TASK_CHECK(diffpair_row_of(dp, 0, 2) == 4);
	TASK_CHECK(diffpair_row_of(dp, 1, 3) == 3);
	diffpair_reset();
	return 0;
}

/* Repeated lines: the lexicographically smallest longest common subsequence */
static int alignment_repeats(void)
{
	Screen *s = make_screen(40, 12);
	/* LCS of (a,a,b) and (a,b,a) has length 2; the smallest pair sequence
	 * is (0,0),(1,2) rather than (0,0),(2,1). */
	B *a = make_buffer("a\na\nb");
	B *b = make_buffer("a\nb\na");
	W *wa = make_w(s, a, 0, 6);
	W *wb = make_w(s, b, 6, 6);
	struct diff_pair *dp;
	static const off_t expect_l[4] = { 0, -1, 1, 2 };
	static const off_t expect_r[4] = { 0, 1, 2, -1 };
	int i;

	ensure_init();
	ring_two(wa, wb);
	TASK_CHECK(udiffpair(wa, 0) == 0);
	dp = pair_of(wa);
	TASK_CHECK(dp->nrows == 4);
	for (i = 0; i < 4; ++i) {
		TASK_CHECK(diffpair_line_at(dp, 0, i) == expect_l[i]);
		TASK_CHECK(diffpair_line_at(dp, 1, i) == expect_r[i]);
	}
	diffpair_reset();
	return 0;
}

/* Tabs, spaces and UTF-8 bytes all participate in the exact comparison */
static int alignment_exact_bytes(void)
{
	Screen *s = make_screen(40, 12);
	B *a = make_buffer("a\tb\n中\nx y");
	B *b = make_buffer("a b\n中\nx\ty");
	W *wa = make_w(s, a, 0, 6);
	W *wb = make_w(s, b, 6, 6);
	struct diff_pair *dp;

	ensure_init();
	ring_two(wa, wb);
	TASK_CHECK(udiffpair(wa, 0) == 0);
	dp = pair_of(wa);
	/* Only the Chinese line (identical UTF-8 bytes) matches */
	TASK_CHECK(dp->nrows == 5);
	TASK_CHECK(diffpair_row_of(dp, 0, 1) == diffpair_row_of(dp, 1, 1));
	TASK_CHECK(diffpair_row_of(dp, 0, 0) != diffpair_row_of(dp, 1, 0));
	TASK_CHECK(diffpair_row_of(dp, 0, 2) != diffpair_row_of(dp, 1, 2));
	diffpair_reset();
	return 0;
}

/* Empty files have one empty line; a trailing LF keeps the last empty line */
static int alignment_empty_and_trailing_lf(void)
{
	Screen *s = make_screen(40, 12);
	B *a = make_buffer(NULL);
	B *b = make_buffer(NULL);
	W *wa = make_w(s, a, 0, 6);
	W *wb = make_w(s, b, 6, 6);
	struct diff_pair *dp;
	B *c = make_buffer("A\n");
	B *d = make_buffer("A");
	W *wc = make_w(s, c, 0, 6);
	W *wd = make_w(s, d, 6, 6);
	struct diff_pair *dp2;

	ensure_init();
	ring_two(wa, wb);
	TASK_CHECK(a->eof->line == 0 && b->eof->line == 0);
	TASK_CHECK(udiffpair(wa, 0) == 0);
	dp = pair_of(wa);
	TASK_CHECK(dp->nrows == 1);
	TASK_CHECK(diffpair_line_at(dp, 0, 0) == 0);
	TASK_CHECK(diffpair_line_at(dp, 1, 0) == 0);
	diffpair_reset();

	ring_two(wc, wd);
	TASK_CHECK(c->eof->line == 1 && d->eof->line == 0);
	TASK_CHECK(udiffpair(wc, 0) == 0);
	dp2 = pair_of(wc);
	TASK_CHECK(dp2->nrows == 2);
	TASK_CHECK(diffpair_line_at(dp2, 0, 0) == 0);
	TASK_CHECK(diffpair_line_at(dp2, 1, 0) == 0);
	TASK_CHECK(diffpair_line_at(dp2, 0, 1) == 1);
	TASK_CHECK(diffpair_line_at(dp2, 1, 1) == -1);
	diffpair_reset();
	return 0;
}

/* ---------- viewport group ---------- */

/* Placeholders, scrolling, cursor row and line numbers */
static int viewport_placeholders(void)
{
	Screen *s = make_screen(40, 12);
	B *a = make_buffer("A\nB\nC");
	B *b = make_buffer("A\nX\nY\nB\nC");
	W *wa = make_w(s, a, 0, 6);	/* BW height 5 */
	W *wb = make_w(s, b, 6, 6);
	BW *ba = (BW *) wa->object;
	BW *bb = (BW *) wb->object;
	struct diff_pair *dp;
	char buf[40];

	ensure_init();
	ring_two(wa, wb);
	maint = s;
	TASK_CHECK(udiffpair(wa, 0) == 0);
	dp = pair_of(wa);
	draw(ba);
	draw(bb);

	/* First visual row: A / A, with real line number 1 in both gutters */
	row_text(ba, 0, buf, sizeof buf);
	TASK_CHECK(!zcmp(buf, "A"));
	row_text(bb, 0, buf, sizeof buf);
	TASK_CHECK(!zcmp(buf, "A"));
	gutter_text(ba, 0, buf, sizeof buf);
	TASK_CHECK(!zcmp(buf, "1"));
	/* Rows 1 and 2: blank on the left, X and Y on the right */
	TASK_CHECK(row_is_blank(ba, 1));
	TASK_CHECK(row_is_blank(ba, 2));
	gutter_text(ba, 1, buf, sizeof buf);
	TASK_CHECK(!zcmp(buf, ""));		/* placeholders have no line number */
	row_text(bb, 1, buf, sizeof buf);
	TASK_CHECK(!zcmp(buf, "X"));
	gutter_text(bb, 1, buf, sizeof buf);
	TASK_CHECK(!zcmp(buf, "2"));
	row_text(bb, 2, buf, sizeof buf);
	TASK_CHECK(!zcmp(buf, "Y"));
	/* Placeholders have no real line number; real rows report mapped lines */
	TASK_CHECK(bwdiff_screen_line(ba, 1) == -1);
	TASK_CHECK(bwdiff_screen_line(bb, 1) == 1);
	TASK_CHECK(bwdiff_screen_line(ba, 3) == 1);
	TASK_CHECK(bwdiff_screen_line(bb, 3) == 3);

	/* Scroll the shared top down by one aligned row */
	diffpair_scroll(ba, 1);
	TASK_CHECK(dp->vtop == 1);
	TASK_CHECK(bwdiffblanktop(ba) == 1);
	TASK_CHECK(bwdiffblanktop(bb) == 0);
	/* Left top lands on the next real line (B = line 1), not on a placeholder */
	TASK_CHECK(ba->top->line == 1);
	TASK_CHECK(bb->top->line == 1);
	draw(ba);
	draw(bb);
	TASK_CHECK(row_is_blank(ba, 0));
	row_text(bb, 0, buf, sizeof buf);
	TASK_CHECK(!zcmp(buf, "X"));

	/* Real cursor movement crosses placeholders: B on the left is visual row 3 */
	pline(ba->cursor, 1);
	p_goto_bol(ba->cursor);
	TASK_CHECK(bwdiff_cursor_row(ba) == 3 - dp->vtop);
	TASK_CHECK(udnarw(wa, 0) == 0);
	TASK_CHECK(ba->cursor->line == 2);
	TASK_CHECK(bwdiff_cursor_row(ba) == 4 - dp->vtop);
	TASK_CHECK(uuparw(wa, 0) == 0);
	TASK_CHECK(ba->cursor->line == 1);

	/* Scrolling back clamps at row zero instead of jumping over placeholders */
	diffpair_scroll(ba, -5);
	TASK_CHECK(dp->vtop == 0);
	TASK_CHECK(ba->top->line == 0 && bb->top->line == 0);
	diffpair_reset();
	return 0;
}

/* Paging and single-line slides move the common top in both windows */
static int viewport_paging(void)
{
	Screen *s = make_screen(40, 12);
	B *a = make_buffer("A\nB\nC");
	B *b = make_buffer("A\nX\nY\nB\nC");
	W *wa = make_w(s, a, 0, 6);
	W *wb = make_w(s, b, 6, 6);
	BW *ba = (BW *) wa->object;
	struct diff_pair *dp;

	ensure_init();
	ring_two(wa, wb);
	maint = s;
	TASK_CHECK(udiffpair(wa, 0) == 0);
	dp = pair_of(wa);

	/* Single-line slide: one visual row, even when a side starts blank */
	TASK_CHECK(udnslide(wa, 0) == 0);
	TASK_CHECK(dp->vtop == 1);
	TASK_CHECK(uupslide(wa, 0) == 0);
	TASK_CHECK(dp->vtop == 0);

	/* Page down keeps the same aligned top in both windows; cursors stay put */
	{
		off_t cur = ba->cursor->line;
		TASK_CHECK(upgdn(wa, 0) == 0);
		TASK_CHECK(dp->vtop > 0);
		TASK_CHECK(ba->cursor->line == cur);
		TASK_CHECK(ba->top->line >= 0 && ((BW *) wb->object)->top->line >= 0);
		TASK_CHECK(upgup(wa, 0) == 0);
		TASK_CHECK(dp->vtop == 0);
	}
	diffpair_reset();
	return 0;
}

/* Different window heights still share the same aligned top row */
static int viewport_resize(void)
{
	Screen *s = make_screen(40, 12);
	B *a = make_buffer("A\nB\nC");
	B *b = make_buffer("A\nX\nY\nB\nC");
	W *wa = make_w(s, a, 0, 8);
	W *wb = make_w(s, b, 8, 4);
	BW *ba = (BW *) wa->object;
	BW *bb = (BW *) wb->object;
	struct diff_pair *dp;

	ensure_init();
	ring_two(wa, wb);
	maint = s;
	TASK_CHECK(udiffpair(wa, 0) == 0);
	dp = pair_of(wa);
	diffpair_scroll(ba, 2);
	TASK_CHECK(dp->vtop == 2);
	/* Resize: the common top row is unchanged and each side re-clips */
	bwresz(ba, ba->w, 6);
	bwresz(bb, bb->w, 2);
	TASK_CHECK(dp->vtop == 2);
	TASK_CHECK(bwdiff_screen_line(ba, 0) == -1);
	TASK_CHECK(bwdiff_screen_line(bb, 0) == 2);
	TASK_CHECK(ba->h == 6 && bb->h == 2);
	diffpair_reset();
	return 0;
}

/* Switching focus alone never pulls the common top toward the other window;
 * once a movement runs there, that window becomes the driver. */
static int viewport_focus_switch(void)
{
	Screen *s = make_screen(40, 12);
	B *a = make_buffer("A\nB\nC");
	B *b = make_buffer("A\nX\nY\nB\nC");
	W *wa = make_w(s, a, 0, 6);
	W *wb = make_w(s, b, 6, 6);
	BW *ba = (BW *) wa->object;
	BW *bb = (BW *) wb->object;
	struct diff_pair *dp;

	ensure_init();
	ring_two(wa, wb);
	maint = s;
	TASK_CHECK(udiffpair(wa, 0) == 0);
	dp = pair_of(wa);

	/* Move the right window's real cursor to the last line while it is
	 * inactive.  The shared top must not follow it. */
	pline(bb->cursor, 4);
	p_goto_bol(bb->cursor);
	bwfllw(wb);
	TASK_CHECK(dp->vtop == 0);
	TASK_CHECK(ba->top->line == 0);

	/* Switch focus (curwin only): still no common-top movement */
	s->curwin = wb;
	bwfllw(wb);
	TASK_CHECK(dp->vtop == 0);
	TASK_CHECK(ba->top->line == 0);

	/* Put the inactive cursor on the first line, then move it down after the
	 * focus switch.  The movement transfers control (as execmd() does for
	 * movement commands) and the shared top follows so the cursor stays
	 * visible, moving both windows together. */
	pline(bb->cursor, 0);
	p_goto_bol(bb->cursor);
	diffpair_activate(bb);
	TASK_CHECK(udnarw(wb, 0) == 0);
	TASK_CHECK(udnarw(wb, 0) == 0);
	TASK_CHECK(udnarw(wb, 0) == 0);
	TASK_CHECK(udnarw(wb, 0) == 0);
	bwfllw(wb);
	/* All five rows fit, so the top does not move yet; the driver did change */
	TASK_CHECK(dp->last_active == bb);
	TASK_CHECK(bwdiff_cursor_row(bb) < bb->h);
	/* Forcing a follow on a cursor beyond the bottom now scrolls the shared
	 * top, and the other window comes along. */
	pline(bb->cursor, 4);
	p_goto_bol(bb->cursor);
	TASK_CHECK(bwdiff_cursor_row(bb) == 4);
	/* Shrink the view so row 4 is off-screen, then follow */
	bwresz(bb, bb->w, 3);
	bwfllw(wb);
	TASK_CHECK(dp->vtop > 0);
	TASK_CHECK(bwdiff_cursor_row(bb) < bb->h);
	TASK_CHECK(bwdiff_screen_line(ba, 0) == bwdiff_screen_line(bb, 0) ||
	          bwdiffblanktop(ba) || bwdiffblanktop(bb));
	diffpair_reset();
	return 0;
}

/* ---------- lifecycle group ---------- */

/* Realignment after edits and native undo, preserving cursor screen height */
static int lifecycle_edit_undo(void)
{
	Screen *s = make_screen(40, 12);
	B *a = make_buffer("A\nB\nC");
	B *b = make_buffer("A\nX\nY\nB\nC");
	W *wa = make_w(s, a, 0, 6);
	W *wb = make_w(s, b, 6, 6);
	BW *ba = (BW *) wa->object;
	struct diff_pair *dp;
	off_t height;

	ensure_init();
	ring_two(wa, wb);
	maint = s;
	TASK_CHECK(udiffpair(wa, 0) == 0);
	dp = pair_of(wa);

	/* Put the cursor on B (visual row 3) and make it screen row 1 */
	pline(ba->cursor, 1);
	p_goto_bol(ba->cursor);
	dp->vtop = 2;
	diffpair_refresh(dp);
	diffpair_refresh(dp);		/* not dirty: must be a no-op */
	TASK_CHECK(dp->vtop == 2);
	height = bwdiff_cursor_row(ba);
	TASK_CHECK(height == 1);

	/* Insert a new unique line at the cursor (a real edit delivered through
	 * the buffer edit notification).  binsm() inserts before the cursor, so
	 * B moves to line 2; put the real cursor back onto B. */
	binsm(ba->cursor, "Q\n", 2);
	undomark();			/* finalize the undo unit as the editor does */
	TASK_CHECK(dp->dirty == 1);
	TASK_CHECK(a->eof->line == 3);
	pline(ba->cursor, 2);
	p_goto_bol(ba->cursor);
	TASK_CHECK(ba->cursor->line == 2);
	diffpair_refresh(dp);
	TASK_CHECK(dp->dirty == 0);
	/* B still aligns with B on the right (left line 2, right line 3) */
	{
		off_t lr = diffpair_row_of(dp, 0, 2);
		off_t rr = diffpair_row_of(dp, 1, 3);
		TASK_CHECK(lr >= 0 && lr == rr);
	}
	/* Active cursor kept its screen height (clamped only at document ends) */
	TASK_CHECK(bwdiff_cursor_row(ba) == height);

	/* Native undo restores the original text and rebuilds the alignment */
	TASK_CHECK(uundo(wa, 0) == 0);
	TASK_CHECK(dp->dirty == 1);
	diffpair_refresh(dp);
	TASK_CHECK(a->eof->line == 2);
	TASK_CHECK(dp->nrows == 5);
	TASK_CHECK(diffpair_line_at(dp, 0, 3) == 1);
	TASK_CHECK(diffpair_line_at(dp, 1, 3) == 3);
	diffpair_reset();
	return 0;
}

/* Unpair, close one side, and refusal rules */
static int lifecycle_unpair_close(void)
{
	Screen *s = make_screen(40, 12);
	B *a = make_buffer("A\nB\nC");
	B *b = make_buffer("A\nX\nY\nB\nC");
	W *wa = make_w(s, a, 0, 6);
	W *wb = make_w(s, b, 6, 6);
	BW *ba = (BW *) wa->object;
	BW *bb = (BW *) wb->object;
	struct diff_pair *dp;

	ensure_init();
	ring_two(wa, wb);
	maint = s;

	/* Unpair with no pair fails */
	TASK_CHECK(udiffunpair(wa, 0) == -1);

	TASK_CHECK(udiffpair(wa, 0) == 0);
	dp = pair_of(wa);
	diffpair_scroll(ba, 3);		/* top row 3: (B,B) */
	TASK_CHECK(dp->vtop == 3);

	/* Unpair: both windows return to normal views on real lines */
	TASK_CHECK(udiffunpair(wa, 0) == 0);
	TASK_CHECK(bwdiffpaired(ba) == 0 && bwdiffpaired(bb) == 0);
	TASK_CHECK(ba->top->line == 1);
	TASK_CHECK(bb->top->line == 3);

	/* Re-pair, then close one side: the other safely reverts to normal */
	TASK_CHECK(udiffpair(wa, 0) == 0);
	TASK_CHECK(bwdiffpaired(bb) == 1);
	diffpair_scroll(ba, 1);
	bwrm(bb);			/* closes the right window */
	TASK_CHECK(bwdiffpaired(ba) == 0);
	TASK_CHECK(ba->top->line == 1);	/* nearest real line after old top */

	/* A fresh ring for the refusal rules */
	{
		B *e1 = make_buffer("a\nb\nc");
		B *e2 = make_buffer("a\nd\nc");
		W *we1 = make_w(s, e1, 0, 6);
		W *we2 = make_w(s, e2, 6, 6);

		ring_two(we1, we2);
		/* Refuse: no suitable other window once the ring has one member */
		we1->link.next = we1;
		we1->link.prev = we1;
		TASK_CHECK(udiffpair(we1, 0) == -1);

		/* Refuse: same buffer in both windows */
		{
			W *wc = make_w(s, e2, 6, 6);
			W *wd = make_w(s, e2, 0, 6);
			ring_two(wc, wd);
			TASK_CHECK(udiffpair(wc, 0) == -1);
			TASK_CHECK(bwdiffpaired((BW *) wc->object) == 0);
		}

		/* Refuse: hex window */
		{
			W *we = make_w(s, e1, 0, 6);
			W *wf = make_w(s, e2, 6, 6);
			BW *be = (BW *) we->object;
			ring_two(we, wf);
			be->o.hex = 1;
			TASK_CHECK(udiffpair(we, 0) == -1);
			be->o.hex = 0;
		}
	}
	diffpair_reset();
	return 0;
}

/* A third, unpaired window is untouched by pairing and edits */
static int lifecycle_third_window(void)
{
	Screen *s = make_screen(40, 12);
	B *a = make_buffer("A\nB\nC");
	B *b = make_buffer("A\nX\nY\nB\nC");
	B *c = make_buffer("1\n2\n3");
	W *wa = make_w(s, a, 0, 4);
	W *wb = make_w(s, b, 4, 4);
	W *wc = make_w(s, c, 8, 4);
	BW *ba = (BW *) wa->object;
	BW *bc = (BW *) wc->object;
	off_t saved_top, saved_cur;

	ensure_init();
	ring_three(wa, wb, wc, 4);
	maint = s;
	TASK_CHECK(udiffpair(wa, 0) == 0);
	TASK_CHECK(bwdiffpaired(bc) == 0);
	saved_top = bc->top->line;
	saved_cur = bc->cursor->line;

	/* Edits on a paired buffer realign only that pair */
	binsm(ba->cursor, "Z\n", 2);
	TASK_CHECK(pair_of(wa)->dirty == 1);
	diffpair_refresh(pair_of(wa));
	TASK_CHECK(bc->top->line == saved_top);
	TASK_CHECK(bc->cursor->line == saved_cur);
	TASK_CHECK(bc->b->eof->line == 2);

	/* Dissolving the pair leaves the third window independent */
	TASK_CHECK(udiffunpair(wa, 0) == 0);
	TASK_CHECK(bwdiffpaired(bc) == 0);
	TASK_CHECK(bc->top->line == saved_top);
	diffpair_reset();
	return 0;
}

/* ---------- registration ---------- */

const struct task_case task_cases[] = {
	{ "alignment", "example", alignment_example },
	{ "alignment", "repeats", alignment_repeats },
	{ "alignment", "exact_bytes", alignment_exact_bytes },
	{ "alignment", "empty_and_trailing_lf", alignment_empty_and_trailing_lf },
	{ "viewport", "placeholders", viewport_placeholders },
	{ "viewport", "paging", viewport_paging },
	{ "viewport", "resize", viewport_resize },
	{ "viewport", "focus_switch", viewport_focus_switch },
	{ "lifecycle", "edit_undo", lifecycle_edit_undo },
	{ "lifecycle", "unpair_close", lifecycle_unpair_close },
	{ "lifecycle", "third_window", lifecycle_third_window },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
