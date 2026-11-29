# LTC sample-clock API

Add these declarations to src/ltc.h (inside its existing C linkage block). Implement them in the production library; all src/*.c are built by the supplied Makefile. Also add new production files to src/Makefile.am's upstream source list.

```c
typedef struct LTCClock LTCClock;
typedef struct {
    int fps, drop_frame, direction;
    LTCFrame origin;
    double min_samples_per_frame, max_samples_per_frame;
    ltc_off_t jitter;
    size_t capacity;
} LTCClockConfig;
enum {
    LTC_CLOCK_OK = 0,
    LTC_CLOCK_INVALID = -1,
    LTC_CLOCK_FULL = -2,
    LTC_CLOCK_CONFLICT = -3,
    LTC_CLOCK_UNLOCKED = -4
};
LTCClock *ltc_clock_create(const LTCClockConfig *config);
void ltc_clock_free(LTCClock *clock);
int ltc_clock_reset(LTCClock *clock, const LTCClockConfig *config);
int ltc_clock_add(LTCClock *clock, const LTCFrameExt *frame);
int ltc_clock_bounds(const LTCClock *clock, const LTCFrame *label,
                     double *lower, double *upper);
```

Objects own their configuration and observations. create returns NULL on invalid configuration or allocation failure. free(NULL) does nothing. reset accepts a complete new configuration, clears observations on success, and leaves the old object intact on failure. Use INVALID also for allocation failure in int-returning functions. Calls are serial. No current wall clock, devices, or dates are used. Old APIs and LTCFrameExt layout stay compatible.

Configuration: fps is 24, 25, or 30; drop_frame is 0 or 1 and can be 1 only at fps=30 (30000/1001 labeling). direction is +1 or -1. Bounds on samples per advancing LTC frame are finite and satisfy 1 <= min <= max <= 1000000. jitter is an integer in [0,1048576], in audio samples; capacity is 4..128 observations. origin must be a valid label of this configuration. Accept equal slope limits and jitter=0. No external packages.

A label's decimal digits must be legal BCD, 00<=hours<=23, 00<=minutes,seconds<=59, 0<=frames<fps. dfbit must match drop_frame. At DF, labels 00 and 01 in second zero of each non-tenth minute are illegal; reject rather than normalize. Date, user, parity, sync, and other bits do not affect this mapping. For validation, inspect digits before using any converter that could normalize them.

Let ordinal be the number of actual frames since label 00:00:00:00. At DF the two skipped numbers are not actual frames. Let N be actual frames per 24h. Compute the unique signed modular distance delta from origin to label in [-N/2,N/2); require |delta|<=100000. The advancing coordinate is x=direction*delta. Apply this to both observations and queries, independently of previous labels; a wrong first observation must not poison all later coordinates. origin fixes the day interpretation. This does not infer dates or splice boundaries. No requirement that observed x be monotone: one legal but wrong label may be out of order.

add takes the label from frame.ltc and y from frame.off_start. off_start is an absolute audio-sample coordinate in [-2^40,2^40] and must strictly increase relative to the last accepted observation. frame.reverse != 0 must agree with direction==-1. off_end, volume and biphase_tics are unused. Missing LTC frames are allowed; audio positions and label increments need not be adjacent. Nulls, invalid labels, wrong direction or illegal positions give INVALID; a valid observation at capacity gives FULL. Both leave the object unchanged.

For observations (x_i,y_i), define F as all real (a,b) with min<=b<=max such that |a+b*x_i-y_i|<=jitter for all but at most one observation. The omitted observation, if any, is unknown; keep every feasible hypothesis. If the hypothetical append would make F empty, add returns CONFLICT and changes nothing. This rule applies from the first observation onward. The tolerance for one bad observation is per object since reset, not per query or per consecutive pair. There is no automatic eviction.

bounds returns UNLOCKED until there are four accepted observations, without writing either output. Otherwise it returns the tight closed hull [min_F(a+b*x),max_F(a+b*x)] for the requested label. A disconnected projected set still returns its outer hull. A least-squares line or a preselected omitted index is insufficient. A single feasible line or point is valid. Finite output error must be <=1e-5+8e-15*abs(exact_endpoint) samples. This numerical allowance must not be used to admit materially inconsistent observations. Invalid query arguments return INVALID. On every failed bounds call both outputs stay unchanged; successful and failed queries never alter future results. lower and upper must be non-null and distinct.

For a concrete ambiguity, use origin 00:00:00:00 at 25fps, direction +1, jitter=1, slope in [1921,1925]. Labels 0,1,2,3 at samples 0,1923,3844,5772 have two feasible omission hypotheses. At label 4 the projected components are [7685,7691] and [7694.5,23093/3]. The returned hull is [7685,23093/3]. These figures are observable examples, not a restriction on implementation strategy.
