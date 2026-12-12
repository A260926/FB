#include "femd/fe/lagrange_space_quad.hpp"
#include "femd/fe/facet_cache_2d.hpp"

#include <cmath>
#include <iostream>

int main()
{
    using namespace femd;
    const QuadMesh regular({{0,0}, {1,0}, {2,0}, {0,1}, {1,1}, {2,1}},
                           {{0,1,4,3}, {1,2,5,4}});
    const QuadMesh warped({{0,0}, {1,0}, {2,0}, {0,1}, {1.24,1}, {2,1}},
                          {{0,1,4,3}, {1,2,5,4}});
    for (const auto *mesh : {&regular, &warped})
    {
        const LagrangeSpaceQ space(*mesh, 3);
        try {
            const InteriorFacetCache2D trace(space, 6);
            std::vector<double> nodal(space.raw_dim());
            const auto &xy = space.raw_coordinates();
            for (int i = 0; i < space.raw_dim(); ++i) {
                const double x = xy[2*i], y = xy[2*i+1];
                nodal[i] = x*x + x*y;
            }
            double error = 0;
            for (int side = 0; side < 2; ++side) {
                const auto dx = trace.at_points(nodal, side, 1, true);
                for (std::size_t t = 0; t < dx.size(); ++t)
                    error = std::max(error, std::abs(dx[t] - 2*trace.x()[t] - trace.y()[t]));
            }
            std::cout << "interior trace: max dx error " << error << '\n';
        } catch (const std::invalid_argument &err) {
            std::cout << "interior trace: " << err.what() << '\n';
        }
    }
}
