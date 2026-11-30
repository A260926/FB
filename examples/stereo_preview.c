/*
 * Joint stereo decoding preview (non-standard extension, lc3_stereo.h)
 *
 * Synthesizes a stereo signal locally, encodes both channels as
 * independent LC3 streams, drops some packets on each side, and decodes
 * the pair with the joint stereo decoder. Writes :
 *
 *   <outdir>/stereo.wav   Decoded stereo signal, 16 bits PCM
 *   <outdir>/frames.csv   Per-frame concealment bitmap and L/R energies
 *
 * The output directory is taken from argv[1].
 */

#include <lc3.h>
#include <lc3_stereo.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846

static void put_u16le(uint8_t *p, unsigned v)
{
    p[0] = v & 0xff;
    p[1] = (v >> 8) & 0xff;
}

static void put_u32le(uint8_t *p, uint32_t v)
{
    p[0] = v & 0xff;
    p[1] = (v >> 8) & 0xff;
    p[2] = (v >> 16) & 0xff;
    p[3] = (v >> 24) & 0xff;
}

static void write_wav_header(FILE *f, int sr_hz, int nchannels, int nsamples)
{
    uint8_t h[44];
    uint32_t data_size = (uint32_t)(nsamples * nchannels * 2);

    memcpy(h +  0, "RIFF", 4);
    put_u32le(h +  4, 36 + data_size);
    memcpy(h +  8, "WAVE", 4);
    memcpy(h + 12, "fmt ", 4);
    put_u32le(h + 16, 16);
    put_u16le(h + 20, 1);
    put_u16le(h + 22, (unsigned)nchannels);
    put_u32le(h + 24, (unsigned)sr_hz);
    put_u32le(h + 28, (unsigned)(sr_hz * nchannels * 2));
    put_u16le(h + 32, (unsigned)(nchannels * 2));
    put_u16le(h + 34, 16);
    memcpy(h + 36, "data", 4);
    put_u32le(h + 40, data_size);

    fwrite(h, 1, sizeof h, f);
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <output-directory>\n", argv[0]);
        return 2;
    }

    const int dt_us = 10000, sr_hz = 16000, sr_pcm_hz = 16000;
    const int nbytes = 80;
    const int nframes = 300; /* 3 s of signal */

    const int ns = lc3_frame_samples(dt_us, sr_pcm_hz);

    /* --- Setup encoders and the joint stereo decoder --- */

    lc3_encoder_t enc[2] = { NULL, NULL };
    void *emem[2] = { NULL, NULL };
    lc3_stereo_t st = NULL;
    FILE *wav = NULL, *csv = NULL;
    int status = 2;

    for (int ch = 0; ch < 2; ch++) {
        emem[ch] = malloc(lc3_encoder_size(dt_us, sr_pcm_hz));
        if (emem[ch])
            enc[ch] = lc3_setup_encoder(dt_us, sr_hz, sr_pcm_hz, emem[ch]);
        if (!enc[ch])
            goto end;
    }

    st = lc3_stereo_create(dt_us, sr_hz, sr_pcm_hz);
    if (!st)
        goto end;

    /* --- Open outputs --- */

    char wav_path[1024], csv_path[1024];

    snprintf(wav_path, sizeof wav_path, "%s/stereo.wav", argv[1]);
    snprintf(csv_path, sizeof csv_path, "%s/frames.csv", argv[1]);

    wav = fopen(wav_path, "wb");
    csv = fopen(csv_path, "w");
    if (!wav || !csv)
        goto end;

    write_wav_header(wav, sr_pcm_hz, 2, nframes * ns);
    fprintf(csv, "frame,concealed,left_concealed,right_concealed,"
        "energy_left,energy_right\n");

    /* --- Encode, drop packets, decode jointly --- */

    int16_t pcm[2][480], out[2 * 480];
    uint8_t pkt[2][400];
    double t = 0;
    int nlost = 0;

    for (int f = 0; f < nframes; f++) {
        for (int i = 0; i < ns; i++, t += 1.0 / sr_pcm_hz) {
            double l = 6000.0 * sin(2.0 * PI * 297.0 * t)
                     + 2500.0 * sin(2.0 * PI * 891.0 * t);
            double r = 0.8 * l + 1500.0 * sin(2.0 * PI * 1530.0 * t);

            pcm[0][i] = (int16_t)rint(l);
            pcm[1][i] = (int16_t)rint(r);
        }

        for (int ch = 0; ch < 2; ch++)
            if (lc3_encode(enc[ch], LC3_PCM_FORMAT_S16,
                    pcm[ch], 1, nbytes, pkt[ch]) != 0)
                goto end;

        /* Packet losses on each side, and one double loss */
        bool lost_l = (f % 9 == 4) || f == 150;
        bool lost_r = (f % 13 == 7) || f == 150;

        unsigned concealed = 0;

        if (lc3_stereo_decode(st,
                lost_l ? NULL : pkt[0], lost_l ? 0 : nbytes,
                lost_r ? NULL : pkt[1], lost_r ? 0 : nbytes,
                out, (size_t)ns, &concealed) != 0)
            goto end;

        if (fwrite(out, sizeof *out, (size_t)(2 * ns), wav) != (size_t)(2 * ns))
            goto end;

        double el = 0, er = 0;
        for (int i = 0; i < ns; i++) {
            el += (double)out[2 * i + 0] * out[2 * i + 0];
            er += (double)out[2 * i + 1] * out[2 * i + 1];
        }

        fprintf(csv, "%d,%u,%u,%u,%.1f,%.1f\n",
            f, concealed, concealed & 1, (concealed >> 1) & 1, el, er);

        nlost += (concealed & 1) + ((concealed >> 1) & 1);
    }

    printf("stereo_preview: frames=%d lost=%d wav=%s csv=%s\n",
        nframes, nlost, wav_path, csv_path);

    status = 0;

end:
    if (wav)
        fclose(wav);
    if (csv)
        fclose(csv);

    lc3_stereo_destroy(st);

    for (int ch = 0; ch < 2; ch++)
        free(emem[ch]);

    return status;
}
