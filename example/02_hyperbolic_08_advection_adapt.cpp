#include "AllBasis.h"
#include "AlptBasis.h"
#include "Basis.h"
#include "BilinearForm.h"
#include "DGAdapt.h"
#include "DGSolution.h"
#include "Element.h"
#include "Hash.h"
#include "HermBasis.h"
#include "LagrBasis.h"
#include "ODESolver.h"
#include "OperatorMatrix1D.h"
#include "Optparser.h"
#include "Quad.h"
#include "subs.h"
#include "Timer.h"
#include "VecMultiD.h"

// adaptive sparse grid DG for linear advection with periodic boundary condition
// 		u_t + \sum_{d=1}^{DIM} (a_d * u)_{x_d} = 0,  x in [0,1]^DIM
// initial value is a product of periodic bumps
// 		u(x,0) = \prod_{d} exp(-w * sin^2(pi * (x_d - c_d)))
// the exact solution is u(x,t) = u(x - a t, 0)
//
// time marching follows the adaptive procedure in the other adaptive examples:
// predict by Euler forward -> refine -> SSP RK3 -> coarsen
//
// -d: dimension (2 or 3)
// -k: polynomial degree of Alpert's basis
// -NM: maximum mesh level
// -N0: initial mesh level
// -r: refine parameter epsilon; coarsen parameter is set to be epsilon/10
// -w: width parameter of the bump
// -a1, -a2, -a3: advection velocity in each dimension
// -c1, -c2, -c3: center of the bump in each dimension
// -tf: final time
// -cfl: CFL number
int main(int argc, char *argv[])
{
	int DIM = 2;
	int PMAX = 2;
	int NMAX = 6;
	int N_init = 2;
	double refine_eps = 1e-4;
	double width = 30.;
	double a1 = 1., a2 = 0.5, a3 = 0.25;
	double c1 = 0.5, c2 = 0.5, c3 = 0.5;
	double final_time = 0.5;
	double cfl = 0.1;

	OptionsParser args(argc, argv);
	args.AddOption(&DIM, "-d", "--dimension", "Dimension (2 or 3)");
	args.AddOption(&PMAX, "-k", "--degree", "Polynomial degree");
	args.AddOption(&NMAX, "-NM", "--max-mesh-level", "Maximum mesh level");
	args.AddOption(&N_init, "-N0", "--initial-mesh-level", "Mesh level in initialization");
	args.AddOption(&refine_eps, "-r", "--refine-epsilon", "refine parameter epsilon");
	args.AddOption(&width, "-w", "--width", "Width parameter of the bump");
	args.AddOption(&a1, "-a1", "--velocity-1", "Velocity in dim 1");
	args.AddOption(&a2, "-a2", "--velocity-2", "Velocity in dim 2");
	args.AddOption(&a3, "-a3", "--velocity-3", "Velocity in dim 3");
	args.AddOption(&c1, "-c1", "--center-1", "Center of bump in dim 1");
	args.AddOption(&c2, "-c2", "--center-2", "Center of bump in dim 2");
	args.AddOption(&c3, "-c3", "--center-3", "Center of bump in dim 3");
	args.AddOption(&final_time, "-tf", "--final-time", "Final time; start time is 0.");
	args.AddOption(&cfl, "-cfl", "--cfl-number", "CFL number");
	args.Parse();
	if (!args.Good())
	{
		args.PrintUsage(std::cout);
		return 1;
	}
	args.PrintOptions(std::cout);
	const double coarsen_eta = refine_eps / 10.;

	AlptBasis::PMAX = PMAX;
	LagrBasis::PMAX = 3;
	LagrBasis::msh_case = 1;
	HermBasis::PMAX = 3;
	HermBasis::msh_case = 1;
	Element::PMAX_alpt = AlptBasis::PMAX;
	Element::PMAX_intp = HermBasis::PMAX;
	Element::DIM = DIM;
	Element::VEC_NUM = 1;
	DGSolution::DIM = Element::DIM;
	DGSolution::VEC_NUM = Element::VEC_NUM;
	DGSolution::ind_var_vec = { 0 };
	DGAdapt::indicator_var_adapt = { 0 };
	Element::is_intp.resize(Element::VEC_NUM);
	for (size_t num = 0; num < Element::VEC_NUM; num++) { Element::is_intp[num] = std::vector<bool>(Element::DIM, true); }

	const std::vector<double> velocity_all{a1, a2, a3};
	const std::vector<double> center_all{c1, c2, c3};
	const std::vector<double> velocity(velocity_all.begin(), velocity_all.begin() + DIM);
	const std::vector<double> center(center_all.begin(), center_all.begin() + DIM);

	const bool sparse = false;
	const std::string boundary_type = "period";
	const bool is_adapt_find_ptr_alpt = true;
	const bool is_adapt_find_ptr_intp = false;

	Hash hash;
	LagrBasis::set_interp_msh01();
	HermBasis::set_interp_msh01();
	AllBasis<LagrBasis> all_bas_Lag(NMAX);
	AllBasis<HermBasis> all_bas_Her(NMAX);
	AllBasis<AlptBasis> all_bas(NMAX);
	OperatorMatrix1D<AlptBasis,AlptBasis> oper_matx(all_bas, all_bas, boundary_type);

	auto bump = [&](double x, int d, double t)->double
		{
			const double s = sin(Const::PI * (x - center[d] - velocity[d] * t));
			return exp(-width * s * s);
		};
	auto init_func = [&](double x, int d)->double { return bump(x, d, 0.); };

	DGAdapt dg_solu(sparse, N_init, NMAX, all_bas, all_bas_Lag, all_bas_Her, hash, refine_eps, coarsen_eta, is_adapt_find_ptr_alpt, is_adapt_find_ptr_intp);
	dg_solu.init_separable_scalar(init_func);

	// mass = integral of u over [0,1]^DIM, i.e. coefficient of the constant basis in the element of level 0
	auto get_mass = [&]()->double
		{
			const std::vector<int> lev0(DIM, 0);
			const std::vector<int> sup0(DIM, 0);
			const std::array<std::vector<int>,2> index0{lev0, sup0};
			const int key0 = hash.hash_key(index0);
			auto it = dg_solu.dg.find(key0);
			if (it == dg_solu.dg.end()) return 0.;
			return it->second.ucoe_alpt[0].at(0);
		};
	const double mass_init = get_mass();
	std::cout << "num of basis after initialization: " << dg_solu.size_basis_alpt() << std::endl;

	std::cout << "--- evolution started ---" << std::endl;
	Timer record_time;
	double curr_time = 0.;
	int num_time_step = 0;
	int max_basis = dg_solu.size_basis_alpt();
	while (curr_time < final_time - 1e-14)
	{
		const std::vector<int> & max_mesh = dg_solu.max_mesh_level_vec();
		double sum_c_dx = 0.;
		for (size_t d = 0; d < DIM; d++) { sum_c_dx += std::abs(velocity[d]) * std::pow(2., max_mesh[d]); }
		double dt = cfl / sum_c_dx;
		dt = std::min(dt, final_time - curr_time);

		// predict by Euler forward
		{
			dg_solu.copy_ucoe_to_predict();
			HyperbolicAlpt dg_operator(dg_solu, oper_matx);
			dg_operator.assemble_matrix_scalar(velocity);
			ForwardEuler odeSolver(dg_operator, dt);
			odeSolver.init();
			odeSolver.step_rk();
			odeSolver.final();
		}

		// refine based on prediction
		dg_solu.refine();
		const int num_basis_refine = dg_solu.size_basis_alpt();
		max_basis = std::max(max_basis, num_basis_refine);
		dg_solu.copy_predict_to_ucoe();

		// SSP RK3 on refined mesh
		{
			HyperbolicAlpt dg_operator(dg_solu, oper_matx);
			dg_operator.assemble_matrix_scalar(velocity);
			RK3SSP odeSolver(dg_operator, dt);
			odeSolver.init();
			odeSolver.step_rk();
			odeSolver.final();
		}

		dg_solu.coarsen();
		const int num_basis_coarsen = dg_solu.size_basis_alpt();

		curr_time += dt;
		num_time_step++;
		if (num_time_step % 20 == 0)
		{
			std::cout << "num of time steps: " << num_time_step << "; curr time: " << curr_time
				<< "; max mesh: " << dg_solu.max_mesh_level()
				<< "; num of basis after refine: " << num_basis_refine << "; after coarsen: " << num_basis_coarsen << std::endl;
		}
	}
	std::cout << "--- evolution finished ---" << std::endl;
	record_time.time("total running time");

	auto final_func = [&](double x, int d)->double { return bump(x, d, final_time); };
	// the exact solution is separable and periodic, so its L2 norm is a product of 1D integrals
	// (trapezoidal rule is spectrally accurate for smooth periodic functions)
	double l2_norm_square = 1.;
	for (int d = 0; d < DIM; d++)
	{
		const int num_pt = 4096;
		double sum = 0.;
		for (int i = 0; i < num_pt; i++) { const double v = final_func((i + 0.5) / num_pt, d); sum += v * v; }
		l2_norm_square *= sum / num_pt;
	}
	const double l2_norm_exact = std::sqrt(l2_norm_square);
	const double err2 = dg_solu.get_L2_error_split_separable_scalar(final_func, l2_norm_exact);
	const double mass_final = get_mass();

	std::cout.precision(10);
	std::cout << "total num of time steps: " << num_time_step << std::endl;
	std::cout << "max num of basis: " << max_basis << std::endl;
	std::cout << "num of basis at final time: " << dg_solu.size_basis_alpt() << std::endl;
	std::cout << "mass change: " << std::abs(mass_final - mass_init) << std::endl;
	std::cout << "L2 error at final time: " << err2 << std::endl;
	return 0;
}
