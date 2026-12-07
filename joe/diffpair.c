/*
 *	Paired diff windows
 *	Copyright
 *		(C) 2026 Joseph H. Allen
 *
 *	This file is part of JOE (Joe's Own Editor)
 */
#include "types.h"

/* Registry of all active pairs */
static struct diff_pair *diff_pairs;

/* ---------- small helpers ---------- */

static int diff_side_of(struct diff_pair *dp, BW *bw)
{
	if (dp->bw[0] == bw)
		return 0;
	return 1;
}

struct diff_pair *bwdiffpair(BW *bw)
{
	struct diff_pair *dp;

	for (dp = diff_pairs; dp; dp = dp->next)
		if (dp->bw[0] == bw || dp->bw[1] == bw)
			return dp;
	return NULL;
}

int bwdiffpaired(BW *bw)
{
	return bwdiffpair(bw) != NULL;
}

int bwdiffblanktop(BW *bw)
{
	struct diff_pair *dp = bwdiffpair(bw);

	if (!dp)
		return 0;
	return diffpair_line_at(dp, diff_side_of(dp, bw), dp->vtop) < 0;
}

off_t diffpair_line_at(struct diff_pair *dp, int side, off_t row)
{
	if (row < 0 || row >= dp->nrows)
		return -1;
	return side == 0 ? dp->left[row] : dp->right[row];
}

off_t diffpair_row_of(struct diff_pair *dp, int side, off_t line)
{
	off_t *map = side == 0 ? dp->left : dp->right;
	off_t lo, hi;

	/* Real lines occur in increasing order, with blanks between them */
	lo = 0;
	hi = dp->nrows;
	while (lo < hi) {
		off_t mid = lo + (hi - lo) / 2;
		off_t val = map[mid];
		if (val == line)
			return mid;
		if (val < 0 || val < line)
			lo = mid + 1;
		else
			hi = mid;
	}
	return -1;
}

/* ---------- line extraction and LCS ---------- */

static char **diff_lines(B *b, off_t n)
{
	char **lines = (char **) joe_malloc(n * SIZEOF(char *));
	P *p = pdup(b->bof, "diff_lines");
	off_t k;

	for (k = 0; k != n; ++k) {
		P *q;
		off_t len;
		pline(p, k);
		q = pdup(p, "diff_lines");
		p_goto_eol(q);
		len = q->byte - p->byte;
		lines[k] = brs(p, TO_DIFF_OK(len));
		prm(q);
	}
	prm(p);
	return lines;
}

static void diff_lines_free(char **lines, off_t n)
{
	off_t k;

	for (k = 0; k != n; ++k)
		joe_free(lines[k]);
	joe_free(lines);
}

/* Build the aligned visual rows from the lexicographically smallest longest
 * common subsequence of (left line, right line) index pairs. */
static void diff_align(struct diff_pair *dp, char **a, off_t n, char **b, off_t m)
{
	off_t r, c;
	int *suf;	/* Suffix LCS lengths: suf[i*(m+1)+j] for a[i..], b[j..] */
	off_t *lmap, *rmap;
	off_t used = 0;
	off_t i, j, need;
	off_t cells = (n + 1) * (m + 1);
	off_t mapcap = n + m + 1;

	suf = (int *) joe_calloc(cells, SIZEOF(int));
	for (r = n - 1; r >= 0; --r)
		for (c = m - 1; c >= 0; --c) {
			int skip_a = suf[(r + 1) * (m + 1) + c];
			int skip_b = suf[r * (m + 1) + c + 1];
			int best = skip_a > skip_b ? skip_a : skip_b;
			if (!zcmp(a[r], b[c])) {
				int take = 1 + suf[(r + 1) * (m + 1) + c + 1];
				if (take > best)
					best = take;
			}
			suf[r * (m + 1) + c] = best;
		}

	lmap = (off_t *) joe_malloc(mapcap * SIZEOF(off_t));
	rmap = (off_t *) joe_malloc(mapcap * SIZEOF(off_t));

	/* Greedy forward walk: at every step take the smallest pair (i,j) that
	 * can still complete a longest common subsequence.  This yields the
	 * lexicographically smallest sequence of matched index pairs. */
	i = j = 0;
	need = suf[0];
	while (need > 0) {
		off_t ii = i;
		int found = 0;

		while (ii < n && suf[ii * (m + 1) + j] >= need) {
			off_t jj = j;
			while (jj < m) {
				if (!zcmp(a[ii], b[jj]) && 1 + suf[(ii + 1) * (m + 1) + jj + 1] == need) {
					/* Emit the differing blocks before this match */
					off_t di, dj;
					for (di = i; di < ii; ++di) {
						lmap[used] = di;
						rmap[used] = -1;
						++used;
					}
					for (dj = j; dj < jj; ++dj) {
						lmap[used] = -1;
						rmap[used] = dj;
						++used;
					}
					lmap[used] = ii;
					rmap[used] = jj;
					++used;
					i = ii + 1;
					j = jj + 1;
					--need;
					found = 1;
					break;
				}
				++jj;
			}
			if (found)
				break;
			++ii;
		}
		/* The table guarantees a match; guard against an infinite loop. */
		if (!found)
			break;
	}
	/* Trailing unmatched blocks */
	while (i < n) {
		lmap[used] = i++;
		rmap[used] = -1;
		++used;
	}
	while (j < m) {
		lmap[used] = -1;
		rmap[used] = j++;
		++used;
	}

	joe_free(suf);
	dp->left = lmap;
	dp->right = rmap;
	dp->nrows = used;
}

/* ---------- top synchronization ---------- */

/* Point a window's top pointer at the real line on or after the current
 * common visual top; when the rest of the side is virtual blanks, use the
 * last real line. */
static void sync_top(BW *bw, int side)
{
	struct diff_pair *dp = bwdiffpair(bw);
	off_t *map = side == 0 ? dp->left : dp->right;
	off_t row;
	off_t target = -1;

	for (row = dp->vtop; row < dp->nrows; ++row) {
		if (map[row] >= 0) {
			target = map[row];
			break;
		}
	}
	if (target < 0) {
		off_t last = bw->b->eof->line;
		/* Find the last real row of this side */
		for (row = dp->nrows - 1; row >= 0; --row)
			if (map[row] >= 0) {
				last = map[row];
				break;
			}
		target = last;
	}
	pline(bw->top, target);
	p_goto_bol(bw->top);
}

void diffpair_resize(struct diff_pair *dp)
{
	if (dp->vtop >= dp->nrows)
		dp->vtop = dp->nrows - 1;
	if (dp->vtop < 0)
		dp->vtop = 0;
	sync_top(dp->bw[0], 0);
	sync_top(dp->bw[1], 1);
	msetI(dp->bw[0]->t->t->updtab + dp->bw[0]->y, 1, dp->bw[0]->h);
	msetI(dp->bw[1]->t->t->updtab + dp->bw[1]->y, 1, dp->bw[1]->h);
}

/* ---------- rebuild after edits ---------- */

void diffpair_refresh(struct diff_pair *dp)
{
	BW *active;
	int active_side;
	off_t old_height = 0;
	off_t cursor_row;
	off_t nleft, nright;
	char **la, **ra;

	if (!dp || !dp->dirty)
		return;

	active = maint && maint->curwin ? (BW *) maint->curwin->object : NULL;
	if (active != dp->bw[0] && active != dp->bw[1])
		active = dp->bw[0];
	/* An edit recorded its driving window explicitly; a plain redraw with no
	 * intervening edit uses the current (or first) window. */
	if (dp->have_height && dp->saved_bw)
		active = dp->saved_bw;
	active_side = diff_side_of(dp, active);

	/* The edit hook saved the active cursor's screen height against the
	 * old table before the edit moved any pointers. */
	if (dp->have_height)
		old_height = dp->saved_height;
	else {
		cursor_row = diffpair_row_of(dp, active_side, active->cursor->line);
		if (cursor_row >= 0)
			old_height = cursor_row - dp->vtop;
	}

	nleft = dp->bw[0]->b->eof->line + 1;
	nright = dp->bw[1]->b->eof->line + 1;
	la = diff_lines(dp->bw[0]->b, nleft);
	ra = diff_lines(dp->bw[1]->b, nright);

	joe_free(dp->left);
	joe_free(dp->right);
	dp->left = NULL;
	dp->right = NULL;
	dp->nrows = 0;
	diff_align(dp, la, nleft, ra, nright);
	diff_lines_free(la, nleft);
	diff_lines_free(ra, nright);

	/* Keep the active cursor at its previous screen height, clamping only at
	 * the two ends of the document. */
	cursor_row = diffpair_row_of(dp, active_side, active->cursor->line);
	if (cursor_row >= 0) {
		dp->vtop = cursor_row - old_height;
		if (dp->vtop < 0)
			dp->vtop = 0;
		if (dp->vtop >= dp->nrows)
			dp->vtop = dp->nrows - 1;
	} else {
		if (dp->vtop >= dp->nrows)
			dp->vtop = dp->nrows - 1;
		if (dp->vtop < 0)
			dp->vtop = 0;
	}
	dp->saved_height = old_height;
	dp->have_height = 1;
	dp->dirty = 0;
	sync_top(dp->bw[0], 0);
	sync_top(dp->bw[1], 1);
	msetI(dp->bw[0]->t->t->updtab + dp->bw[0]->y, 1, dp->bw[0]->h);
	msetI(dp->bw[1]->t->t->updtab + dp->bw[1]->y, 1, dp->bw[1]->h);
}

void diffpair_notify(B *b)
{
	struct diff_pair *dp;

	for (dp = diff_pairs; dp; dp = dp->next)
		if (dp->bw[0]->b == b || dp->bw[1]->b == b) {
			/* The notification runs before the edit's pointer fixups,
			 * so on the first edit of a batch the cursor line still
			 * agrees with the old table.  Keep that screen height even
			 * when an undo unit performs several edits before the next
			 * draw or navigation rebuilds the alignment. */
			if (!dp->dirty) {
				BW *active;
				int side;
				off_t row;

				active = maint && maint->curwin ? (BW *) maint->curwin->object : NULL;
				if (active != dp->bw[0] && active != dp->bw[1])
					active = dp->bw[0];
				side = diff_side_of(dp, active);
				row = diffpair_row_of(dp, side, active->cursor->line);
				if (row >= 0) {
					dp->saved_height = row - dp->vtop;
					dp->have_height = 1;
					dp->saved_bw = active;
				} else
					dp->have_height = 0;
			}
			dp->dirty = 1;
		}
}

/* ---------- navigation ---------- */

/* Follow the active cursor: make sure its visual row is inside the window.
 * Returns true when the common top moved. */
int diffpair_follow(BW *bw)
{
	struct diff_pair *dp = bwdiffpair(bw);
	off_t row, newtop;
	int side;

	if (!dp)
		return 0;
	diffpair_refresh(dp);
	/* A focus switch alone never moves the shared top: only the window that
	 * was already driving this pair (or one that has since run a movement
	 * command) may scroll it. */
	if (dp->last_active && dp->last_active != bw)
		return 0;
	side = diff_side_of(dp, bw);
	row = diffpair_row_of(dp, side, bw->cursor->line);
	if (row < 0)
		return 0;
	if (row >= dp->vtop && row < dp->vtop + bw->h)
		return 0;
	if (row < dp->vtop)
		newtop = row;
	else if (opt_mid) {
		newtop = row - bw->h / 2;
		if (newtop < 0)
			newtop = 0;
	} else
		newtop = row - (bw->h - 1);
	if (newtop < 0)
		newtop = 0;
	if (newtop >= dp->nrows)
		newtop = dp->nrows - 1;
	if (newtop == dp->vtop)
		return 0;
	dp->vtop = newtop;
	sync_top(dp->bw[0], 0);
	sync_top(dp->bw[1], 1);
	return 1;
}

void diffpair_scroll(BW *bw, off_t n)
{
	struct diff_pair *dp = bwdiffpair(bw);
	off_t newtop;

	if (!dp)
		return;
	diffpair_refresh(dp);
	dp->last_active = bw;
	newtop = dp->vtop + n;
	if (newtop < 0)
		newtop = 0;
	if (newtop >= dp->nrows)
		newtop = dp->nrows - 1;
	dp->vtop = newtop;
	sync_top(dp->bw[0], 0);
	sync_top(dp->bw[1], 1);
	msetI(dp->bw[0]->t->t->updtab + dp->bw[0]->y, 1, dp->bw[0]->h);
	msetI(dp->bw[1]->t->t->updtab + dp->bw[1]->y, 1, dp->bw[1]->h);
}

/* ---------- shared drawing support ---------- */

/* What a paired window shows on a screen-relative row.  Returns the real line
 * number (0-based), or -1 for a virtual blank.  The same mapping drives the
 * real screen generator in bw.c. */
off_t bwdiff_screen_line(BW *bw, ptrdiff_t screen_row)
{
	struct diff_pair *dp = bwdiffpair(bw);
	off_t vrow;

	if (!dp)
		return bw->top->line + screen_row;
	vrow = dp->vtop + screen_row;
	return diffpair_line_at(dp, diff_side_of(dp, bw), vrow);
}

/* Screen-relative row of the window's real cursor */
off_t bwdiff_cursor_row(BW *bw)
{
	struct diff_pair *dp = bwdiffpair(bw);
	off_t row;

	if (!dp)
		return bw->cursor->line - bw->top->line;
	row = diffpair_row_of(dp, diff_side_of(dp, bw), bw->cursor->line);
	if (row < 0)
		return 0;
	return row - dp->vtop;
}

/* A movement command started in this window: it now drives the common top.
 * Merely switching focus (an edupd() with no movement) never moves the top. */
void diffpair_activate(BW *bw)
{
	struct diff_pair *dp = bwdiffpair(bw);

	if (dp)
		dp->last_active = bw;
}

/* ---------- lifecycle ---------- */

void diffpair_drop(BW *bw)
{
	struct diff_pair *dp = bwdiffpair(bw);
	struct diff_pair **pp;
	int k;

	if (!dp)
		return;
	for (pp = &diff_pairs; *pp; pp = &(*pp)->next)
		if (*pp == dp) {
			*pp = dp->next;
			break;
		}
	for (k = 0; k < 2; ++k) {
		BW *survivor = dp->bw[k];
		int side = k;
		off_t *map = side == 0 ? dp->left : dp->right;
		off_t row, target = -1;

		if (survivor == bw || !survivor->parent)
			continue;
		/* Nearest real line at or after the old common top */
		for (row = dp->vtop; row < dp->nrows; ++row)
			if (map[row] >= 0) {
				target = map[row];
				break;
			}
		if (target < 0)
			target = survivor->b->eof->line;
		pline(survivor->top, target);
		p_goto_bol(survivor->top);
		if (survivor->cursor->line < survivor->top->line) {
			pline(survivor->cursor, survivor->top->line);
			p_goto_bol(survivor->cursor);
		}
		msetI(survivor->t->t->updtab + survivor->y, 1, survivor->h);
	}
	joe_free(dp->left);
	joe_free(dp->right);
	joe_free(dp);
}

void diffpair_reset(void)
{
	while (diff_pairs) {
		struct diff_pair *dp = diff_pairs;
		diff_pairs = dp->next;
		joe_free(dp->left);
		joe_free(dp->right);
		joe_free(dp);
	}
}

/* Find the next ordinary editing window in the screen window ring */
static BW *next_edit_bw(W *w)
{
	W *q;

	for (q = w->link.next; q != w; q = q->link.next) {
		BW *cand;
		if (q->y < 0 || q->watom != &watomtw || !q->object)
			continue;
		cand = (BW *) q->object;
		if (cand->o.hex)
			continue;
		if (cand->b == ((BW *) w->object)->b)
			continue;
		return cand;
	}
	return NULL;
}

/* ---------- editor commands ---------- */

int udiffpair(W *w, int k)
{
	BW *bw, *other;
	struct diff_pair *dp;
	off_t height0;
	off_t row;

	WIND_BW(bw, w);
	if (bw->o.hex)
		return -1;
	other = next_edit_bw(w);
	if (!other)
		return -1;

	/* Re-pairing first dissolves the old relationships of both windows */
	diffpair_drop(bw);
	diffpair_drop(other);

	/* The active cursor keeps its present screen height when pairing */
	height0 = bw->cursor->line - bw->top->line;
	if (height0 < 0)
		height0 = 0;
	if (height0 >= bw->h)
		height0 = bw->h - 1;

	dp = (struct diff_pair *) joe_malloc(SIZEOF(struct diff_pair));
	dp->bw[0] = bw;
	dp->bw[1] = other;
	dp->last_active = bw;
	dp->vtop = 0;
	dp->nrows = 0;
	dp->left = NULL;
	dp->right = NULL;
	dp->dirty = 1;
	dp->have_height = 0;
	dp->saved_bw = NULL;
	dp->next = diff_pairs;
	diff_pairs = dp;

	diffpair_refresh(dp);
	row = diffpair_row_of(dp, 0, bw->cursor->line);
	if (row >= 0) {
		dp->vtop = row - height0;
		if (dp->vtop < 0)
			dp->vtop = 0;
		if (dp->vtop >= dp->nrows)
			dp->vtop = dp->nrows - 1;
		sync_top(dp->bw[0], 0);
		sync_top(dp->bw[1], 1);
	}
	dp->saved_height = height0;
	dp->have_height = 1;
	msetI(bw->t->t->updtab + bw->y, 1, bw->h);
	msetI(other->t->t->updtab + other->y, 1, other->h);
	return 0;
}

int udiffunpair(W *w, int k)
{
	BW *bw;

	WIND_BW(bw, w);
	if (!bwdiffpair(bw))
		return -1;
	diffpair_drop(bw);
	return 0;
}
