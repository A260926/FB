/*
Small CPU training benchmark for train_gpt2.c that needs no downloads.

It writes a randomly initialised GPT-2 style checkpoint of the requested shape,
then runs a few full training steps (forward, zero_grad, backward, AdamW
update) on random tokens and prints the loss, wall time and CPU time of each
step.

Compile (from the repo root):
    make bench_train
Run:
    ./bench_train                    # default shape
    ./bench_train -T 256 -B 4 -n 5   # options: -L -C -H -V -B -T -n -s
*/
#define TESTING
#include "train_gpt2.c"
#include <sys/resource.h>

static double cpu_now(void) {
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec * 1e-6 + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec * 1e-6;
}
static double wall_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

int main(int argc, char** argv) {
    int L = 2, C = 256, NH = 4, V = 2048, B = 4, T = 128, steps = 4, maxT = 1024;
    unsigned long long seed = 42;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (argv[i][0] != '-') { fprintf(stderr, "bad option %s\n", argv[i]); return 1; }
        switch (argv[i][1]) {
            case 'L': L = atoi(argv[i+1]); break;
            case 'C': C = atoi(argv[i+1]); break;
            case 'H': NH = atoi(argv[i+1]); break;
            case 'V': V = atoi(argv[i+1]); break;
            case 'B': B = atoi(argv[i+1]); break;
            case 'T': T = atoi(argv[i+1]); break;
            case 'n': steps = atoi(argv[i+1]); break;
            case 's': seed = strtoull(argv[i+1], NULL, 10); break;
            default: fprintf(stderr, "unknown option %s\n", argv[i]); return 1;
        }
    }
    if (T > maxT || C % NH != 0) { fprintf(stderr, "need T <= %d and C %% H == 0\n", maxT); return 1; }
    int Vp = (V + 127) / 128 * 128;

    // write a random checkpoint in the same format train_gpt2.py produces
    char ckpt[] = "bench_ckpt_XXXXXX";
    int fd = mkstemp(ckpt);
    if (fd < 0) { perror("mkstemp"); return 1; }
    FILE* f = fdopen(fd, "wb");
    int header[256] = {0};
    header[0] = 20240326; header[1] = 3; header[2] = maxT; header[3] = V;
    header[4] = L; header[5] = NH; header[6] = C; header[7] = Vp;
    fwrite(header, sizeof(int), 256, f);
    size_t sizes[NUM_PARAMETER_TENSORS];
    GPT2Config cfg = { .max_seq_len = maxT, .vocab_size = V, .padded_vocab_size = Vp,
                       .num_layers = L, .num_heads = NH, .channels = C };
    fill_in_parameter_sizes(sizes, cfg);
    mt19937_state rng;
    manual_seed(&rng, (unsigned int)seed);
    for (int t = 0; t < NUM_PARAMETER_TENSORS; t++) {
        // layernorm weights (2, 8, 14) start at 1, everything else small random
        int is_lnw = (t == 2 || t == 8 || t == 14);
        for (size_t i = 0; i < sizes[t]; i++) {
            float x = is_lnw ? 1.0f : 0.02f * (2.0f * randfloat32(&rng) - 1.0f);
            fwrite(&x, sizeof(float), 1, f);
        }
    }
    fclose(f);

    GPT2 model;
    gpt2_build_from_checkpoint(&model, ckpt);
    remove(ckpt);
    printf("B=%d T=%d steps=%d\n", B, T, steps);

    int* tokens = (int*)mallocCheck(((size_t)B * T + 1) * sizeof(int));
    for (int step = 0; step < steps; step++) {
        for (size_t i = 0; i < (size_t)B * T + 1; i++) tokens[i] = randint32(&rng) % V;
        double w0 = wall_now(), c0 = cpu_now();
        gpt2_forward(&model, tokens, tokens + 1, B, T);
        gpt2_zero_grad(&model);
        gpt2_backward(&model);
        gpt2_update(&model, 3e-4f, 0.9f, 0.999f, 1e-8f, 0.0f, step + 1);
        double w1 = wall_now(), c1 = cpu_now();
        printf("step %d: loss %f  wall %.1f ms  cpu %.1f ms\n", step, model.mean_loss, (w1 - w0) * 1e3, (c1 - c0) * 1e3);
    }
    free(tokens);
    gpt2_free(&model);
    return 0;
}
