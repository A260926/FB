#include "track.h"
#include <stdio.h>
#include <math.h>
#include <time.h>

static int value_bad(float got, float want)
{
    return !isfinite(got) || fabsf(got - want) > 0.00001f;
}

static int editable_timeline(void)
{
    const long keys[] = {-10000000123L, -5705032827L, -6710L, 4994967296L, 9100000016L};
    const int edit_order[] = {2, 3, 1, 4, 0};
    struct anm_track track;
    int errors = 0;
    anm_init_track(&track);
    for (int i = 0; i < 5; i++)
        anm_set_value(&track, keys[edit_order[i]], edit_order[i] * 0.75f);
    for (int i = 4; i >= 0; i--)
        anm_set_value(&track, keys[i], -2.0f + i * 0.75f);
    if (track.count != 5) errors++;
    int data_ok = (track.count == 5);
    for (int i = 0; data_ok && i < 5; i++) {
        struct anm_keyframe *entry = anm_get_keyframe(&track, i);
        if (!entry || entry->time != keys[i] || value_bad(entry->val, -2.0f + i * 0.75f)) {
            data_ok = 0;
            errors++;
        }
    }
    if (data_ok) {
        anm_set_track_interpolator(&track, ANM_INTERP_LINEAR);
        for (int i = 0; i < 4; i++) {
            long t = keys[i] + (keys[i+1]-keys[i])/2;
            if (anm_get_key_interval(&track, t) != i) errors++;
            if (value_bad(anm_get_value(&track, t), -1.625f + i * 0.75f)) errors++;
        }
    }
    anm_destroy_track(&track);
    return errors;
}

static int boundaries(void)
{
    struct anm_track track;
    const long lo = -1090109L, mid = 1153L, hi = 1340281L;
    int errors = 0;
    anm_init_track(&track);
    anm_set_value(&track, lo, 2.0f);
    anm_set_value(&track, mid, -3.0f);
    anm_set_value(&track, hi, 5.0f);
    anm_set_track_interpolator(&track, ANM_INTERP_STEP);
    if (anm_get_key_interval(&track, hi) != 2) errors++;
    if (value_bad(anm_get_value(&track, hi), 5.0f)) errors++;
    if (value_bad(anm_get_value(&track, hi + 20), 5.0f)) errors++;
    if (value_bad(anm_get_value(&track, mid - 1), 2.0f)) errors++;
    if (value_bad(anm_get_value(&track, mid), -3.0f)) errors++;
    anm_set_track_extrapolator(&track, ANM_EXTRAP_REPEAT);
    if (value_bad(anm_get_value(&track, hi), 2.0f)) errors++;
    if (value_bad(anm_get_value(&track, lo - 1), -3.0f)) errors++;
    anm_set_track_extrapolator(&track, ANM_EXTRAP_PINGPONG);
    if (value_bad(anm_get_value(&track, hi), 5.0f)) errors++;
    if (value_bad(anm_get_value(&track, hi + 1), -3.0f)) errors++;
    anm_destroy_track(&track);
    return errors;
}

static double bench(int keys, int scattered, int stride)
{
    volatile float sum = 0.0f;
    clock_t start = clock();
    for (int lane = 0; lane < 2; lane++) {
        struct anm_track track;
        anm_init_track(&track);
        for (int i = 0; i < keys; i++) {
            int key = scattered ? (i * stride) % keys : i;
            anm_set_value(&track, key * 29L + 19L, (float)(key % 491 - 242) * .25f);
        }
        for (int j = 0; j < 96; j++) sum += anm_get_value(&track, (j * 1477 % keys) * 29L + 19L);
        anm_destroy_track(&track);
    }
    return (double)(clock() - start) / CLOCKS_PER_SEC;
}

int main(int argc, char **argv)
{
    int a, b, stride;
    if (argc != 2) return 2;
    FILE *input = fopen(argv[1], "r");
    if (!input) return 3;
    printf("editing discrepancies %d; endpoint discrepancies %d\n", editable_timeline(), boundaries());
    while (fscanf(input, "%d %d %d", &a, &b, &stride) == 3)
        printf("insertion CPU seconds %.9g %.9g\n", bench(a, 0, stride), bench(b, 1, stride));
    fclose(input);
    return 0;
}
