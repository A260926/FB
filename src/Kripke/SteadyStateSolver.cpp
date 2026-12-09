//
// Copyright (c) 2014-26, Lawrence Livermore National Security, LLC
// and Kripke project contributors. See the Kripke/COPYRIGHT file for details.
//
// SPDX-License-Identifier: (BSD-3-Clause)
//

#include <Kripke/SteadyStateSolver.h>

#include <Kripke.h>
#include <Kripke/Core/Comm.h>
#include <Kripke/Kernel.h>
#include <Kripke/Timing.h>
#include <Kripke/SweepSolver.h>
#include <vector>
#include <stdio.h>

#ifdef KRIPKE_USE_CALIPER
#include <caliper/cali.h>
#endif

using namespace Kripke::Core;

/**
  Run solver iterations.
*/
int Kripke::SteadyStateSolver (Kripke::Core::DataStore &data_store, size_t max_iter, bool block_jacobi,
                               double const *balance_sigt)
{
  KRIPKE_TIMER(data_store, Solve);

  PartitionSpace &pspace = data_store.getVariable<PartitionSpace>("pspace");

  Kripke::Core::Comm const &comm = data_store.getVariable<Kripke::Core::Comm>("comm");
  if(comm.rank() == 0){
    printf("\n");
    printf("Steady State Solve\n");
    printf("==================\n\n");
  }


  // Intialize unknowns
  Kripke::Kernel::kConst(data_store.getVariable<Kripke::Field_Flux>("psi"), 0.0);

  size_t num_local_sdom = pspace.getNumSubdomains(SPACE_PQR);

  // Precompute the per-material zone weights needed by the balance edit so
  // the sweep accumulation stays a few FMAs per cell.
  if(balance_sigt != nullptr){
    Kripke::Kernel::prepareBalanceWeights(data_store, balance_sigt);
  }

  // Loop over iterations
  double part_last = 0.0;
#ifdef KRIPKE_USE_CALIPER
  CALI_CXX_MARK_LOOP_BEGIN(mainloop_annotation, "solve");
#endif
  for(size_t iter = 0;iter < max_iter;++ iter){
#ifdef KRIPKE_USE_CALIPER
    CALI_CXX_MARK_LOOP_ITERATION(mainloop_annotation, static_cast<int>(iter));
#endif

    /*
     * Compute the RHS:  rhs = LPlus*S*L*psi + Q
     */


    // Discrete to Moments transformation (phi = L*psi)
    Kripke::Kernel::kConst(data_store.getVariable<Field_Moments>("phi"), 0.0);
    Kripke::Kernel::LTimes(data_store);



    // Compute Scattering Source Term (phi_out = S*phi)
    Kripke::Kernel::kConst(data_store.getVariable<Kripke::Field_Moments>("phi_out"), 0.0);
    Kripke::Kernel::scattering(data_store);



    // Compute External Source Term (phi_out = phi_out + Q)
    Kripke::Kernel::source(data_store);



    // Moments to Discrete transformation (rhs = LPlus*phi_out)
    Kripke::Kernel::kConst(data_store.getVariable<Kripke::Field_Flux>("rhs"), 0.0);
    Kripke::Kernel::LPlusTimes(data_store);




    /*
     * Sweep (psi = Hinv*rhs)
     */

    // Per-subdomain particle-balance accumulators; the sweep kernels fill
    // them directly when the balance edit is enabled.
    std::vector<Kripke::Kernel::BalanceEdit> sdom_balance;
    Kripke::Kernel::BalanceEdit *balance_ptr = nullptr;
    double const *balance_sigt_ptr = nullptr;
    if(balance_sigt != nullptr){
      sdom_balance.resize(num_local_sdom);
      balance_ptr = sdom_balance.data();
      balance_sigt_ptr = balance_sigt;
    }

    {
      // Create a list of all groups
      int num_subdomains = pspace.getNumSubdomains(SPACE_PQR);
      std::vector<SdomId> sdom_list(num_subdomains);
      for(SdomId i{0};i < num_subdomains;++ i){
        sdom_list[*i] = i;
      }

      // Sweep everything
      Kripke::SweepSolver(data_store, sdom_list, block_jacobi,
                          balance_ptr, balance_sigt_ptr);
    }



    /*
     * Population edit and convergence test
     */
    double part = Kripke::Kernel::population(data_store);
    if(comm.rank() == 0){
      printf("  iter %d: particle count=%e, change=%e\n", (int)iter, part, (part-part_last)/part);
      fflush(stdout);
    }

    if(balance_sigt != nullptr){
      Kripke::Kernel::BalanceEdit edit;
      Kripke::Kernel::balance(data_store, sdom_balance, edit);
      double coll = edit.collision[0] + edit.collision[1] + edit.collision[2];
      double resid = (edit.source - coll - edit.leakage) / edit.source;
      if(comm.rank() == 0){
        printf("  balance %d: source=%.12e collision=[%.12e, %.12e, %.12e] leakage=%.12e residual=%.3e\n",
               (int)iter, edit.source, edit.collision[0], edit.collision[1],
               edit.collision[2], edit.leakage, resid);
        fflush(stdout);
      }
    }
    part_last = part;



  }
#ifdef KRIPKE_USE_CALIPER
  CALI_CXX_MARK_LOOP_END(mainloop_annotation);
#endif

  if(comm.rank() == 0){
    printf("  Solver terminated\n");
  }

  return(0);
}
