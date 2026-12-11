char __docstr__[] =
"Burst-mode fading emulation example."
" Runs many short independent bursts through the log-normal shadowing"
" impairment of the channel object and through the time-varying"
" multi-path channel, then reports the ensemble statistics observed at the"
" start of each burst and later in the burst next to the configured values,"
" along with the average processing time per sample.";

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <complex.h>
#include <time.h>

#include "liquid.h"
#include "liquid.argparse.h"

static double cpu_seconds(void) { return (double)clock() / CLOCKS_PER_SEC; }

int main(int argc, char* argv[])
{
    liquid_argparse_init(__docstr__);
    liquid_argparse_add(float,    sigma,      4.0f, 's', "shadowing standard deviation [dB]", NULL);
    liquid_argparse_add(float,    fd,        0.02f, 'f', "shadowing Doppler frequency", NULL);
    liquid_argparse_add(float,    tvstd,      0.2f, 'S', "multi-path standard deviation", NULL);
    liquid_argparse_add(float,    tau,       0.02f, 't', "multi-path coherence time", NULL);
    liquid_argparse_add(unsigned, h_len,         5, 'm', "multi-path channel length", NULL);
    liquid_argparse_add(unsigned, num_bursts, 2000, 'b', "number of bursts", NULL);
    liquid_argparse_add(unsigned, burst_len,   600, 'n', "samples per burst", NULL);
    liquid_argparse_add(unsigned, seed,          1, 'r', "random seed", NULL);
    liquid_argparse_parse(argc,argv);

    if (h_len < 2 || burst_len < 4*h_len || num_bursts == 0)
        return liquid_error(LIQUID_EICONFIG,"invalid burst configuration");
    srand(seed);

    // shadowing: dB level of the impairment applied to a constant input
    unsigned int head = 16;
    double s_head[2] = {0,0}, s_tail[2] = {0,0};
    unsigned long n_head = 0, n_tail = 0;
    unsigned int b, i;
    double t0 = cpu_seconds();
    for (b=0; b<num_bursts; b++) {
        channel_cccf q = channel_cccf_create();
        channel_cccf_add_shadowing(q, sigma, fd);
        for (i=0; i<burst_len; i++) {
            float complex y;
            channel_cccf_execute(q, 1.0f, &y);
            double g = 20*log10(cabsf(y) + 1e-30);
            if (i < head)               { s_head[0] += g; s_head[1] += g*g; n_head++; }
            if (i >= burst_len - head)  { s_tail[0] += g; s_tail[1] += g*g; n_tail++; }
        }
        channel_cccf_destroy(q);
    }
    double t1 = cpu_seconds();
    double mh = s_head[0]/n_head, mt = s_tail[0]/n_tail;
    printf("shadowing   sigma=%5.2f dB fd=%g\n", sigma, fd);
    printf("  burst start : mean %7.3f dB  std %7.3f dB\n", mh, sqrt(s_head[1]/n_head - mh*mh));
    printf("  burst end   : mean %7.3f dB  std %7.3f dB\n", mt, sqrt(s_tail[1]/n_tail - mt*mt));
    printf("  %.1f ns/sample\n", (t1-t0)/((double)num_bursts*burst_len)*1e9);

    // time-varying multi-path: probe the paths with an impulse every h_len samples
    double p_head = 0, p_tail = 0;
    n_head = n_tail = 0;
    t0 = cpu_seconds();
    for (b=0; b<num_bursts; b++) {
        tvmpch_cccf q = tvmpch_cccf_create(h_len, tvstd, tau);
        for (i=0; i<burst_len; i++) {
            float complex x = (i % h_len) == 0 ? 1.0f : 0.0f;
            float complex y;
            tvmpch_cccf_execute_one(q, x, &y);
            if ((i % h_len) == 0)
                continue;   // direct path
            double p = crealf(y*conjf(y));
            if (i < 4*h_len)               { p_head += p; n_head++; }
            if (i >= burst_len - 4*h_len)  { p_tail += p; n_tail++; }
        }
        tvmpch_cccf_destroy(q);
    }
    t1 = cpu_seconds();
    printf("multi-path  std=%g (rms of scattered paths) tau=%g len=%u\n", tvstd, tau, h_len);
    printf("  burst start : rms %8.4f\n", sqrt(p_head/n_head));
    printf("  burst end   : rms %8.4f\n", sqrt(p_tail/n_tail));
    printf("  %.1f ns/sample\n", (t1-t0)/((double)num_bursts*burst_len)*1e9);
    return 0;
}
