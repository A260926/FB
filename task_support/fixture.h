#include "sox.h"
struct fixture { size_t source_pos, received; sox_sample_t pcm[512]; };
sox_effects_chain_t *fixture_chain(struct fixture*, int trim);
