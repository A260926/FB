#ifndef GENTOOLS_H
#define GENTOOLS_H
#include <vector>
#include <iostream>
#include <numeric>
#include <cmath>
#include <tuple>
#include <algorithm>
#include "logs.h"
namespace gentools
{
    std::vector<bool> inttobinary(int numbits, int num);
    int binarytoint(std::vector<bool> num);
    int counttrue(std::vector<bool>& tocount);
}
#endif
