//
// Copyright (c) 2014-26, Lawrence Livermore National Security, LLC
// and Kripke project contributors. See the Kripke/COPYRIGHT file for details.
//
// SPDX-License-Identifier: (BSD-3-Clause)
//

#include <Kripke/Kernel.h>

#include <Kripke.h>
#include <Kripke/Arch/Population.h>
#include <Kripke/Core/Comm.h>
#include <Kripke/Timing.h>
#include <Kripke/VarTypes.h>

using namespace Kripke;
using namespace Kripke::Core;


struct PopulationSdom {

  static const std::string KernelName;

  template<typename AL>
  void operator()(AL al,
                  Kripke::SdomId sdom_id,
                  Set const               &set_dir,
                  Set const               &set_group,
                  Set const               &set_zone,
                  Field_Flux              &field_psi,
                  Field_Direction2Double  &field_w,
                  Field_Zone2Double       &field_volume,
                  double                  *part_ptr,
                  double                  *collision,
                  Field_Zone2Double       *field_coef0,
                  Field_Zone2Double       *field_coef1,
                  Field_Zone2Double       *field_coef2) const
  {
    using Policy = Kripke::Arch::Policy_Population<AL>;
    using ReducePolicy = typename Policy::ReducePolicy;
    using ExecPolicy = typename Policy::ExecPolicy;

    auto sdom_al = getSdomAL(al, sdom_id);

    int num_directions = set_dir.size(sdom_id);
    int num_groups =     set_group.size(sdom_id);
    int num_zones =      set_zone.size(sdom_id);

    auto psi    = sdom_al.getView(field_psi);
    auto w      = sdom_al.getView(field_w);
    auto volume = sdom_al.getView(field_volume);

    auto seg = camp::make_tuple(
            RAJA::TypedRangeSegment<Direction>(0, num_directions),
            RAJA::TypedRangeSegment<Group>(0, num_groups),
            RAJA::TypedRangeSegment<Zone>(0, num_zones) );

    if(collision == nullptr){
      // Balance edit disabled: byte-for-byte the original population kernel.
      RAJA::ReduceSum<ReducePolicy, double> part_red(0.0);

      RAJA::kernel<ExecPolicy>(seg,
          KRIPKE_LAMBDA (Direction d, Group g, Zone z) {
            part_red += w(d) * psi(d,g,z) * volume(z);
          }
      );
      *part_ptr += (double)part_red;
      return;
    }

    // Balance edit enabled: accumulate per-material collision rates in the
    // same single traversal, using precomputed fraction(m,z)*sigt_m fields.
    auto coef0 = sdom_al.getView(*field_coef0);
    auto coef1 = sdom_al.getView(*field_coef1);
    auto coef2 = sdom_al.getView(*field_coef2);

    RAJA::ReduceSum<ReducePolicy, double> part_red(0.0);
    RAJA::ReduceSum<ReducePolicy, double> collision_red0(0.0);
    RAJA::ReduceSum<ReducePolicy, double> collision_red1(0.0);
    RAJA::ReduceSum<ReducePolicy, double> collision_red2(0.0);

    RAJA::kernel<ExecPolicy>(seg,
        KRIPKE_LAMBDA (Direction d, Group g, Zone z) {
          double w_vol_psi = w(d) * psi(d,g,z) * volume(z);
          part_red += w_vol_psi;
          collision_red0 += w_vol_psi * coef0(z);
          collision_red1 += w_vol_psi * coef1(z);
          collision_red2 += w_vol_psi * coef2(z);
        }
    );

    *part_ptr += (double)part_red;
    collision[0] += (double)collision_red0;
    collision[1] += (double)collision_red1;
    collision[2] += (double)collision_red2;
  }

};

const std::string PopulationSdom::KernelName = "Population";


/**
 * Returns the integral of Psi over all phase-space, to look at convergence.
 *
 * When collision is non-null, the matching balance coefficient fields must
 * exist, and the same single traversal also accumulates the per-material
 * collision rates.
 */
double Kripke::Kernel::population(Kripke::Core::DataStore &data_store,
    double *collision)
{
  KRIPKE_TIMER(data_store, Population);

  ArchLayoutV al_v = data_store.getVariable<ArchLayout>("al").al_v;

  Set const &set_dir    = data_store.getVariable<Set>("Set/Direction");
  Set const &set_group  = data_store.getVariable<Set>("Set/Group");
  Set const &set_zone   = data_store.getVariable<Set>("Set/Zone");

  auto &field_psi =       data_store.getVariable<Field_Flux>("psi");
  auto &field_w =         data_store.getVariable<Field_Direction2Double>("quadrature/w");
  auto &field_volume =    data_store.getVariable<Field_Zone2Double>("volume");

  Field_Zone2Double *field_coef0 = nullptr;
  Field_Zone2Double *field_coef1 = nullptr;
  Field_Zone2Double *field_coef2 = nullptr;
  if(collision != nullptr){
    collision[0] = 0.0;
    collision[1] = 0.0;
    collision[2] = 0.0;
    field_coef0 = &data_store.getVariable<Field_Zone2Double>("balance/coef0");
    field_coef1 = &data_store.getVariable<Field_Zone2Double>("balance/coef1");
    field_coef2 = &data_store.getVariable<Field_Zone2Double>("balance/coef2");
  }

  // sum up particles for psi and rhs
  double part = 0.0;
  for (Kripke::SdomId sdom_id : field_psi.getWorkList()){

    Kripke::dispatch(al_v, PopulationSdom{}, sdom_id,
                     set_dir, set_group, set_zone,
                     field_psi, field_w, field_volume,
                     &part, collision,
                     field_coef0, field_coef1, field_coef2);
  }

  // Reduce the particle count globally.  The collision rates, when requested,
  // are intentionally left as this rank's local sum: the balance edit reduces
  // them together with source and leakage in a single all-reduce, which avoids
  // counting them twice under MPI.
  auto const &comm = data_store.getVariable<Kripke::Core::Comm>("comm");
  part = comm.allReduceSumDouble(part);
  return part;
}
