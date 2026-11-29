#include <cstdio>
#include "cyVector.h"
#include "cySampleElim.h"

int main() {
    const cy::Vec2d input[] = {
        {.01, .15}, {.99, .15}, {.37, .43}, {.38, .43},
        {.21, .82}, {.62, .83}, {.71, .22},
    };
    cy::WeightedSampleElimination2d elimination;
    elimination.SetTiling();
    elimination.SetWeightLimiting(false);
    cy::Vec2d result[5], repeated[5];
    elimination.Eliminate(input, 7, result, 5, true, .05);
    elimination.Eliminate(input, 7, repeated, 5, true, .05);

    unsigned mask = 0;
    for (unsigned i = 0; i != 5; ++i) {
        if (result[i] != repeated[i])
            return 1;
        unsigned index = 0;
        while (index != 7 && result[i] != input[index])
            ++index;
        if (index == 7 || (mask & (1u << index)))
            return 2;
        mask |= 1u << index;
    }
    if ((mask & 3u) == 0 || (mask & 3u) == 3 ||
        (mask & 12u) == 0 || (mask & 12u) == 12 ||
        (mask & 112u) != 112)
        return 3;
    std::puts("BASELINE legacy-progressive=5 wrapped-pair=1 interior-pair=1 isolated=3 repeat=exact");
}
