/* Add these public declarations as include/bcg729/lsfSearch.h. */
#ifndef BCG729_LSF_SEARCH_H
#define BCG729_LSF_SEARCH_H
#include <stdint.h>
#include "bcg729/encoder.h"
typedef struct {
 uint8_t valid;
 uint16_t parameters[4];
 uint64_t cost,leaf_evaluations,pruned_candidates,bound_nodes;
} bcg729LSFSearchStats;
int bcg729EncoderSetLSFSearch(bcg729EncoderChannelContextStruct*,int mode);
int bcg729EncoderGetLSFSearchStats(const bcg729EncoderChannelContextStruct*,bcg729LSFSearchStats*);
#endif
