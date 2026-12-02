/*
 * vline~ / block~ host-time alignment harness (headless libpd).
 *
 * Registers a test-only [vprobe~ <tag>] tilde object that snapshots its
 * input signal on every perform routine call -- once per block~ window
 * execution, including repeated overlap windows -- together with the host
 * logical time mapped to local sample 0 and the physical milliseconds per
 * local sample.  Captures and the exact message schedule are dumped as
 * text for offline analysis.
 */
#include "z_libpd.h"
#include "m_imp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ---------------------------- vprobe~ ------------------------------ */
static t_class *vprobe_class;

typedef struct _vprobe
{
    t_object x_obj;
    t_float x_f;
    t_symbol *x_tag;
} t_vprobe;

typedef struct _cap
{
    char tag[32];
    unsigned int gen;
    int iswin;
    double hostbegin;
    double mpers;
    int n;
    float *v;
} t_cap;

#define MAXCAP 8192
static t_cap s_caps[MAXCAP];
static int s_ncap;
static FILE *s_out;
static int s_nticks;
static int s_sr;

static t_int *vprobe_perform(t_int *w)
{
    t_vprobe *x = (t_vprobe *)(w[1]);
    t_sample *in = (t_sample *)(w[2]);
    int n = (int)(w[3]);
    const t_vlinewindow *win = dsp_vline_window();
    if (s_ncap < MAXCAP)
    {
        t_cap *c = &s_caps[s_ncap++];
        int i;
        strncpy(c->tag, x->x_tag->s_name, sizeof(c->tag) - 1);
        c->tag[sizeof(c->tag) - 1] = 0;
        c->gen = dsp_vline_gen();
        c->iswin = (win != 0);
        c->hostbegin = win ? win->w_hostbegin : dsp_vline_toplevel_begin();
        c->mpers = win ? win->w_msecpersamp : 1000.0 / sys_getsr();
        c->n = n;
        c->v = (float *)malloc((size_t)n * sizeof(float));
        for (i = 0; i < n; i++)
            c->v[i] = (float)in[i];
    }
    return (w + 4);
}

static void vprobe_dsp(t_vprobe *x, t_signal **sp)
{
    dsp_add(vprobe_perform, 3, x, sp[0]->s_vec, (t_int)sp[0]->s_n);
}

static void *vprobe_new(t_symbol *tag)
{
    t_vprobe *x = (t_vprobe *)pd_new(vprobe_class);
    x->x_f = 0;
    x->x_tag = tag;
    return (x);
}

static void vprobe_setup(void)
{
    vprobe_class = class_new(gensym("vprobe~"), (t_newmethod)vprobe_new, 0,
        sizeof(t_vprobe), CLASS_DEFAULT, A_SYMBOL, 0);
    CLASS_MAINSIGNALIN(vprobe_class, t_vprobe, x_f);
    class_addmethod(vprobe_class, (t_method)vprobe_dsp,
        gensym("dsp"), A_CANT, 0);
}

/* ------------------------------ helpers ---------------------------- */
static void run(int ticks)
{
    static float out[64];
    int i;
    for (i = 0; i < ticks; i++)
    {
        if (libpd_process_float(1, NULL, out) != 0)
            exit(2);
        s_nticks++;
    }
}

    /* log and send [value, duration(, delay)] to the "env" receiver.
    The message is admitted at the current host tick boundary. */
static void env(float value, float dur, float delay, int hasdelay)
{
    fprintf(s_out, "MSG tick=%d value=%.9g dur=%.9g", s_nticks, value, dur);
    if (hasdelay)
        fprintf(s_out, " delay=%.9g", delay);
    fputc('\n', s_out);
    libpd_start_message(3);
    libpd_add_float(value);
    libpd_add_float(dur);
    if (hasdelay)
        libpd_add_float(delay);
    if (libpd_finish_list("env") != 0)
    {
        fprintf(stderr, "harness: no receiver env\n");
        exit(2);
    }
}

static void envstop(void)
{
    fprintf(s_out, "MSG tick=%d stop=1\n", s_nticks);
    libpd_start_message(0);
    if (libpd_finish_message("envstop", "stop") != 0)
        fprintf(stderr, "harness: (envstop absent)\n");
}

static void envneg(float value)
{
    fprintf(s_out, "MSG tick=%d value=%.9g negdelay=1\n", s_nticks, value);
    libpd_start_message(3);
    libpd_add_float(value);
    libpd_add_float(0.0f);
    libpd_add_float(-1.0f);
    if (libpd_finish_list("env") != 0)
        exit(2);
}

    /* change block~ geometry at run time, forcing a DSP graph rebuild */
static void blockset(int vecsize, int overlap, float upsample)
{
    fprintf(s_out, "MSG tick=%d blockset vec=%d ov=%d up=%g\n",
        s_nticks, vecsize, overlap, upsample);
    libpd_start_message(4);
    libpd_add_float(vecsize);
    libpd_add_float(overlap);
    libpd_add_float(upsample);
    libpd_add_float(0);
    if (libpd_finish_message("blkctl", "set") != 0)
        fprintf(stderr, "harness: (blkctl absent)\n");
}

static void scenario(void)
{
    const double sampms = 1000.0 / s_sr;   /* host sample period in ms */

    libpd_start_message(1);
    libpd_add_float(1);
    libpd_finish_message("pd", "dsp");

    run(4);                          /* warmup, held at zero */

        /* jump to 0.8 then a 4 ms slide to 0.2 (jump-then-slide) */
    env(0.8f, 0.0f, 0.0f, 0);
    env(0.2f, 4.0f, 0.0f, 0);
    run(8);

        /* transitions placed one host sample before and after a tick edge */
    env(0.6f, 0.0f, (float)(sampms * 0.25), 1);   /* before the edge */
    env(0.3f, 2.0f, (float)(sampms * 1.25), 1);   /* after the edge */
    run(8);

        /* long ramp, still alive across the graph rebuild below */
    env(0.9f, 20.0f, 0.0f, 0);
    run(4);

    envstop();                       /* freeze the running ramp */
    run(3);

    envneg(0.42f);                   /* immediate jump, negative delay */
    run(3);

        /* future segment 10 ms ahead, must survive the rebuild */
    env(0.75f, 2.0f, 10.0f, 1);
    run(2);

    blockset(64, 1, 1.0f);           /* rebuild: 4x overlap -> plain */
    run(5);

    blockset(64, 4, 1.0f);           /* rebuild: back to 4x overlap */
    run(5);

        /* jump-then-slide after all reconfiguration */
    env(0.1f, 0.0f, 0.0f, 0);
    env(0.95f, 3.0f, 0.0f, 0);
    run(10);
}

static void dump(void)
{
    int i, j;
    for (i = 0; i < s_ncap; i++)
    {
        t_cap *c = &s_caps[i];
        fprintf(s_out, "CAP %s gen=%u win=%d begin=%.9f mpers=%.9f n=%d\n",
            c->tag, c->gen, c->iswin, c->hostbegin, c->mpers, c->n);
        fprintf(s_out, "S");
        for (j = 0; j < c->n; j++)
            fprintf(s_out, " %.9g", c->v[j]);
        fputc('\n', s_out);
        free(c->v);
    }
    s_ncap = 0;
}

int main(int argc, char **argv)
{
    const char *patchdir, *patchname, *outpath;
    void *patch;
    if (argc != 4)
    {
        fprintf(stderr, "usage: %s <patchdir> <patch.pd> <out.txt>\n", argv[0]);
        return 1;
    }
    patchdir = argv[1];
    patchname = argv[2];
    outpath = argv[3];

    s_sr = 48000;
    libpd_init();
    vprobe_setup();
    if (libpd_init_audio(0, 1, s_sr) != 0)
        return 1;
    patch = libpd_openfile(patchname, patchdir);
    if (!patch)
    {
        fprintf(stderr, "harness: cannot open %s/%s\n", patchdir, patchname);
        return 1;
    }
    s_out = fopen(outpath, "w");
    if (!s_out)
    {
        perror("fopen");
        return 1;
    }
    fprintf(s_out, "SR %d\n", s_sr);
    scenario();
    dump();
    fclose(s_out);
    libpd_closefile(patch);
    printf("harness: %d ticks, output -> %s\n", s_nticks, outpath);
    return 0;
}
