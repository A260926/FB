/* Copyright (c) 1997-1999 Miller Puckette.
* For information on usage and redistribution, and for a DISCLAIMER OF ALL
* WARRANTIES, see the file, "LICENSE.txt," in this distribution.  */

/*  sig~ and line~ control-to-signal converters;
    snapshot~ signal-to-control converter.
*/

#include "m_pd.h"
#include "m_imp.h"
#include "math.h"

/* -------------------------- sig~ ------------------------------ */
static t_class *sig_tilde_class;

typedef struct _sig
{
    t_object x_obj;
    t_atom *x_vec;
    int x_n;
} t_sig;

static void sig_tilde_float(t_sig *x, t_floatarg f)
{
    x->x_vec[0].a_w.w_float = f;
}

static void sig_tilde_dsp(t_sig *x, t_signal **sp)
{
    int i;
    signal_setmultiout(sp, x->x_n);
    for (i = 0; i < x->x_n; i++)
        dsp_add_scalarcopy(&x->x_vec[i].a_w.w_float,
            sp[0]->s_vec + i * sp[0]->s_n, (t_int)sp[0]->s_n);
}

static void *sig_tilde_new(t_symbol *s, int argc, t_atom *argv)
{
    int i;
    t_sig *x = (t_sig *)pd_new(sig_tilde_class);
    if (argc > 0)
    {
        x->x_vec = (t_atom *)getbytes(argc * sizeof(*x->x_vec));
        for (i = 0; i < argc; i++)
            SETFLOAT(x->x_vec + i, atom_getfloat(argv + i));
        x->x_n = argc;
    }
    else
    {
        x->x_vec = (t_atom *)getbytes(sizeof(*x->x_vec));
        SETFLOAT(x->x_vec, 0);
        x->x_n = 1;
    }
    for (i = 1; i < x->x_n; i++)
        floatinlet_new(&x->x_obj, &x->x_vec[i].a_w.w_float);
    outlet_new(&x->x_obj, gensym("signal"));
    return (x);
}

static void sig_tilde_free(t_sig *x)
{
    freebytes(x->x_vec, x->x_n * sizeof(*x->x_vec));
}

static void sig_tilde_setup(void)
{
    sig_tilde_class = class_new(gensym("sig~"),
        (t_newmethod)sig_tilde_new, (t_method)sig_tilde_free,
            sizeof(t_sig), CLASS_MULTICHANNEL, A_GIMME, 0);
    class_addfloat(sig_tilde_class, (t_method)sig_tilde_float);
    class_addmethod(sig_tilde_class, (t_method)sig_tilde_dsp,
        gensym("dsp"), A_CANT, 0);
}

/* -------------------------- line~ ------------------------------ */
static t_class *line_tilde_class;

typedef struct _line
{
    t_object x_obj;
    t_sample x_target; /* target value of ramp */
    t_sample x_value; /* current value of ramp at block-borders */
    t_sample x_biginc;
    t_sample x_inc;
    t_float x_1overn;
    t_float x_dspticktomsec;
    t_float x_inletvalue;
    t_float x_inletwas;
    int x_ticksleft;
    int x_retarget;
} t_line;

static t_int *line_tilde_perform(t_int *w)
{
    t_line *x = (t_line *)(w[1]);
    t_sample *out = (t_sample *)(w[2]);
    int n = (int)(w[3]);
    t_sample f = x->x_value;

    if (PD_BIGORSMALL(f))
            x->x_value = f = 0;
    if (x->x_retarget)
    {
        int nticks = x->x_inletwas * x->x_dspticktomsec;
        if (!nticks) nticks = 1;
        x->x_ticksleft = nticks;
        x->x_biginc = (x->x_target - x->x_value)/(t_float)nticks;
        x->x_inc = x->x_1overn * x->x_biginc;
        x->x_retarget = 0;
    }
    if (x->x_ticksleft)
    {
        t_sample f = x->x_value;
        while (n--) *out++ = f, f += x->x_inc;
        x->x_value += x->x_biginc;
        x->x_ticksleft--;
    }
    else
    {
        t_sample g = x->x_value = x->x_target;
        while (n--)
            *out++ = g;
    }
    return (w+4);
}

/* TB: vectorized version */
static t_int *line_tilde_perf8(t_int *w)
{
    t_line *x = (t_line *)(w[1]);
    t_sample *out = (t_sample *)(w[2]);
    int n = (int)(w[3]);
    t_sample f = x->x_value;

    if (PD_BIGORSMALL(f))
        x->x_value = f = 0;
    if (x->x_retarget)
    {
        int nticks = x->x_inletwas * x->x_dspticktomsec;
        if (!nticks) nticks = 1;
        x->x_ticksleft = nticks;
        x->x_biginc = (x->x_target - x->x_value)/(t_sample)nticks;
        x->x_inc = x->x_1overn * x->x_biginc;
        x->x_retarget = 0;
    }
    if (x->x_ticksleft)
    {
        t_sample f = x->x_value;
        while (n--) *out++ = f, f += x->x_inc;
        x->x_value += x->x_biginc;
        x->x_ticksleft--;
    }
    else
    {
        t_sample f = x->x_value = x->x_target;
        for (; n; n -= 8, out += 8)
        {
            out[0] = f; out[1] = f; out[2] = f; out[3] = f;
            out[4] = f; out[5] = f; out[6] = f; out[7] = f;
        }
    }
    return (w+4);
}

static void line_tilde_float(t_line *x, t_float f)
{
    if (x->x_inletvalue <= 0)
    {
        x->x_target = x->x_value = f;
        x->x_ticksleft = x->x_retarget = 0;
    }
    else
    {
        x->x_target = f;
        x->x_retarget = 1;
        x->x_inletwas = x->x_inletvalue;
        x->x_inletvalue = 0;
    }
}

static void line_tilde_stop(t_line *x)
{
    x->x_target = x->x_value;
    x->x_ticksleft = x->x_retarget = 0;
}

static void line_tilde_dsp(t_line *x, t_signal **sp)
{
    if(sp[0]->s_n&7)
        dsp_add(line_tilde_perform, 3, x, sp[0]->s_vec, (t_int)sp[0]->s_n);
    else
        dsp_add(line_tilde_perf8, 3, x, sp[0]->s_vec, (t_int)sp[0]->s_n);
    x->x_1overn = 1./sp[0]->s_n;
    x->x_dspticktomsec = sp[0]->s_sr / (1000 * sp[0]->s_n);
}

static void *line_tilde_new(void)
{
    t_line *x = (t_line *)pd_new(line_tilde_class);
    outlet_new(&x->x_obj, gensym("signal"));
    floatinlet_new(&x->x_obj, &x->x_inletvalue);
    x->x_ticksleft = x->x_retarget = 0;
    x->x_value = x->x_target = x->x_inletvalue = x->x_inletwas = 0;
    return (x);
}

static void line_tilde_setup(void)
{
    line_tilde_class = class_new(gensym("line~"), line_tilde_new, 0,
        sizeof(t_line), 0, 0);
    class_addfloat(line_tilde_class, (t_method)line_tilde_float);
    class_addmethod(line_tilde_class, (t_method)line_tilde_dsp,
        gensym("dsp"), A_CANT, 0);
    class_addmethod(line_tilde_class, (t_method)line_tilde_stop,
        gensym("stop"), 0);
}

/* -------------------------- vline~ ------------------------------ */
static t_class *vline_tilde_class;
#include "s_stuff.h"    /* for DEFDACBLKSIZE; this should be in m_pd.h */
typedef struct _vseg
{
    double s_starttime;       /* host logical time in milliseconds */
    double s_stoptime;
    t_sample s_target;
    struct _vseg *s_next;
} t_vseg;

typedef struct _vline
{
    t_object x_obj;
    double x_basevalue;       /* value before the first surviving segment */
    double x_msecpersamp;     /* physical ms per sample at the top level */
    t_float x_inlet1;         /* ramp duration (ms) */
    t_float x_inlet2;         /* delay (ms) */
    t_vseg *x_list;           /* segments, ordered by start time */
    t_vseg *x_tail;
    unsigned int x_gcgen;     /* DSP tick generation of the last trimming */
    char x_inwindow;          /* set once the object runs in a block~ window */
        /* carried state for the legacy (never-windowed) incremental path */
    double x_value;
    double x_inc;
    double x_stoptime;
    t_sample x_target;
} t_vline;

static void vline_tilde_seek(t_vline *x, double t0, double msecpersamp,
    double *fp, double *incp, t_sample *targetp, double *stoptimep,
    t_vseg **sp);

    /* Evaluate the envelope at host time "t0" without emitting samples.
    This is the same segment arithmetic as the per-sample perform loop, so
    repeated overlap windows and "stop"/negative-delay messages observe the
    identical value the audio stream has at that host time. */
static double vline_tilde_valueat(t_vline *x, double t0, double msecpersamp)
{
    double f, inc, stoptime;
    t_sample target;
    t_vseg *s;
    vline_tilde_seek(x, t0, msecpersamp, &f, &inc, &target, &stoptime, &s);
    return (f);
}

    /* Advance the segment walker state up to host time "t0".  This mirrors
    the segment semantics of the per-sample loop below but runs without
    emitting samples, so that repeated overlap windows can recompute any
    host-time interval independently of earlier executions. */
static void vline_tilde_seek(t_vline *x, double t0, double msecpersamp,
    double *fp, double *incp, t_sample *targetp, double *stoptimep,
    t_vseg **sp)
{
    double f = x->x_basevalue, inc = 0, stoptime = 1e20;
    t_sample target = (t_sample)f;
    t_vseg *s = x->x_list;
    while (s && s->s_starttime < t0)
    {
        double incpermsec;
        if (stoptime <= s->s_starttime)
            f = target, inc = 0;
        if (s->s_stoptime <= s->s_starttime)
        {
            f = s->s_target;
            inc = 0;
        }
        else
        {
            double te = (t0 < s->s_stoptime ? t0 : s->s_stoptime);
            incpermsec = (s->s_target - f) /
                (s->s_stoptime - s->s_starttime);
            f = f + incpermsec * (te - s->s_starttime);
            inc = incpermsec * msecpersamp;
        }
        target = s->s_target;
        stoptime = s->s_stoptime;
        s = s->s_next;
    }
    if (stoptime <= t0)
        f = target, inc = 0;
    *fp = f;
    *incp = inc;
    *targetp = target;
    *stoptimep = stoptime;
    *sp = s;
}

    /* Original incremental, segment-consuming algorithm, used only by
    objects that have never lived in a block~ window.  Absolute host times
    only re-base the clock; the per-sample arithmetic is unchanged, so an
    ordinary patch keeps bit-identical output. */
static t_int *vline_tilde_perform_legacy(t_vline *x, t_sample *out, int n,
    t_int *w)
{
    double msecpersamp = x->x_msecpersamp;
    double f = x->x_value, inc = x->x_inc, stoptime = x->x_stoptime;
    t_sample target = x->x_target;
    double timenow = dsp_vline_toplevel_begin();
    t_vseg *s = x->x_list;
    int i;
    for (i = 0; i < n; i++)
    {
        double timenext = timenow + msecpersamp;
    checknext:
        if (s)
        {
            if (s->s_starttime < timenext)
            {
                if (stoptime <= timenext)
                    f = target, inc = 0;
                if (s->s_stoptime <= s->s_starttime)
                {
                    f = s->s_target;
                    inc = 0;
                }
                else
                {
                    double incpermsec = (s->s_target - f)/
                        (s->s_stoptime - s->s_starttime);
                    f = f + incpermsec * (timenext - s->s_starttime);
                    inc = incpermsec * msecpersamp;
                }
                target = s->s_target;
                stoptime = s->s_stoptime;
                x->x_list = s->s_next;
                if (!x->x_list)
                    x->x_tail = 0;
                t_freebytes(s, sizeof(*s));
                s = x->x_list;
                goto checknext;
            }
        }
        if (stoptime <= timenext)
            f = target, inc = 0, stoptime = 1e20;
        *out++ = (t_sample)f;
        f = f + inc;
        timenow = timenext;
    }
    x->x_value = f;
    x->x_inc = inc;
    x->x_target = target;
    x->x_stoptime = stoptime;
    return (w+4);
}

    /* Pure host-time evaluation shared by every block~ window execution and
    by objects that have ever been windowed (even if a later rebuild moved
    them back to the top level).  It never consumes the segment list, so the
    same envelope can be recomputed for any overlapping window and survives
    graph rebuilds. */
static t_int *vline_tilde_perform_pure(t_vline *x, t_sample *out, int n,
    const t_vlinewindow *win, unsigned int gen, t_int *w)
{
    double hostmpers = 1000.0 / sys_getsr();
    double msecpersamp, hostbegin, firsteval;
    double f, inc, stoptime, timenow;
    t_sample target;
    t_vseg *s;
    int i;

    if (win)
    {
        msecpersamp = win->w_msecpersamp;
        hostbegin = win->w_hostbegin;
    }
    else
    {
        msecpersamp = x->x_msecpersamp;
        hostbegin = dsp_vline_toplevel_begin();
    }

    if (gen != x->x_gcgen)
    {
            /* first execution in this DSP tick: drop segments that ended at
            or before the tick's host-time origin, since no window in this or
            any later tick can read them, and fold their target into the
            base value. */
        t_vseg *dead;
        double tickbegin = dsp_vline_toplevel_begin();
        x->x_gcgen = gen;
        while ((dead = x->x_list) && dead->s_stoptime <= tickbegin)
        {
            x->x_basevalue = dead->s_target;
            x->x_list = dead->s_next;
            t_freebytes(dead, sizeof(*dead));
        }
        if (!x->x_list)
            x->x_tail = 0;
    }
        /* every execution, including repeated overlap windows, is a pure
        function of the host-time interval it covers, so samples covered more
        than once always come out identical and already-delivered audio is
        never recomputed or altered.  The first local sample is evaluated one
        HOST sample after the window origin (the same phase as an ordinary
        block); later samples advance by the local sample spacing, which only
        differs from the host spacing under integer up/downsampling.  Hence
        samples landing on the host grid always equal the plain chain. */
    firsteval = hostbegin + hostmpers;
    vline_tilde_seek(x, firsteval, msecpersamp,
        &f, &inc, &target, &stoptime, &s);
    timenow = firsteval - msecpersamp;
    for (i = 0; i < n; i++)
    {
        double timenext = timenow + msecpersamp;
    checknext:
        if (s)
        {
            /* has starttime elapsed?  If so update value and increment */
            if (s->s_starttime < timenext)
            {
                if (stoptime <= timenext)
                    f = target, inc = 0;
                    /* if zero-length segment bash output value */
                if (s->s_stoptime <= s->s_starttime)
                {
                    f = s->s_target;
                    inc = 0;
                }
                else
                {
                    double incpermsec = (s->s_target - f)/
                        (s->s_stoptime - s->s_starttime);
                    f = f + incpermsec * (timenext - s->s_starttime);
                    inc = incpermsec * msecpersamp;
                }
                target = s->s_target;
                stoptime = s->s_stoptime;
                s = s->s_next;
                goto checknext;
            }
        }
        if (stoptime <= timenext)
            f = target, inc = 0, stoptime = 1e20;
        *out++ = (t_sample)f;
        f = f + inc;
        timenow = timenext;
    }
    return (w+4);
}

static t_int *vline_tilde_perform(t_int *w)
{
    t_vline *x = (t_vline *)(w[1]);
    t_sample *out = (t_sample *)(w[2]);
    int n = (int)(w[3]);
    const t_vlinewindow *win = dsp_vline_window();
    unsigned int gen = dsp_vline_gen();

    if (win)
        x->x_inwindow = 1;
        /* an object that has never been windowed keeps the legacy path for
        bit-identical ordinary-patch output; once windowed it stays on the
        pure host-time path even if a rebuild later removes the block~ */
    if (!win && !x->x_inwindow)
        return (vline_tilde_perform_legacy(x, out, n, w));
    return (vline_tilde_perform_pure(x, out, n, win, gen, w));
}

static void vline_tilde_stop(t_vline *x)
{
    t_vseg *s1, *s2;
        /* freeze the envelope at the value it has right now on the host
        clock rather than at a stale per-block value.  A top-level object
        uses the value its incremental perform carries forward; that value
        sits one host sample ahead of the last emitted sample (the per-sample
        loop increments "f" after each output), so a windowed object, which
        recomputes from absolute host time, evaluates one host sample ahead
        to land on the identical value. */
    if (x->x_inwindow)
    {
        double now = clock_gettimesince(0.0) + 1000.0 / sys_getsr();
        x->x_basevalue = vline_tilde_valueat(x, now, x->x_msecpersamp);
    }
    else
        x->x_basevalue = x->x_value;
    for (s1 = x->x_list; s1; s1 = s2)
        s2 = s1->s_next, t_freebytes(s1, sizeof(*s1));
    x->x_list = 0;
    x->x_tail = 0;
    x->x_inlet1 = x->x_inlet2 = 0;
    x->x_value = x->x_basevalue;
    x->x_inc = 0;
    x->x_target = (t_sample)x->x_basevalue;
    x->x_stoptime = 1e20;
}

static void vline_tilde_float(t_vline *x, t_float f)
{
    double timenow = clock_gettimesince(0.0);
    t_float inlet1 = (x->x_inlet1 < 0 ? 0 : x->x_inlet1);
    t_float inlet2 = x->x_inlet2;
    double starttime = timenow + inlet2;
    t_vseg *s1, *s2, *deletefrom = 0, *snew;
    if (PD_BIGORSMALL(f))
        f = 0;

        /* the host logical time at which this message is admitted is the
        scheduling boundary: samples strictly before it keep the schedule
        in force when they were first computed, samples from it onward use
        the new schedule.  Segment start times are absolute host times so
        the per-sample loop enforces this without further bookkeeping. */

        /* drop any segments whose stop time has passed, as can happen when
        we got sent segments while DSP was off.  This is to avoid situations
        where lots of them get added while DSP isn't running. We add 0.1 msec
        to the stop time limit just in case of truncation error in case it and
        the current time are logically, but not numerically, equal. */
    if (!pd_getdspstate())
    {
        while (x->x_list && timenow > x->x_list->s_stoptime + 0.1)
        {
            t_vseg *was = x->x_list;
            x->x_basevalue = was->s_target;
            x->x_list = x->x_list->s_next;
            freebytes(was, sizeof(*was));
        }
        if (!x->x_list)
            x->x_tail = 0;
    }
        /* negative delay input means stop and jump immediately to new value */
    if (inlet2 < 0)
    {
        vline_tilde_stop(x);
        x->x_basevalue = f;
        x->x_value = f;
        x->x_target = f;
        return;
    }
    snew = (t_vseg *)t_getbytes(sizeof(*snew));
        /* check if we append after the last segment.  We append when the new
        segment has a later starttime, or an equal starttime if the last was
        instantaneous and the new one isn't (in which case we'll do a
        jump-and-slide at that time.) */
    if (x->x_tail && (x->x_tail->s_starttime < starttime ||
            (x->x_tail->s_starttime == starttime &&
                x->x_tail->s_stoptime <= x->x_tail->s_starttime
                    && inlet1 > 0)))
    {
        deletefrom = 0;
        x->x_tail->s_next = snew;
    }
        /* check if we supplant the first item in the list.  We supplant
        an item by having an earlier starttime, or an equal starttime unless
        the equal one was instantaneous and the new one isn't. */
    else if (!x->x_list || x->x_list->s_starttime > starttime ||
        (x->x_list->s_starttime == starttime &&
            (x->x_list->s_stoptime > x->x_list->s_starttime || inlet1 <= 0)))
    {
        deletefrom = x->x_list;
        x->x_list = snew;
    }
    else
    {
        for (s1 = x->x_list; (s2 = s1->s_next); s1 = s2)
        {
            if (s2->s_starttime > starttime ||
                (s2->s_starttime == starttime &&
                    (s2->s_stoptime > s2->s_starttime || inlet1 <= 0)))
            {
                deletefrom = s2;
                s1->s_next = snew;
                goto didit;
            }
        }
        s1->s_next = snew;
        deletefrom = 0;
    didit: ;
    }
    while (deletefrom)
    {
        s1 = deletefrom->s_next;
        t_freebytes(deletefrom, sizeof(*deletefrom));
        deletefrom = s1;
    }
    snew->s_next = 0;
    snew->s_target = f;
    snew->s_starttime = starttime;
    snew->s_stoptime = starttime + inlet1;
    x->x_tail = snew;
    x->x_inlet1 = x->x_inlet2 = 0;
}

static void vline_tilde_dsp(t_vline *x, t_signal **sp)
{
    dsp_add(vline_tilde_perform, 3, x, sp[0]->s_vec, (t_int)sp[0]->s_n);
        /* only used for top-level canvases; reblocked canvases get their
        physical milliseconds per sample from the block~ window mapping */
    x->x_msecpersamp = ((double)1000) / sp[0]->s_sr;
}

static void *vline_tilde_new(void)
{
    t_vline *x = (t_vline *)pd_new(vline_tilde_class);
    outlet_new(&x->x_obj, gensym("signal"));
    floatinlet_new(&x->x_obj, &x->x_inlet1);
    floatinlet_new(&x->x_obj, &x->x_inlet2);
    x->x_inlet1 = x->x_inlet2 = 0;
    x->x_basevalue = 0;
    x->x_list = 0;
    x->x_tail = 0;
    x->x_gcgen = 0;
    x->x_inwindow = 0;
    x->x_value = x->x_inc = 0;
    x->x_target = 0;
    x->x_stoptime = 1e20;
    x->x_msecpersamp = 1000.0 / sys_getsr();
    return (x);
}

static void vline_tilde_setup(void)
{
    vline_tilde_class = class_new(gensym("vline~"), vline_tilde_new,
        (t_method)vline_tilde_stop, sizeof(t_vline), 0, 0);
    class_addfloat(vline_tilde_class, (t_method)vline_tilde_float);
    class_addmethod(vline_tilde_class, (t_method)vline_tilde_dsp,
        gensym("dsp"), A_CANT, 0);
    class_addmethod(vline_tilde_class, (t_method)vline_tilde_stop,
        gensym("stop"), 0);
}

/* -------------------------- snapshot~ ------------------------------ */
static t_class *snapshot_tilde_class;

typedef struct _snapshot
{
    t_object x_obj;
    t_float x_f;
    int x_n;
    t_atom *x_vec;
} t_snapshot;

static void *snapshot_tilde_new(void)
{
    t_snapshot *x = (t_snapshot *)pd_new(snapshot_tilde_class);
    x->x_vec = getbytes(sizeof(t_atom));
    SETFLOAT(x->x_vec, 0);
    x->x_n = 1;
    x->x_f = 0;
    outlet_new(&x->x_obj, &s_float);
    return (x);
}

static void snapshot_tilde_free(t_snapshot *x)
{
    freebytes(x->x_vec, x->x_n * sizeof(t_atom));
}

static t_int *snapshot_tilde_perform(t_int *w)
{
    t_sample *in = (t_sample *)(w[1]);
    t_atom *out = (t_atom *)(w[2]);
    int nchans = (int)(w[3]);
    int n = (int)(w[4]), i;
    for (i = 0; i < nchans; i++)
        SETFLOAT(out + i, in[i * n]);
    return (w+5);
}

static void snapshot_tilde_dsp(t_snapshot *x, t_signal **sp)
{
    int i, nchans = sp[0]->s_nchans;
    if (nchans != x->x_n)
    {
        x->x_vec = (t_atom *)resizebytes(x->x_vec,
            x->x_n * sizeof(t_atom), nchans * sizeof(t_atom));
        for (i = x->x_n; i < nchans; i++)
            SETFLOAT(x->x_vec + i, 0);
        x->x_n = nchans;
    }
    dsp_add(snapshot_tilde_perform, 4, sp[0]->s_vec + (sp[0]->s_n-1),
        x->x_vec, (t_int)nchans, (t_int)sp[0]->s_n);
}

static void snapshot_tilde_bang(t_snapshot *x)
{
    outlet_list(x->x_obj.ob_outlet, &s_list, x->x_n, x->x_vec);
}

static void snapshot_tilde_set(t_snapshot *x, t_symbol *s, int argc, t_atom *argv)
{
    int i;
    if (argc > 0)
    {
        for (i = 0; i < argc && i < x->x_n; i++)
            SETFLOAT(x->x_vec + i, atom_getfloat(argv + i));
    }
    else /* emulate previous A_DEFFLOAT behavior */
        SETFLOAT(x->x_vec, 0);
}

static void snapshot_tilde_setup(void)
{
    snapshot_tilde_class = class_new(gensym("snapshot~"),
        snapshot_tilde_new, (t_method)snapshot_tilde_free,
            sizeof(t_snapshot), CLASS_MULTICHANNEL, 0);
    CLASS_MAINSIGNALIN(snapshot_tilde_class, t_snapshot, x_f);
    class_addmethod(snapshot_tilde_class, (t_method)snapshot_tilde_dsp,
        gensym("dsp"), A_CANT, 0);
    class_addmethod(snapshot_tilde_class, (t_method)snapshot_tilde_set,
        gensym("set"), A_GIMME, 0);
    class_addbang(snapshot_tilde_class, snapshot_tilde_bang);
}

/* -------------------------- vsnapshot~ ------------------------------ */
static t_class *vsnapshot_tilde_class;

typedef struct _vsnapshot
{
    t_object x_obj;
    int x_n;
    int x_gotone;
    t_sample *x_vec;
    t_float x_f;
    t_float x_sampspermsec;
    double x_time;
} t_vsnapshot;

static void *vsnapshot_tilde_new(void)
{
    t_vsnapshot *x = (t_vsnapshot *)pd_new(vsnapshot_tilde_class);
    outlet_new(&x->x_obj, &s_float);
    x->x_f = 0;
    x->x_n = 0;
    x->x_vec = 0;
    x->x_gotone = 0;
    return (x);
}

static t_int *vsnapshot_tilde_perform(t_int *w)
{
    t_sample *in = (t_sample *)(w[1]);
    t_vsnapshot *x = (t_vsnapshot *)(w[2]);
    t_sample *out = x->x_vec;
    int n = x->x_n, i;
    for (i = 0; i < n; i++)
        out[i] = in[i];
    x->x_time = clock_getlogicaltime();
    x->x_gotone = 1;
    return (w+3);
}

static void vsnapshot_tilde_dsp(t_vsnapshot *x, t_signal **sp)
{
    int n = sp[0]->s_n;
    if (n != x->x_n)
    {
        if (x->x_vec)
            t_freebytes(x->x_vec, x->x_n * sizeof(t_sample));
        x->x_vec = (t_sample *)getbytes(n * sizeof(t_sample));
        x->x_gotone = 0;
        x->x_n = n;
    }
    x->x_sampspermsec = sp[0]->s_sr / 1000;
    dsp_add(vsnapshot_tilde_perform, 2, sp[0]->s_vec, x);
}

static void vsnapshot_tilde_bang(t_vsnapshot *x)
{
    t_sample val;
    if (x->x_gotone)
    {
        int indx = clock_gettimesince(x->x_time) * x->x_sampspermsec;
        if (indx < 0)
            indx = 0;
        else if (indx >= x->x_n)
            indx = x->x_n - 1;
        val = x->x_vec[indx];
    }
    else val = 0;
    outlet_float(x->x_obj.ob_outlet, val);
}

static void vsnapshot_tilde_ff(t_vsnapshot *x)
{
    if (x->x_vec)
        t_freebytes(x->x_vec, x->x_n * sizeof(t_sample));
}

static void vsnapshot_tilde_setup(void)
{
    vsnapshot_tilde_class = class_new(gensym("vsnapshot~"),
        vsnapshot_tilde_new, (t_method)vsnapshot_tilde_ff,
        sizeof(t_vsnapshot), 0, 0);
    CLASS_MAINSIGNALIN(vsnapshot_tilde_class, t_vsnapshot, x_f);
    class_addmethod(vsnapshot_tilde_class, (t_method)vsnapshot_tilde_dsp,
        gensym("dsp"), A_CANT, 0);
    class_addbang(vsnapshot_tilde_class, vsnapshot_tilde_bang);
}


/* ---------------- env~ - simple envelope follower. ----------------- */

#define MAXOVERLAP 32
#define INITVSTAKEN 64

typedef struct sigenv
{
    t_object x_obj;                 /* header */
    void *x_outlet;                 /* a "float" outlet */
    void *x_clock;                  /* a "clock" object */
    t_sample *x_buf;                   /* a Hanning window */
    int x_phase;                    /* number of points since last output */
    int x_period;                   /* requested period of output */
    int x_realperiod;               /* period rounded up to vecsize multiple */
    int x_npoints;                  /* analysis window size in samples */
    t_float x_result;                 /* result to output */
    t_sample x_sumbuf[MAXOVERLAP];     /* summing buffer */
    t_float x_f;
    int x_allocforvs;               /* extra buffer for DSP vector size */
} t_sigenv;

t_class *env_tilde_class;
static void env_tilde_tick(t_sigenv *x);

static void *env_tilde_new(t_floatarg fnpoints, t_floatarg fperiod)
{
    int npoints = fnpoints;
    int period = fperiod;
    t_sigenv *x;
    t_sample *buf;
    int i;

    if (npoints < 1) npoints = 1024;
    if (period < 1) period = npoints/2;
    if (period < npoints / MAXOVERLAP + 1)
        period = npoints / MAXOVERLAP + 1;
    if (!(buf = getbytes(sizeof(t_sample) * (npoints + INITVSTAKEN))))
    {
        pd_error(0, "env: couldn't allocate buffer");
        return (0);
    }
    x = (t_sigenv *)pd_new(env_tilde_class);
    x->x_buf = buf;
    x->x_npoints = npoints;
    x->x_phase = 0;
    x->x_period = period;
    for (i = 0; i < MAXOVERLAP; i++) x->x_sumbuf[i] = 0;
    for (i = 0; i < npoints; i++)
        buf[i] = (1. - cos((2 * 3.14159 * i) / npoints))/npoints;
    for (; i < npoints+INITVSTAKEN; i++) buf[i] = 0;
    x->x_clock = clock_new(x, (t_method)env_tilde_tick);
    x->x_outlet = outlet_new(&x->x_obj, gensym("float"));
    x->x_f = 0;
    x->x_allocforvs = INITVSTAKEN;
    return (x);
}

static t_int *env_tilde_perform(t_int *w)
{
    t_sigenv *x = (t_sigenv *)(w[1]);
    t_sample *in = (t_sample *)(w[2]);
    int n = (int)(w[3]);
    int count;
    t_sample *sump;
    in += n;
    for (count = x->x_phase, sump = x->x_sumbuf;
        count < x->x_npoints; count += x->x_realperiod, sump++)
    {
        t_sample *hp = x->x_buf + count;
        t_sample *fp = in;
        t_sample sum = *sump;
        int i;

        for (i = 0; i < n; i++)
        {
            fp--;
            sum += *hp++ * (*fp * *fp);
        }
        *sump = sum;
    }
    sump[0] = 0;
    x->x_phase -= n;
    if (x->x_phase < 0)
    {
        x->x_result = x->x_sumbuf[0];
        for (count = x->x_realperiod, sump = x->x_sumbuf;
            count < x->x_npoints; count += x->x_realperiod, sump++)
                sump[0] = sump[1];
        sump[0] = 0;
        x->x_phase = x->x_realperiod - n;
        clock_delay(x->x_clock, 0L);
    }
    return (w+4);
}

static void env_tilde_dsp(t_sigenv *x, t_signal **sp)
{
    if (x->x_period % sp[0]->s_n) x->x_realperiod =
        x->x_period + sp[0]->s_n - (x->x_period % sp[0]->s_n);
    else x->x_realperiod = x->x_period;
    if (sp[0]->s_n > x->x_allocforvs)
    {
        void *xx = resizebytes(x->x_buf,
            (x->x_npoints + x->x_allocforvs) * sizeof(t_sample),
            (x->x_npoints + sp[0]->s_n) * sizeof(t_sample));
        if (!xx)
        {
            pd_error(0, "env~: out of memory");
            return;
        }
        x->x_buf = (t_sample *)xx;
        x->x_allocforvs = sp[0]->s_n;
    }
    dsp_add(env_tilde_perform, 3, x, sp[0]->s_vec, (t_int)sp[0]->s_n);
}

static void env_tilde_tick(t_sigenv *x) /* callback function for the clock */
{
    outlet_float(x->x_outlet, powtodb(x->x_result));
}

static void env_tilde_ff(t_sigenv *x)           /* cleanup on free */
{
    clock_free(x->x_clock);
    freebytes(x->x_buf, (x->x_npoints + x->x_allocforvs) * sizeof(*x->x_buf));
}


void env_tilde_setup(void)
{
    env_tilde_class = class_new(gensym("env~"), (t_newmethod)env_tilde_new,
        (t_method)env_tilde_ff, sizeof(t_sigenv), 0, A_DEFFLOAT, A_DEFFLOAT, 0);
    CLASS_MAINSIGNALIN(env_tilde_class, t_sigenv, x_f);
    class_addmethod(env_tilde_class, (t_method)env_tilde_dsp,
        gensym("dsp"), A_CANT, 0);
}

/* --------------------- threshold~ ----------------------------- */

static t_class *threshold_tilde_class;

typedef struct _threshold_tilde
{
    t_object x_obj;
    t_outlet *x_outlet1;        /* bang out for high thresh */
    t_outlet *x_outlet2;        /* bang out for low thresh */
    t_clock *x_clock;           /* wakeup for message output */
    t_float x_f;                  /* scalar inlet */
    int x_state;                /* 1 = high, 0 = low */
    t_float x_hithresh;           /* value of high threshold */
    t_float x_lothresh;           /* value of low threshold */
    t_float x_deadwait;           /* msec remaining in dead period */
    t_float x_msecpertick;        /* msec per DSP tick */
    t_float x_hideadtime;         /* hi dead time in msec */
    t_float x_lodeadtime;         /* lo dead time in msec */
} t_threshold_tilde;

static void threshold_tilde_tick(t_threshold_tilde *x);
static void threshold_tilde_set(t_threshold_tilde *x,
    t_floatarg hithresh, t_floatarg hideadtime,
    t_floatarg lothresh, t_floatarg lodeadtime);

static t_threshold_tilde *threshold_tilde_new(t_floatarg hithresh,
    t_floatarg hideadtime, t_floatarg lothresh, t_floatarg lodeadtime)
{
    t_threshold_tilde *x = (t_threshold_tilde *)
        pd_new(threshold_tilde_class);
    x->x_state = 0;             /* low state */
    x->x_deadwait = 0;          /* no dead time */
    x->x_clock = clock_new(x, (t_method)threshold_tilde_tick);
    x->x_outlet1 = outlet_new(&x->x_obj, &s_bang);
    x->x_outlet2 = outlet_new(&x->x_obj, &s_bang);
    inlet_new(&x->x_obj, &x->x_obj.ob_pd, &s_float, gensym("ft1"));
    x->x_msecpertick = 0.;
    x->x_f = 0;
    threshold_tilde_set(x, hithresh, hideadtime, lothresh, lodeadtime);
    return (x);
}

    /* "set" message to specify thresholds and dead times */
static void threshold_tilde_set(t_threshold_tilde *x,
    t_floatarg hithresh, t_floatarg hideadtime,
    t_floatarg lothresh, t_floatarg lodeadtime)
{
    if (lothresh > hithresh)
        lothresh = hithresh;
    x->x_hithresh = hithresh;
    x->x_hideadtime = hideadtime;
    x->x_lothresh = lothresh;
    x->x_lodeadtime = lodeadtime;
}

    /* number in inlet sets state -- note incompatible with JMAX which used
    "int" message for this, impossible here because of auto signal conversion */
static void threshold_tilde_ft1(t_threshold_tilde *x, t_floatarg f)
{
    x->x_state = (f != 0);
    x->x_deadwait = 0;
}

static void threshold_tilde_tick(t_threshold_tilde *x)
{
    if (x->x_state)
        outlet_bang(x->x_outlet1);
    else outlet_bang(x->x_outlet2);
}

static t_int *threshold_tilde_perform(t_int *w)
{
    t_sample *in1 = (t_sample *)(w[1]);
    t_threshold_tilde *x = (t_threshold_tilde *)(w[2]);
    int n = (int)w[3];
    if (x->x_deadwait > 0)
        x->x_deadwait -= x->x_msecpertick;
    else if (x->x_state)
    {
            /* we're high; look for low sample */
        for (; n--; in1++)
        {
            if (*in1 < x->x_lothresh)
            {
                clock_delay(x->x_clock, 0L);
                x->x_state = 0;
                x->x_deadwait = x->x_lodeadtime;
                goto done;
            }
        }
    }
    else
    {
            /* we're low; look for high sample */
        for (; n--; in1++)
        {
            if (*in1 >= x->x_hithresh)
            {
                clock_delay(x->x_clock, 0L);
                x->x_state = 1;
                x->x_deadwait = x->x_hideadtime;
                goto done;
            }
        }
    }
done:
    return (w+4);
}

void threshold_tilde_dsp(t_threshold_tilde *x, t_signal **sp)
{
    x->x_msecpertick = 1000. * sp[0]->s_n / sp[0]->s_sr;
    dsp_add(threshold_tilde_perform, 3, sp[0]->s_vec, x, (t_int)sp[0]->s_n);
}

static void threshold_tilde_ff(t_threshold_tilde *x)
{
    clock_free(x->x_clock);
}

static void threshold_tilde_setup(void)
{
    threshold_tilde_class = class_new(gensym("threshold~"),
        (t_newmethod)threshold_tilde_new, (t_method)threshold_tilde_ff,
        sizeof(t_threshold_tilde), 0,
            A_DEFFLOAT, A_DEFFLOAT, A_DEFFLOAT, A_DEFFLOAT, 0);
    CLASS_MAINSIGNALIN(threshold_tilde_class, t_threshold_tilde, x_f);
    class_addmethod(threshold_tilde_class, (t_method)threshold_tilde_set,
        gensym("set"), A_FLOAT, A_FLOAT, A_FLOAT, A_FLOAT, 0);
    class_addmethod(threshold_tilde_class, (t_method)threshold_tilde_ft1,
        gensym("ft1"), A_FLOAT, 0);
    class_addmethod(threshold_tilde_class, (t_method)threshold_tilde_dsp,
        gensym("dsp"), A_CANT, 0);
}

/* -------------------------- siginfo~ ------------------------------ */

static t_class *siginfo_tilde_class, *siginfo_proxy_class;

typedef struct _siginfo_proxy
{
    t_pd x_pd;
    struct _siginfo_tilde *x_parent;
} t_siginfo_proxy;

typedef struct _siginfo_tilde
{
    t_object x_obj;
    t_outlet **x_outlet;        /* outlets */
    t_float x_f;                /* scalar inlet */
    t_siginfo_proxy x_proxy;    /* proxy to receive "pd-dsp-stopped" events */
    t_canvas *x_canvas;         /* canvas we live in (for canvas-local info) */
    t_clock *x_clock;           /* clock for scheduling messages */

    t_symbol **x_vec;           /* object arguments (or NULL) */
    unsigned int x_argc;

    int x_globaldspstate;
    int x_blocksize;            /* t_signal.s_length */
    int x_channels;             /* t_signal.s_nchans */
    int x_overlap;              /* t_signal.s_overlap */
    t_float x_samplespersecond; /* t_signal.s_sr */
} t_siginfo_tilde;

static void siginfo_tilde_outmsg(t_siginfo_tilde*x, t_symbol *sel, t_float f)
{
    t_atom ap[1];
    SETFLOAT(ap, f);
    outlet_anything(x->x_outlet[0], sel, 1, ap);
}

int canvas_getswitchedon(t_canvas *x);

static void siginfo_tilde_bang(t_siginfo_tilde *x)
{
    t_symbol **vec = x->x_vec;

    t_symbol *s_dsp = gensym("dspstate");
    t_symbol *s_blocksize = gensym("blocksize");
    t_symbol *s_channels = gensym("channels");
    t_symbol *s_overlap = gensym("overlap");
    t_symbol *s_samplerate = gensym("samplerate");
    t_symbol *s_samplespersecond = gensym("samplespersecond");

    int state = x->x_globaldspstate && canvas_getswitchedon(x->x_canvas);
    int blocksize = x->x_blocksize;
    int channels = x->x_channels;
    int overlap = x->x_overlap;
    t_float samplerate = canvas_getsr(x->x_canvas);
    t_float samplespersecond = x->x_samplespersecond;

    unsigned int i;

    if (!vec)
    {
        siginfo_tilde_outmsg(x, s_dsp, state);
        siginfo_tilde_outmsg(x, s_blocksize, blocksize);
        siginfo_tilde_outmsg(x, s_channels, channels);
        siginfo_tilde_outmsg(x, s_overlap, overlap);
        siginfo_tilde_outmsg(x, s_samplerate, samplerate);
        siginfo_tilde_outmsg(x, s_samplespersecond, samplespersecond);
        return;
    }
    for (i = x->x_argc; i > 0; i--)
    {
        t_symbol *s = vec[i-1];
        t_float value = -1;
        if (s_dsp == s)
            value = (t_float)state;
        else if (s_blocksize == s)
            value = (t_float)blocksize;
        else if (s_channels == s)
            value = (t_float)channels;
        else if (s_overlap == s)
            value = (t_float)overlap;
        else if (s_samplerate == s)
            value = (t_float)samplerate;
        else if (s_samplespersecond == s)
            value = (t_float)samplespersecond;

        outlet_float(x->x_outlet[i-1], value);
    }
}

static void siginfo_tilde_dsp(t_siginfo_tilde *x, t_signal **sp)
{
    x->x_blocksize = sp[0]->s_length;
    x->x_samplespersecond = sp[0]->s_sr;
    x->x_channels = sp[0]->s_nchans;
    x->x_overlap = sp[0]->s_overlap;
    x->x_globaldspstate = 1;

    clock_delay(x->x_clock, 0);
}

static void siginfo_proxy_bang(t_siginfo_proxy *p)
{
    t_siginfo_tilde *x = p->x_parent;
        /* pd-dsp-stopped */
    x->x_globaldspstate = 0;
    t_symbol *s_dsp = gensym("dspstate");
    if (x->x_vec)
    {
        unsigned int i;
        for (i = 0; i < x->x_argc; i++)
        {
            if (x->x_vec[i] == s_dsp)
            {
                siginfo_tilde_bang(x);
                return;
            }
        }
    }
    else
        siginfo_tilde_outmsg(x, s_dsp,
            x->x_globaldspstate && canvas_getswitchedon(x->x_canvas));
}

static void siginfo_tick(t_siginfo_tilde *x)
{
    siginfo_tilde_bang(x);
}

static void siginfo_tilde_free(t_siginfo_tilde *x)
{
    int i, num = (x->x_argc>1)?x->x_argc:1;

    if (x->x_vec)
        freebytes(x->x_vec, sizeof(*x->x_vec) * (x->x_argc));
    for (i = 0; i < num; i++)
        outlet_free(x->x_outlet[i]);
    freebytes(x->x_outlet, sizeof(*x->x_outlet) * num);
    clock_free(x->x_clock);
    pd_unbind(&x->x_proxy.x_pd, gensym("pd-dsp-stopped"));
}

static const char *siginfo_warning = "siginfo~: arguments can only be 'dspstate', \
'blocksize', 'channels', 'overlap', 'samplerate', 'samplespersecond'";

static t_siginfo_tilde *siginfo_tilde_new(t_symbol *s, int argc, t_atom *argv)
{
    t_siginfo_tilde *x = (t_siginfo_tilde *)pd_new(siginfo_tilde_class);
    t_symbol **vec;
    int warned = 0;
    int i;

    x->x_proxy.x_pd = siginfo_proxy_class;
    x->x_proxy.x_parent = x;

    x->x_canvas = canvas_getcurrent();

    x->x_clock = clock_new(x, (t_method)siginfo_tick);

    if (argc>0)
    {
        x->x_argc = argc;
        x->x_vec = (t_symbol **)getbytes(sizeof(*x->x_vec)*argc);
        x->x_outlet = (t_outlet **)getbytes(sizeof(*x->x_outlet)*argc);
    }
    else
    {
        x->x_outlet = (t_outlet **)getbytes(sizeof(*x->x_outlet));
        x->x_outlet[0] = outlet_new(&x->x_obj, 0);
    }
    vec = x->x_vec;
    for (i = 0; i < argc; i++)
    {
        x->x_outlet[i] = outlet_new(&x->x_obj, 0);
        s = atom_getsymbol(argv+i);
        if ((gensym("dspstate") == s)
            || (gensym("blocksize") == s)
            || (gensym("channels") == s)
            || (gensym("overlap") == s)
            || (gensym("samplerate") == s)
            || (gensym("samplespersecond") == s)
            )
        {
                /* all good */
        }
        else if (gensym("help") == s)
            post("%s", siginfo_warning); /* I asked for help so it's not an error */
        else
        {
            if (!warned)
                pd_error(x, "%s", siginfo_warning);
            warned = 1;
        }
        *vec++=s;
    }

    x->x_blocksize = DEFDACBLKSIZE;
    x->x_channels = 1;
    x->x_overlap = 1;
    x->x_samplespersecond = sys_getsr();
    x->x_globaldspstate = 0;

    pd_bind(&x->x_proxy.x_pd, gensym("pd-dsp-stopped"));

    return (x);
}


static void siginfo_tilde_setup(void)
{
    siginfo_tilde_class = class_new(gensym("siginfo~"),
        (t_newmethod)siginfo_tilde_new, (t_method)siginfo_tilde_free,
        sizeof(t_siginfo_tilde), CLASS_MULTICHANNEL, A_GIMME, 0);
    CLASS_MAINSIGNALIN(siginfo_tilde_class, t_siginfo_tilde, x_f);
    class_addmethod(siginfo_tilde_class, (t_method)siginfo_tilde_dsp,
        gensym("dsp"), A_CANT, 0);
    class_addbang(siginfo_tilde_class, (t_method)siginfo_tilde_bang);

    siginfo_proxy_class = class_new(gensym("siginfo~ proxy"),
        0, 0, sizeof(t_siginfo_proxy), 0, 0, 0);
    class_addbang(siginfo_proxy_class, (t_method)siginfo_proxy_bang);
}
/* ------------------------ global setup routine ------------------------- */

void d_ctl_setup(void)
{
    sig_tilde_setup();
    line_tilde_setup();
    vline_tilde_setup();
    snapshot_tilde_setup();
    vsnapshot_tilde_setup();
    env_tilde_setup();
    threshold_tilde_setup();
    siginfo_tilde_setup();
}
