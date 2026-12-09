// heat.cpp
// Explicit (forward Euler) heat equation u_t = D lap(u) on MMSP grids.
//
//  1. Dirichlet box: node-centered grid of n x n nodes, spacing h = 1/(n+1);
//     the nodes just outside the grid are the boundary (u = 0 there).
//     Initial data sin(pi x) sin(pi y); exact solution decays as exp(-2 pi^2 D t).
//     Prints the max error at t = T for several resolutions and the observed order.
//  2. Thin slab: the same 1D problem stored as an (n x 1) grid with mirror
//     boundaries in the thin direction, compared against a plain 1D grid.
//
// usage: heat [n0 levels]   (defaults: 16 3)

#include "MMSP.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <iomanip>

using namespace MMSP;

static const double PI = 3.14159265358979323846;

static double dirichlet_box(int n, double D, double T, int& steps)
{
	grid<2, double> u(1, 0, n, 0, n);
	grid<2, double> v(1, 0, n, 0, n);
	const double h = 1.0 / (n + 1);
	for (int d = 0; d < 2; d++) {
		dx(u, d) = h; dx(v, d) = h;
		b0(u, d) = Dirichlet; b1(u, d) = Dirichlet;
		b0(v, d) = Dirichlet; b1(v, d) = Dirichlet;
	}
	for (int i = 0; i < nodes(u); i++) {
		vector<int> x = position(u, i);
		u(i) = std::sin(PI * (x[0] + 1) * h) * std::sin(PI * (x[1] + 1) * h);
	}
	steps = static_cast<int>(std::ceil(T / (0.2 * h * h / D)));
	const double dt = T / steps;
	for (int s = 0; s < steps; s++) {
		for (int i = 0; i < nodes(u); i++)
			v(i) = u(i) + dt * D * laplacian(u, i);
		swap(u, v);
		ghostswap(u);
	}
	const double decay = std::exp(-2.0 * PI * PI * D * T);
	double err = 0.0;
	for (int i = 0; i < nodes(u); i++) {
		vector<int> x = position(u, i);
		double exact = decay * std::sin(PI * (x[0] + 1) * h) * std::sin(PI * (x[1] + 1) * h);
		err = std::max(err, std::fabs(u(i) - exact));
	}
	return err;
}

static double thin_slab(int n, double D, double T)
{
	grid<1, double> a(1, 0, n);
	grid<1, double> a2(1, 0, n);
	grid<2, double> b(1, 0, n, 0, 1);
	grid<2, double> b2(1, 0, n, 0, 1);
	const double h = 1.0 / (n - 1);
	dx(a, 0) = h; dx(a2, 0) = h;
	b0(a, 0) = mirror; b1(a, 0) = mirror; b0(a2, 0) = mirror; b1(a2, 0) = mirror;
	for (int d = 0; d < 2; d++) {
		dx(b, d) = h; dx(b2, d) = h;
		b0(b, d) = mirror; b1(b, d) = mirror; b0(b2, d) = mirror; b1(b2, d) = mirror;
	}
	for (int i = 0; i < n; i++) {
		a(i) = std::cos(PI * i * h);
		b(i) = a(i);
	}
	const int steps = static_cast<int>(std::ceil(T / (0.2 * h * h / D)));
	const double dt = T / steps;
	for (int s = 0; s < steps; s++) {
		for (int i = 0; i < n; i++) {
			a2(i) = a(i) + dt * D * laplacian(a, i);
			b2(i) = b(i) + dt * D * laplacian(b, i);
		}
		swap(a, a2);
		swap(b, b2);
	}
	double diff = 0.0;
	for (int i = 0; i < n; i++)
		diff = std::max(diff, std::fabs(a(i) - b(i)));
	return diff;
}

int main(int argc, char* argv[])
{
	Init(argc, argv);
	int n0 = (argc > 1) ? std::atoi(argv[1]) : 16;
	int levels = (argc > 2) ? std::atoi(argv[2]) : 3;
	const double D = 1.0, T = 0.02;

	std::cout << "Dirichlet box, D=" << D << ", T=" << T << std::endl;
	std::cout << std::setw(6) << "n" << std::setw(14) << "h" << std::setw(8) << "steps"
	          << std::setw(14) << "max_err" << std::setw(10) << "order" << std::endl;
	double prev = -1.0;
	for (int l = 0, n = n0; l < levels; l++, n *= 2) {
		int steps = 0;
		double err = dirichlet_box(n, D, T, steps);
		std::cout << std::setw(6) << n << std::setw(14) << 1.0 / (n + 1) << std::setw(8) << steps
		          << std::setw(14) << std::scientific << std::setprecision(4) << err << std::fixed;
		if (prev > 0.0)
			std::cout << std::setw(10) << std::setprecision(2) << std::log(prev / err) / std::log(2.0);
		std::cout << std::endl;
		prev = err;
	}

	std::cout << "thin slab (n x 1, mirror) vs 1D: max diff = " << std::scientific
	          << thin_slab(4 * n0, D, T) << std::endl;
	Finalize();
	return 0;
}
