/*
 * GridTools
 *
 * Copyright (c) 2014-2023, ETH Zurich
 * All rights reserved.
 *
 * Please, refer to the LICENSE file in the root directory.
 * SPDX-License-Identifier: BSD-3-Clause
 */
/**
   @file Small dycore-like driver: each time step applies the flux-limited horizontal diffusion and then an explicit
   flux-form vertical diffusion (no-flux top and bottom). The vertical operator is conservative, so the total tracer
   mass of every column must stay constant up to round-off. The driver also reports how much heap the library keeps
   for temporaries after the first step.

   Usage: column_diffusion [nx ny nz steps]
*/

#include <cmath>
#include <cstdio>
#include <cstdlib>

#if defined(__APPLE__)
#include <malloc/malloc.h>
static double heap_in_use() {
    malloc_statistics_t st;
    malloc_zone_statistics(nullptr, &st);
    return (double)st.size_in_use;
}
#elif defined(__GLIBC__)
#include <malloc.h>
static double heap_in_use() {
    auto mi = mallinfo2();
    return (double)(mi.uordblks + mi.hblkhd);
}
#else
static double heap_in_use() { return 0; }
#endif

#include <gridtools/stencil/cartesian.hpp>
#include <gridtools/stencil/cpu_ifirst.hpp>
#include <gridtools/storage/builder.hpp>
#include <gridtools/storage/cpu_ifirst.hpp>
#include <gridtools/storage/sid.hpp>

namespace gt = gridtools;
namespace st = gt::stencil;
using backend_t = st::cpu_ifirst<>;
using traits_t = gt::storage::cpu_ifirst;
using full_t = st::axis<1>::full_interval;

struct lap_function {
    using out = st::cartesian::inout_accessor<0>;
    using in = st::cartesian::in_accessor<1, st::extent<-1, 1, -1, 1>>;
    using param_list = st::make_param_list<out, in>;
    template <class Eval>
    GT_FUNCTION static void apply(Eval &&eval) {
        eval(out()) = 4. * eval(in()) - (eval(in(1, 0)) + eval(in(0, 1)) + eval(in(-1, 0)) + eval(in(0, -1)));
    }
};

struct flx_function {
    using out = st::cartesian::inout_accessor<0>;
    using in = st::cartesian::in_accessor<1, st::extent<0, 1, 0, 0>>;
    using lap = st::cartesian::in_accessor<2, st::extent<0, 1, 0, 0>>;
    using param_list = st::make_param_list<out, in, lap>;
    template <class Eval>
    GT_FUNCTION static void apply(Eval &&eval) {
        auto res = eval(lap(1, 0)) - eval(lap(0, 0));
        eval(out()) = res * (eval(in(1, 0)) - eval(in(0, 0))) > 0 ? 0 : res;
    }
};

struct fly_function {
    using out = st::cartesian::inout_accessor<0>;
    using in = st::cartesian::in_accessor<1, st::extent<0, 0, 0, 1>>;
    using lap = st::cartesian::in_accessor<2, st::extent<0, 0, 0, 1>>;
    using param_list = st::make_param_list<out, in, lap>;
    template <class Eval>
    GT_FUNCTION static void apply(Eval &&eval) {
        auto res = eval(lap(0, 1)) - eval(lap(0, 0));
        eval(out()) = res * (eval(in(0, 1)) - eval(in(0, 0))) > 0 ? 0 : res;
    }
};

struct hdiff_out_function {
    using out = st::cartesian::inout_accessor<0>;
    using in = st::cartesian::in_accessor<1>;
    using flx = st::cartesian::in_accessor<2, st::extent<-1, 0, 0, 0>>;
    using fly = st::cartesian::in_accessor<3, st::extent<0, 0, -1, 0>>;
    using coeff = st::cartesian::in_accessor<4>;
    using param_list = st::make_param_list<out, in, flx, fly, coeff>;
    template <class Eval>
    GT_FUNCTION static void apply(Eval &&eval) {
        eval(out()) = eval(in()) - eval(coeff()) * (eval(flx()) - eval(flx(-1, 0)) + eval(fly()) - eval(fly(0, -1)));
    }
};

// diffusive flux through the lower face of each cell; no flux through the bottom of the column
struct vertical_flux_function {
    using flux = st::cartesian::inout_accessor<0>;
    using in = st::cartesian::in_accessor<1, st::extent<0, 0, 0, 0, -1, 0>>;
    using kappa = st::cartesian::in_accessor<2>;
    using param_list = st::make_param_list<flux, in, kappa>;
    template <class Eval>
    GT_FUNCTION static void apply(Eval &&eval, full_t::modify<1, 0>) {
        eval(flux()) = eval(kappa()) * (eval(in()) - eval(in(0, 0, -1)));
    }
    template <class Eval>
    GT_FUNCTION static void apply(Eval &&eval, full_t::first_level) {
        eval(flux()) = 0;
    }
};

// flux divergence; no flux through the top of the column
struct vertical_update_function {
    using out = st::cartesian::inout_accessor<0>;
    using in = st::cartesian::in_accessor<1>;
    using flux = st::cartesian::in_accessor<2, st::extent<0, 0, 0, 0, 0, 1>>;
    using param_list = st::make_param_list<out, in, flux>;
    template <class Eval>
    GT_FUNCTION static void apply(Eval &&eval, full_t::modify<0, -1>) {
        eval(out()) = eval(in()) + eval(flux(0, 0, 1)) - eval(flux());
    }
    template <class Eval>
    GT_FUNCTION static void apply(Eval &&eval, full_t::last_level) {
        eval(out()) = eval(in()) - eval(flux());
    }
};

int main(int argc, char **argv) {
    int nx = 128, ny = 120, nz = 64, steps = 10;
    if (argc == 5) {
        nx = std::atoi(argv[1]);
        ny = std::atoi(argv[2]);
        nz = std::atoi(argv[3]);
        steps = std::atoi(argv[4]);
    }
    constexpr unsigned halo = 2;
    auto builder = gt::storage::builder<traits_t>.dimensions(nx, ny, nz).halos(halo, halo, 0);
    auto tracer = [](int i, int j, int k) { return 1. + 0.5 * std::sin(0.3 * i) * std::cos(0.2 * j) + 0.02 * (k % 7); };
    auto q = builder.type<double>().initializer(tracer).build();
    auto tmp = builder.type<double>().initializer(tracer).build();
    auto hcoeff = builder.type<double const>().value(0.025).build();
    auto kappa = builder.type<double const>()
                     .initializer([](int i, int j, int k) { return 0.05 + 0.03 * std::sin(0.1 * (i + j + 3 * k)); })
                     .build();

    auto hdiff = [](auto coeff, auto in, auto out) {
        GT_DECLARE_TMP(double, lap, flx, fly);
        return st::execute_parallel()
            .stage(lap_function(), lap, in)
            .stage(flx_function(), flx, in, lap)
            .stage(fly_function(), fly, in, lap)
            .stage(hdiff_out_function(), out, in, flx, fly, coeff);
    };
    auto vdiff = [](auto kappa, auto in, auto out) {
        GT_DECLARE_TMP(double, flux);
        return st::multi_pass(st::execute_parallel().stage(vertical_flux_function(), flux, in, kappa),
            st::execute_parallel().stage(vertical_update_function(), out, in, flux));
    };

    gt::halo_descriptor di{halo, halo, halo, (unsigned)nx - halo - 1, (unsigned)nx};
    gt::halo_descriptor dj{halo, halo, halo, (unsigned)ny - halo - 1, (unsigned)ny};
    auto hgrid = st::make_grid(di, dj, nz);
    auto vgrid = st::make_grid(nx, ny, nz);

    // the vertical operator must not change the tracer mass of any column
    auto worst_column_change = [&](auto const &before, auto const &after) {
        auto vb = before->const_host_view();
        auto va = after->const_host_view();
        double worst = 0;
        for (int i = 0; i < nx; ++i)
            for (int j = 0; j < ny; ++j) {
                double mb = 0, ma = 0;
                for (int k = 0; k < nz; ++k) {
                    mb += vb(i, j, k);
                    ma += va(i, j, k);
                }
                double d = std::fabs(ma - mb) / std::fabs(mb);
                worst = (d > worst || d != d) ? d : worst;
            }
        return worst;
    };

    double worst = 0;
    double heap_before = heap_in_use();
    for (int s = 0; s < steps; ++s) {
        st::run(hdiff, backend_t(), hgrid, hcoeff, q, tmp);
        st::run(vdiff, backend_t(), vgrid, kappa, tmp, q);
        if (s == 0)
            std::printf("heap held after first step: %.2f MiB (%d x %d x %d grid)\n",
                (heap_in_use() - heap_before) / (1024. * 1024.),
                nx,
                ny,
                nz);
        double w = worst_column_change(tmp, q);
        worst = (w > worst || w != w) ? w : worst;
    }
    std::printf("worst relative column-mass change over %d steps: %.3e\n", steps, worst);
    return 0;
}
