// Long integration split into several sessions: every session restores the checkpoint written by
// the previous one, runs one more iteration and writes the checkpoint again. At the end the stored
// checkpoint is rolled back to an earlier iteration and the integration is continued from there.

#include "hep/mc.hpp"

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace
{

double integrand(hep::mc_point<double> const& point)
{
    double product = 1.0;

    for (double const x : point.point())
    {
        product *= 1.0 + 0.5 * (x - 0.5);
    }

    return product;
}

bool quiet(hep::default_plain_chkpt<double> const&)
{
    return true;
}

}

int main(int argc, char* argv[])
{
    std::size_t const dimensions = 4;
    std::size_t const calls = (argc > 1) ? std::strtoul(argv[1], nullptr, 10) : 1000000;
    std::size_t const sessions = (argc > 2) ? std::strtoul(argv[2], nullptr, 10) : 6;

    auto const one_go = hep::plain(
        hep::make_integrand<double>(integrand, dimensions),
        std::vector<std::size_t>(sessions, calls),
        hep::make_plain_chkpt<double>(std::mt19937(42)),
        quiet
    );

    std::string saved;
    std::printf("\nsessions (one iteration each, checkpoint written and read back in between)\n");

    for (std::size_t s = 0; s != sessions; ++s)
    {
        auto const begin = std::chrono::steady_clock::now();

        std::istringstream in(saved);
        auto restored = hep::make_plain_chkpt<double, std::mt19937>(in);

        if (saved.empty())
        {
            restored = hep::make_plain_chkpt<double>(std::mt19937(42));
        }

        auto const generator = restored.generator();
        static_cast<void>(generator);
        auto const restore_time = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - begin).count();

        auto const chkpt = hep::plain(
            hep::make_integrand<double>(integrand, dimensions),
            std::vector<std::size_t>{calls},
            restored,
            quiet
        );

        std::ostringstream out;
        chkpt.serialize(out);
        saved = out.str();

        auto const& r = chkpt.results().back();
        auto const& o = one_go.results().at(s);
        std::printf("  session %zu: restore %.3fs  E=%.12f (one go: %.12f)  err=%.3e (one go: %.3e)"
            "  checkpoint %zu bytes\n", s, restore_time, r.value(), o.value(), r.error(), o.error(),
            saved.size());
    }

    std::istringstream in(saved);
    auto const resumed = hep::make_plain_chkpt<double, std::mt19937>(in);
    auto const a = hep::accumulate<hep::weighted_with_variance>(resumed.results().begin(),
        resumed.results().end());
    auto const b = hep::accumulate<hep::weighted_with_variance>(one_go.results().begin(),
        one_go.results().end());

    std::printf("\ncombined: sessions E=%.12f +- %.3e chi2/dof=%.3g | one go E=%.12f +- %.3e"
        " chi2/dof=%.3g\n", a.value(), a.error(),
        hep::chi_square_dof<hep::weighted_with_variance>(resumed.results().begin(),
            resumed.results().end()),
        b.value(), b.error(),
        hep::chi_square_dof<hep::weighted_with_variance>(one_go.results().begin(),
            one_go.results().end()));

    // go back to the third iteration of the stored checkpoint and redo the remaining ones
    std::size_t const keep = (sessions > 3) ? 3 : 1;
    std::istringstream in2(saved);
    auto rolled = hep::make_plain_chkpt<double, std::mt19937>(in2);
    rolled.rollback(keep);
    std::ostringstream out2;
    rolled.serialize(out2);
    std::istringstream in3(out2.str());
    auto const redone = hep::plain(
        hep::make_integrand<double>(integrand, dimensions),
        std::vector<std::size_t>(sessions - keep, calls),
        hep::make_plain_chkpt<double, std::mt19937>(in3),
        quiet
    );
    auto const c = hep::accumulate<hep::weighted_with_variance>(redone.results().begin(),
        redone.results().end());
    std::printf("rollback to iteration %zu and continue: E=%.12f +- %.3e (one go: %.12f +- %.3e)\n",
        keep, c.value(), c.error(), b.value(), b.error());

    return 0;
}
