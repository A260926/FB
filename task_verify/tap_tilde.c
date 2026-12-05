/* task_verify/tap_tilde.c -- test-only [tap~] DSP probe for the vline~
   overlap-timing verification.  Not part of Pd proper; linked into the
   headless verification probe alongside libpd.a.

   Every DSP execution of a [tap~ <id>] records a copy of its input vector
   together with the signal context's timing fields and the host logical
   clock.  The probe drains the global tap_log after the run and writes CSV.
*/
#include "m_pd.h"
#include "tap_tilde.h"
#include <stdlib.h>
#include <string.h>

t_taplog tap_log;
int tap_current_phase = 0;
static double tap_ref_time = 0.0;

void tap_reset(void)
{
    int i;
    for (i = 0; i < tap_log.nrec; i++)
        free(tap_log.rec[i].data);
    free(tap_log.rec);
    tap_log.rec = 0;
    tap_log.nrec = tap_log.cap = 0;
}

static void tap_record(int id, int serial, t_signal *sp, t_sample *vec, int n)
{
    t_taprec *r;
    if (tap_log.nrec == tap_log.cap)
    {
        int newcap = tap_log.cap ? tap_log.cap * 2 : 4096;
        t_taprec *nr = (t_taprec *)realloc(tap_log.rec,
            newcap * sizeof(*nr));
        if (!nr) return;
        tap_log.rec = nr;
        tap_log.cap = newcap;
    }
    r = &tap_log.rec[tap_log.nrec++];
    memset(r, 0, sizeof(*r));
    r->id = id;
    r->serial = serial;
    r->phase = tap_current_phase;
    r->n = n;
    r->sr = sp ? sp->s_sr : 0;
    r->overlap = sp ? sp->s_overlap : 1;
    r->host_timeunits = clock_getlogicaltime();
    r->host_ms = clock_gettimesince(tap_ref_time);
    r->map_dt_ms = 0.0;
    r->map_origin_ms = 0.0;
    r->map_valid = 0;
    if (sp && sp->s_timemap && sp->s_timemap->tm_active)
    {
        t_dsp_timemap *tm = sp->s_timemap;
        r->map_dt_ms = tm->tm_dt_ms;
        /* tm_origin_offset is relative to the host "now" of this tick;
           the tap's host_ms is that same now in the tap reference frame,
           so this yields the absolute host-ms coordinate of sample 0. */
        r->map_origin_ms = r->host_ms + tm->tm_origin_offset;
        r->map_valid = 1;
    }
    r->data = (t_sample *)malloc((size_t)n * sizeof(t_sample));
    if (r->data)
        memcpy(r->data, vec, (size_t)n * sizeof(t_sample));
}

static t_class *tap_class;

typedef struct _tap
{
    t_object x_obj;
    t_float x_f;
    int x_id;
    int x_serial;
} t_tap;

static t_int *tap_perform(t_int *w)
{
    t_tap *x = (t_tap *)(w[1]);
    t_sample *in = (t_sample *)(w[2]);
    int n = (int)(w[3]);
    /* We need the t_signal* to read mapping metadata; the dsp routine
       stashes it in a thread-local-ish global per tap via w?  Simpler:
       tap_dsp passes the signal pointer as an extra word. */
    t_signal *sig = (t_signal *)(w[4]);
    tap_record(x->x_id, x->x_serial++, sig, in, n);
    return (w + 5);
}

static void tap_dsp(t_tap *x, t_signal **sp)
{
    dsp_add(tap_perform, 4, x, sp[0]->s_vec, (t_int)sp[0]->s_n, sp[0]);
}

static void *tap_new(t_symbol *s, int argc, t_atom *argv)
{
    t_tap *x = (t_tap *)pd_new(tap_class);
    x->x_id = (argc > 0 && argv[0].a_type == A_FLOAT) ? (int)argv[0].a_w.w_float : 0;
    x->x_serial = 0;
    x->x_f = 0;
    outlet_new(&x->x_obj, &s_signal);
    return x;
}

void tap_setup(void)
{
    tap_ref_time = clock_getlogicaltime();
    tap_class = class_new(gensym("tap~"), (t_newmethod)tap_new, 0,
        sizeof(t_tap), CLASS_MULTICHANNEL, A_GIMME, 0);
    CLASS_MAINSIGNALIN(tap_class, t_tap, x_f);
    class_addmethod(tap_class, (t_method)tap_dsp, gensym("dsp"), A_CANT, 0);
}
