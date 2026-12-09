#ifndef UNIVERSE_H
#define UNIVERSE_H
#include <vector>
class universe
{
    public:
        static bool isaxisymmetric;
        static bool getsplitdefinition(std::vector<std::vector<int>>& splitdef, int elementtypenumber, int splitnum, std::vector<int>& edgenumbers) { return false; }
        static void setsplitdefinition(std::vector<std::vector<int>>& splitdef, int elementtypenumber, int splitnum, std::vector<int>& edgenumbers) {}
};
#endif
