/*
 *	Paired diff windows
 *	Copyright
 *		(C) 2026 Joseph H. Allen
 *
 *	This file is part of JOE (Joe's Own Editor)
 */

/* A diff pair aligns two ordinary text windows showing different buffers by
 * a longest common subsequence of whole lines.  Each window keeps its own
 * real cursor, selection and horizontal scroll; the alignment only governs
 * which visual row each real line is drawn on and where the shared top row
 * sits.  Missing lines on one side are shown as blank virtual rows and are
 * never inserted into the buffer.
 */

struct diff_pair {
	struct diff_pair *next;	/* Registry link */
	BW *bw[2];		/* The two aligned windows */
	BW *last_active;	/* Window whose cursor last drove the common top */
	off_t vtop;		/* Current common top: aligned visual row index */
	off_t nrows;		/* Number of aligned visual rows */
	off_t *left;		/* Real line number per visual row, or -1 for a blank */
	off_t *right;
	bool dirty;		/* Alignment must be rebuilt before next draw/navigation */
	BW *saved_bw;		/* Window whose cursor produced saved_height */
	off_t saved_height;	/* Active cursor screen height saved at the edit hook */
	bool have_height;	/* saved_height is valid */
};

/* Editor commands (also used directly by the task test driver) */
int udiffpair(W *w, int k);
int udiffunpair(W *w, int k);

/* True when this window belongs to a diff pair */
int bwdiffpaired(BW *bw);

/* Return the pair of a window, or NULL */
struct diff_pair *bwdiffpair(BW *bw);

/* True when the window's top visual row is currently a virtual blank */
int bwdiffblanktop(BW *bw);

/* Forget every pair (used when buffers and windows are torn down) */
void diffpair_reset(void);

/* Rebuild the alignment of a pair from the current buffer contents.  Nothing
 * happens when the pair is not marked dirty.  The active window's cursor line
 * keeps its screen height where possible; the other window follows the new
 * common top. */
void diffpair_refresh(struct diff_pair *dp);

/* Force a rebuild before the next draw or navigation (buffer edit hook) */
void diffpair_notify(B *b);

/* Make sure the cursor of this (active) window is visible in the aligned
 * view, moving the common top when needed. */
int diffpair_follow(BW *bw);

/* A movement command started in this window: it now drives the common top.
 * Merely switching focus without moving never changes the top. */
void diffpair_activate(BW *bw);

/* Move the common top by n aligned visual rows (n may be negative).  The
 * cursor is not moved. */
void diffpair_scroll(BW *bw, off_t n);

/* Window geometry changed: keep the same aligned row as the common top and
 * re-clip each side. */
void diffpair_resize(struct diff_pair *dp);

/* Detach a window from its pair.  The surviving window returns to an ordinary
 * view with its top on the nearest real line at or after the old common top. */
void diffpair_drop(BW *bw);

/* Index of the visual row showing a real line, or -1 */
off_t diffpair_row_of(struct diff_pair *dp, int side, off_t line);

/* Real line shown on a visual row, or -1 for a virtual blank */
off_t diffpair_line_at(struct diff_pair *dp, int side, off_t row);

/* Real line shown on a screen-relative row of this window, or -1 for a
 * virtual blank.  Unpaired windows get the ordinary top-relative line. */
off_t bwdiff_screen_line(BW *bw, ptrdiff_t screen_row);

/* Screen-relative row of the window's real cursor */
off_t bwdiff_cursor_row(BW *bw);
