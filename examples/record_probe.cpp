/*
 * mbsolve: An open-source solver tool for the Maxwell-Bloch equations.
 *
 * Small command line example that runs the Ziolkowski self-induced
 * transparency setup without HDF5/cxxopts and dumps the recorded results
 * as plain text.
 *
 * usage: record_probe <solver> <gridpoints> <endtime> <outfile|-> <rec>...
 *
 *   rec := <name>:<interval>[:<position>]
 *   name: e, h, p, inv, d11, d22, d12
 *
 * Example:
 *   record_probe cpu-fdtd-2lvl-reg-cayley 1000 1e-12 out.txt e:1e-15:75e-6
 */

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
#include <mbsolve/lib.hpp>
#include <mbsolve/solver-cpu/solver_cpu_loader.hpp>

static std::shared_ptr<mbsolve::record>
parse_record(const std::string& spec)
{
    std::vector<std::string> f;
    size_t s = 0;
    while (true) {
        size_t p = spec.find(':', s);
        f.push_back(spec.substr(s, p - s));
        if (p == std::string::npos) {
            break;
        }
        s = p + 1;
    }
    std::string name = f[0];
    double interval = (f.size() > 1) ? std::atof(f[1].c_str()) : 0.0;
    double position = (f.size() > 2) ? std::atof(f[2].c_str()) : -1.0;

    if (name.size() == 3 && name[0] == 'd') {
        unsigned int r = name[1] - '0';
        unsigned int c = name[2] - '0';
        return std::make_shared<mbsolve::record>(
            name, mbsolve::record::type::density, r, c, interval, position);
    }
    return std::make_shared<mbsolve::record>(name, interval, position);
}

int
main(int argc, char** argv)
{
    if (argc < 6) {
        std::cerr << "usage: record_probe <solver> <gridpoints> <endtime> "
                     "<outfile|-> <name:interval[:position]>..."
                  << std::endl;
        return 2;
    }

    try {
        mbsolve::solver_cpu_loader cpu_load;

        std::string solver_name = argv[1];
        unsigned int num_gridpoints = std::atoi(argv[2]);
        double endtime = std::atof(argv[3]);
        std::string outfile = argv[4];

        /* Ziolkowski et al., Phys. Rev. A 52, 3082 (1995) */
        auto qm = std::make_shared<mbsolve::qm_desc_2lvl>(
            1e24, 2 * mbsolve::PI * 2e14, 6.24e-11, 1.0e10, 1.0e10);
        auto mat_vac = std::make_shared<mbsolve::material>("Vacuum");
        auto mat_ar =
            std::make_shared<mbsolve::material>("AR_Ziolkowski", qm);
        mbsolve::material::add_to_library(mat_vac);
        mbsolve::material::add_to_library(mat_ar);

        auto dev = std::make_shared<mbsolve::device>("Ziolkowski");
        dev->add_region(std::make_shared<mbsolve::region>(
            "Vacuum left", mat_vac, 0, 7.5e-6));
        dev->add_region(std::make_shared<mbsolve::region>(
            "Active region", mat_ar, 7.5e-6, 142.5e-6));
        dev->add_region(std::make_shared<mbsolve::region>(
            "Vacuum right", mat_vac, 142.5e-6, 150e-6));

        mbsolve::qm_operator rho_init({ 1, 0, 0 });
        auto ic_d = std::make_shared<mbsolve::ic_density_const>(rho_init);
        auto ic_e = std::make_shared<mbsolve::ic_field_const>(0.0);

        auto scen = std::make_shared<mbsolve::scenario>(
            "Basic", num_gridpoints, endtime, ic_d, ic_e);

        auto sech_pulse = std::make_shared<mbsolve::sech_pulse>(
            "sech", 0.0, mbsolve::source::hard_source, 4.2186e9, 2e14, 10,
            2e14);
        scen->add_source(sech_pulse);

        for (int i = 5; i < argc; i++) {
            scen->add_record(parse_record(argv[i]));
        }

        auto solver =
            mbsolve::solver::create_instance(solver_name, dev, scen);
        solver->run();

        std::printf(
            "solver %s gridpoints %u timesteps %u dt %.17g\n",
            solver->get_name().c_str(),
            scen->get_num_gridpoints(),
            scen->get_num_timesteps(),
            scen->get_timestep_size());

        FILE* out = nullptr;
        if (outfile != "-") {
            out = std::fopen(outfile.c_str(), "w");
            if (!out) {
                throw std::runtime_error("cannot open output file");
            }
        }

        for (const auto& res : solver->get_results()) {
            const std::vector<mbsolve::real>& re = res->get_data_real();
            double sum = 0.0;
            for (size_t k = 0; k < (size_t) res->get_rows() * res->get_cols();
                 k++) {
                sum += re[k];
            }
            std::printf(
                "result %s rows %u cols %u sum %.17g\n",
                res->get_name().c_str(),
                res->get_rows(),
                res->get_cols(),
                sum);
            if (out) {
                std::fprintf(
                    out,
                    "# %s %u %u\n",
                    res->get_name().c_str(),
                    res->get_rows(),
                    res->get_cols());
                for (size_t k = 0;
                     k < (size_t) res->get_rows() * res->get_cols();
                     k++) {
                    std::fprintf(out, "%.17g\n", re[k]);
                }
            }
        }
        if (out) {
            std::fclose(out);
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << std::endl;
        return 1;
    }
    return 0;
}
