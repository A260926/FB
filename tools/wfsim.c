/*
 * Forward-time haploid Wright-Fisher simulation on a discrete genome with
 * finite-sites nucleotide mutations, written out as a tree sequence.
 *
 * usage: wfsim N T L mu seed output.trees
 *
 *   N     population size (all N individuals of the final generation are samples)
 *   T     number of generations
 *   L     number of sites (sequence length, integer coordinates)
 *   mu    mutation rate per site per generation
 *   seed  random seed
 *
 * Mutations are placed on branches with Poisson numbers proportional to
 * branch length * span, at integer positions. Each mutation changes the
 * inherited nucleotide to one of the other three, so with a high mutation
 * rate the same site can be hit several times on one lineage.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <err.h>

#include <tskit.h>

#define check_tsk_error(val)                                                            \
    if ((val) < 0) {                                                                    \
        errx(EXIT_FAILURE, "line %d: %s", __LINE__, tsk_strerror(val));                 \
    }

static uint64_t rng_state;

static uint64_t
rng_next(void)
{
    uint64_t z = (rng_state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static double
rng_uniform(void)
{
    return (double) (rng_next() >> 11) * (1.0 / 9007199254740992.0);
}

static size_t
rng_int(size_t n)
{
    return (size_t) (rng_uniform() * (double) n);
}

typedef struct {
    double position;
    double time;
    tsk_id_t node;
} raw_mutation_t;

static int
cmp_raw_mutation(const void *a, const void *b)
{
    const raw_mutation_t *ma = a, *mb = b;
    if (ma->position != mb->position) {
        return ma->position < mb->position ? -1 : 1;
    }
    if (ma->time != mb->time) {
        return ma->time > mb->time ? -1 : 1;
    }
    return (ma->node > mb->node) - (ma->node < mb->node);
}

static void
simulate(tsk_table_collection_t *tables, int N, int T, int L)
{
    tsk_id_t *buffer, *parents, *children, child, lp, rp;
    double bp;
    int ret, j, t, b;
    const int simplify_interval = 100;

    buffer = malloc(2 * (size_t) N * sizeof(tsk_id_t));
    if (buffer == NULL) {
        errx(EXIT_FAILURE, "Out of memory");
    }
    tables->sequence_length = L;
    parents = buffer;
    for (j = 0; j < N; j++) {
        parents[j]
            = tsk_node_table_add_row(&tables->nodes, 0, T, TSK_NULL, TSK_NULL, NULL, 0);
        check_tsk_error(parents[j]);
    }
    b = 0;
    for (t = T - 1; t >= 0; t--) {
        parents = buffer + (b * N);
        b = (b + 1) % 2;
        children = buffer + (b * N);
        for (j = 0; j < N; j++) {
            child = tsk_node_table_add_row(
                &tables->nodes, 0, t, TSK_NULL, TSK_NULL, NULL, 0);
            check_tsk_error(child);
            lp = parents[rng_int((size_t) N)];
            rp = parents[rng_int((size_t) N)];
            bp = 1 + (double) rng_int((size_t) (L - 1));
            ret = tsk_edge_table_add_row(&tables->edges, 0, bp, lp, child, NULL, 0);
            check_tsk_error(ret);
            ret = tsk_edge_table_add_row(&tables->edges, bp, L, rp, child, NULL, 0);
            check_tsk_error(ret);
            children[j] = child;
        }
        if (t % simplify_interval == 0) {
            ret = tsk_table_collection_sort(tables, NULL, 0);
            check_tsk_error(ret);
            ret = tsk_table_collection_simplify(tables, children, (tsk_size_t) N, 0, NULL);
            check_tsk_error(ret);
            for (j = 0; j < N; j++) {
                children[j] = j;
            }
        }
    }
    free(buffer);
}

static void
add_mutations(tsk_table_collection_t *tables, double mu)
{
    const tsk_edge_table_t *edges = &tables->edges;
    const double *time = tables->nodes.time;
    raw_mutation_t *raw = NULL;
    size_t num_raw = 0, max_raw = 0, j, k;
    double rate, x, span, bl;
    tsk_id_t site_id, ret;
    tsk_size_t e;
    char *state;
    const char nucleotides[] = "ACGT";
    char derived[2] = { 0, 0 };
    const tsk_mutation_table_t *muts;

    for (e = 0; e < edges->num_rows; e++) {
        span = edges->right[e] - edges->left[e];
        bl = time[edges->parent[e]] - time[edges->child[e]];
        rate = mu * bl * span;
        x = -log(1.0 - rng_uniform());
        while (x < rate) {
            if (num_raw == max_raw) {
                max_raw = max_raw == 0 ? 1024 : 2 * max_raw;
                raw = realloc(raw, max_raw * sizeof(*raw));
                if (raw == NULL) {
                    errx(EXIT_FAILURE, "Out of memory");
                }
            }
            raw[num_raw].position
                = edges->left[e] + (double) rng_int((size_t) span);
            raw[num_raw].time = time[edges->child[e]] + bl * (0.001 + 0.998 * rng_uniform());
            raw[num_raw].node = edges->child[e];
            num_raw++;
            x += -log(1.0 - rng_uniform());
        }
    }
    qsort(raw, num_raw, sizeof(*raw), cmp_raw_mutation);
    site_id = -1;
    for (j = 0; j < num_raw; j++) {
        if (j == 0 || raw[j].position != raw[j - 1].position) {
            site_id = tsk_site_table_add_row(
                &tables->sites, raw[j].position, "A", 1, NULL, 0);
            check_tsk_error(site_id);
        }
        ret = tsk_mutation_table_add_row(&tables->mutations, site_id, raw[j].node,
            TSK_NULL, raw[j].time, "A", 1, NULL, 0);
        check_tsk_error(ret);
    }
    free(raw);

    ret = tsk_table_collection_sort(tables, NULL, 0);
    check_tsk_error(ret);
    ret = tsk_table_collection_build_index(tables, 0);
    check_tsk_error(ret);
    ret = tsk_table_collection_compute_mutation_parents(tables, 0);
    check_tsk_error(ret);

    /* Assign nucleotides: parents come before children within a site, so the
     * inherited state is always known when we reach a mutation. */
    muts = &tables->mutations;
    state = tables->mutations.derived_state;
    for (j = 0; j < muts->num_rows; j++) {
        char inherited = 'A';
        if (muts->parent[j] != TSK_NULL) {
            inherited = state[muts->derived_state_offset[muts->parent[j]]];
        }
        do {
            derived[0] = nucleotides[rng_int(4)];
        } while (derived[0] == inherited);
        k = muts->derived_state_offset[j];
        state[k] = derived[0];
    }
}

int
main(int argc, char **argv)
{
    int ret;
    tsk_table_collection_t tables;

    if (argc != 7) {
        errx(EXIT_FAILURE, "usage: wfsim N T L mu seed output.trees");
    }
    rng_state = (uint64_t) strtoull(argv[5], NULL, 10);
    ret = tsk_table_collection_init(&tables, 0);
    check_tsk_error(ret);
    simulate(&tables, atoi(argv[1]), atoi(argv[2]), atoi(argv[3]));
    add_mutations(&tables, atof(argv[4]));
    ret = tsk_table_collection_dump(&tables, argv[6], 0);
    check_tsk_error(ret);
    printf("%lld nodes, %lld edges, %lld sites, %lld mutations\n",
        (long long) tables.nodes.num_rows, (long long) tables.edges.num_rows,
        (long long) tables.sites.num_rows, (long long) tables.mutations.num_rows);
    tsk_table_collection_free(&tables);
    return 0;
}
