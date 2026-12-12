#include "BackwardEuler1D.h"
#include "CrankNicolson1D.h"
#include "ForwardEuler1D.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>

template <typename Solver>
class Inspectable : public Solver {
public:
    using Solver::Solver;
    const auto& temperatures() const { return this->u; }
};

template <typename Solver>
void report(const char* label, const Grid1D& grid, const HeatEquation1D& eq,
            const BoundaryCondition& ends, const InitialCondition& ic)
{
    const double dt = 1.0 / 128.0;
    const double t = 1.0 / 8.0;
    Inspectable<Solver> solver(grid, eq, ends, ic, dt, t);
    solver.initialize();
    solver.runSimulation();
    const auto& temperatures = solver.temperatures();
    double maximum = 0.0;
    for (std::size_t i = 1; i + 1 < temperatures.size(); ++i)
        maximum = std::max(maximum, std::abs(temperatures[i] - (grid[i]*grid[i] + 2.0*t)));
    std::cout << label << " left: " << temperatures.front() << ", exact: "
              << 2.0*t << ", interior max error: " << maximum << '\n';
}

int main()
{
    std::cout << std::setprecision(13);
    const Grid1D grid(8, 0.0, 1.0);
    const HeatEquation1D equation(1.0);
    const InitialCondition initial([](double x) { return x*x; });
    const BoundaryCondition boundary([](double t) { return 2.0*t; },
                                     [](double t) { return 1.0 + 2.0*t; });
    report<ForwardEuler1D>("FE", grid, equation, boundary, initial);
    report<BackwardEuler1D>("BE", grid, equation, boundary, initial);
    report<CrankNicolson1D>("CN", grid, equation, boundary, initial);
}
