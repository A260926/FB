/* task_verify/verify_probe.c -- headless libpd driver for the vline~
   overlap timing verification.

   Usage: verify_probe <patchdir> <patch.pd> <outprefix> [rebuildM,O,U,D]

   Drives a deterministic envelope script against the patch and dumps:
     <outprefix>_taps.csv  - every [tap~] block record + samples
     <outprefix>_dac.csv   - libpd process output channel 1 (chain A dac)
   The tap recorder is linked from tap_tilde.c into this binary.
*/
#include "z_libpd.h"
#include "tap_tilde.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *g_dacfp;
static FILE *g_evtfp;
static int g_tick;

static void evt(const char *what, float a, float b, float c)
{
    if (g_evtfp)
        fprintf(g_evtfp, "%d %s %.9g %.9g %.9g\n", g_tick, what, a, b, c);
}

static void print_hook(const char *s)
{
    fprintf(stderr, "[pd] %s\n", s ? s : "");
}

static void run_tick(float *out128)
{
    memset(out128, 0, 128 * sizeof(float));
    if (libpd_process_float(1, NULL, out128) != 0)
    {
        fprintf(stderr, "libpd_process_float failed at tick %d\n", g_tick);
        exit(2);
    }
    /* out layout with 2 out channels: out[2*j + ch] */
    if (g_dacfp)
    {
        fprintf(g_dacfp, "%d", g_tick);
        for (int j = 0; j < 64; j++)
            fprintf(g_dacfp, " %.9g", out128[2 * j + 0]);
        fputc('\n', g_dacfp);
    }
    g_tick++;
}

static void send_env(float value, float dur_ms, float delay_ms)
{
    evt("env", value, dur_ms, delay_ms);
    if (libpd_float("envdur", dur_ms) != 0) fprintf(stderr, "no envdur\n");
    if (libpd_float("envdel", delay_ms) != 0) fprintf(stderr, "no envdel\n");
    if (libpd_float("env", value) != 0) fprintf(stderr, "no env\n");
}

static void send_stop(void)
{
    evt("stop", 0, 0, 0);
    if (libpd_float("stopall", 1.0f) != 0) fprintf(stderr, "no stopall\n");
}

static void send_blockset(int M, int O, float ud, float offset)
{
    evt("blockset", (float)M, (float)O, ud);
    libpd_start_message(4);
    libpd_add_float((float)M);
    libpd_add_float((float)O);
    libpd_add_float(ud);
    libpd_add_float(offset);
    if (libpd_finish_list("blkctl") != 0)
        fprintf(stderr, "blkctl list failed\n");
}

static void dump_taps(const char *path)
{
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); exit(2); }
    fprintf(f, "# tap records: id serial phase n sr overlap host_ms "
               "map_dt_ms map_origin_ms map_valid\n");
    for (int i = 0; i < tap_log.nrec; i++)
    {
        t_taprec *r = &tap_log.rec[i];
        fprintf(f, "REC %d %d %d %d %.9g %d %.6f %.9g %.9g %d\n",
            r->id, r->serial, r->phase, r->n, (double)r->sr, r->overlap,
            r->host_ms, r->map_dt_ms, r->map_origin_ms, r->map_valid);
        if (r->data)
        {
            for (int j = 0; j < r->n; j++)
                fprintf(f, "%s%.9g", j ? " " : "", (double)r->data[j]);
            fputc('\n', f);
        }
    }
    fclose(f);
    fprintf(stderr, "tap records: %d -> %s\n", tap_log.nrec, path);
}

int main(int argc, char **argv)
{
    if (argc < 4)
    {
        fprintf(stderr, "usage: %s <patchdir> <patch.pd> <outprefix> "
                "[rebuildM,O,U,D]\n", argv[0]);
        return 2;
    }
    const char *patchdir = argv[1];
    const char *patchname = argv[2];
    const char *outprefix = argv[3];
    int rbM = 1024, rbO = 4; float rbUD = 1.0f, rbOff = 0.0f;
    if (argc >= 5)
    {
        if (sscanf(argv[4], "%d,%d,%f,%f", &rbM, &rbO, &rbUD, &rbOff) != 4)
        {
            fprintf(stderr, "bad rebuild spec '%s'\n", argv[4]);
            return 2;
        }
    }

    char dacpath[1024], tappath[1024], evtpath[1024];
    snprintf(dacpath, sizeof dacpath, "%s_dac.csv", outprefix);
    snprintf(tappath, sizeof tappath, "%s_taps.csv", outprefix);
    snprintf(evtpath, sizeof evtpath, "%s_events.csv", outprefix);
    g_dacfp = fopen(dacpath, "w");
    if (g_dacfp) fprintf(g_dacfp, "# tick + 64 ch1 dac samples\n");
    g_evtfp = fopen(evtpath, "w");
    if (g_evtfp) fprintf(g_evtfp, "# tick action a b c (tick = host 64-sample block)\n");

    libpd_init();
    tap_setup();
    libpd_set_printhook(print_hook);
    if (libpd_init_audio(0, 2, 48000) != 0)
    {
        fprintf(stderr, "libpd_init_audio failed\n");
        return 2;
    }
    void *patch = libpd_openfile(patchname, patchdir);
    if (!patch)
    {
        fprintf(stderr, "failed to open %s in %s\n", patchname, patchdir);
        return 2;
    }
    libpd_start_message(1);
    libpd_add_float(1.0f);
    if (libpd_finish_message("pd", "dsp") != 0)
    {
        fprintf(stderr, "dsp message failed\n");
        return 2;
    }

    float out[128];
    /* helper: process until global tick count `target`, firing actions by
       tick boundary in the script below. */
    #define TICK_UNTIL(TARGET) while (g_tick < (TARGET)) run_tick(out)

    tap_current_phase = 0;

    /* ---- phase 0 script (initial block config from the patch) ---- */
    TICK_UNTIL(2);                                  /* prime graph */

    /* boundary n=2: instant jump to 1, immediately followed by a 6 ms
       ramp 1 -> 0 (jump-then-slide at the same host moment). */
    send_env(1.0f, 0.0f, 0.0f);
    send_env(0.0f, 6.0f, 0.0f);

    TICK_UNTIL(34);                                 /* cover M=1024 windows */

    /* plain jump to 0.3 at a non-grid boundary (n=34 -> 45.33ms) */
    send_env(0.3f, 0.0f, 0.0f);
    TICK_UNTIL(44);

    /* delayed ramp 0.3 -> 0.8 over 10 ms after 2 ms delay */
    send_env(0.8f, 10.0f, 2.0f);
    TICK_UNTIL(70);

    /* stop freezes the running envelope in both chains */
    send_stop();
    TICK_UNTIL(76);

    /* negative delay: immediate jump to 0.5 */
    evt("negjump", 0.5f, 0.0f, -1.0f);
    libpd_float("envdur", 0.0f);
    libpd_float("envdel", -1.0f);
    libpd_float("env", 0.5f);
    TICK_UNTIL(88);

    /* long ramp (still unfinished at rebuild) + a future scheduled segment */
    send_env(1.0f, 200.0f, 0.0f);        /* starts at n=88 boundary */
    send_env(0.2f, 5.0f, 30.0f);        /* starts ~30ms later */
    TICK_UNTIL(100);

    /* ---- DSP graph adjustment: rebuild block~ parameters ---- */
    tap_current_phase = 1;
    fprintf(stderr, "rebuild block~ -> %d %d ud=%g off=%g at tick %d (host %.3f ms)\n",
        rbM, rbO, (double)rbUD, (double)rbOff, g_tick, g_tick * 1000.0 / 750.0);
    send_blockset(rbM, rbO, rbUD, rbOff);

    TICK_UNTIL(106);                     /* let new graph prime */

    /* post-rebuild jump+slide at the new boundary */
    send_env(0.9f, 0.0f, 0.0f);
    send_env(0.1f, 8.0f, 0.0f);
    TICK_UNTIL(150);

    /* another plain jump after rebuild */
    send_env(0.7f, 0.0f, 0.0f);
    TICK_UNTIL(240);                     /* let long ramp + future seg play */

    if (g_dacfp) { fclose(g_dacfp); g_dacfp = NULL; }
    if (g_evtfp) { fclose(g_evtfp); g_evtfp = NULL; }
    dump_taps(tappath);
    libpd_closefile(patch);
    return 0;
}
