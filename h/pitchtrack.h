/*
 * pitchtrack
 *
 * Optional stable tracking path built on top of pitchamdf.
 *
 * The legacy sp_pitchamdf module and its ABI are left untouched.  This
 * tracker owns an sp_pitchamdf engine plus the extra state needed for:
 *
 *  - a public RMS noise gate (low energy windows still report RMS, but
 *    pitch smoothing is frozen),
 *  - lock loss after a configurable number of consecutive low energy
 *    windows, allowing the next phrase to re-lock at any octave,
 *  - octave-stable period selection: for a locked window the current
 *    period and the valid half/double periods are compared with the AMDF
 *    cost alone, and a near-octave change (defined in cents against the
 *    last trusted period) must be supported for several consecutive
 *    windows before it is committed.
 *
 * Analysis advances one window at a time, exactly when the underlying
 * engine completes a window.  Sample calls in between repeat the last
 * reported (cps, rms, locked) tuple.
 */

typedef struct {
    /* Wrapped legacy engine.  Still exercised every sample; the tracker
     * keeps its own ring buffer and its own AMDF evaluation for the
     * candidate periods, so no legacy field semantics are changed. */
    sp_pitchamdf amdf;

    /* ---- public configuration (set after _init, before _compute) ---- */

    /* Window RMS below this threshold counts as a low energy window. */
    SPFLOAT rms_thresh;
    /* Half width (in cents) of the unison / +/- octave search windows
     * around the last trusted period. */
    SPFLOAT cent_tol;
    /* Number of consecutive low energy windows before the lock drops. */
    int drop_windows;
    /* Number of consecutive energetic windows that must support the same
     * near-octave candidate before the change is committed.  1 commits on
     * the first window with sufficient evidence. */
    int confirm_windows;
    /* Two normalized AMDF costs are treated as equal scores when their
     * difference is at most this value (normalized cost = mean absolute
     * difference divided by the window RMS, so the unit is relative). */
    SPFLOAT cost_tol;

    /* ---- read-only state ---- */

    int locked;            /* 1 while a pitch is locked */
    int32_t trusted_peri;  /* last trusted period in engine samples */
    int low_count;         /* consecutive low energy windows */
    int pend_count;        /* consecutive windows supporting pend_peri */
    int32_t pend_peri;     /* pending near-octave candidate period */
    int pend_kind;         /* +1 = octave up (half period),
                            * -1 = octave down (double period), 0 = none */
    uint64_t windows;      /* completed analysis windows */

    SPFLOAT out_cps;
    SPFLOAT out_rms;
    int out_locked;

    /* ---- private state ---- */

    int32_t minperi;
    int32_t maxperi;
    int32_t size;          /* analysis window length in input samples */
    int32_t eng_prev_index;
    SPFLOAT srate;

    SPFLOAT *ring;
    int32_t ring_cap;
    int32_t ring_pos;
    int32_t filled;
} sp_pitchtrack;

int sp_pitchtrack_create(sp_pitchtrack **t);
int sp_pitchtrack_destroy(sp_pitchtrack **t);
int sp_pitchtrack_init(sp_data *sp, sp_pitchtrack *t,
    SPFLOAT imincps, SPFLOAT imaxcps);
int sp_pitchtrack_compute(sp_data *sp, sp_pitchtrack *t, SPFLOAT *in,
    SPFLOAT *cps, SPFLOAT *rms, int *locked);
