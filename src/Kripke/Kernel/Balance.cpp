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
#include <Kripke/Core/Field.h>
#include <Kripke/Core/Set.h>
#include <Kripke/Timing.h>
#include <Kripke/VarTypes.h>

using namespace Kripke;
using namespace Kripke::Core;

namespace {

// DataStore names of the per-zone material balance coefficients.
// coef_m(z) = volume_fraction(z, material m) * sigt(material m);
// their sum over materials is the zonal total cross section.
constexpr char const *coef_name[3] = {
  "balance/coef0", "balance/coef1", "balance/coef2"
};

} // namespace


/**
 * Build the per-zone, per-material collision coefficients used by the
 * balance edit. Called once, only when --balance is enabled, so ordinary
 * runs allocate none of this storage.
 */
void Kripke::Kernel::createBalanceCoefs(Kripke::Core::DataStore &data_store,
    double const *sigt_material)
{
  ArchLayoutV al_v = data_store.getVariable<ArchLayout>("al").al_v;

  Set const &set_zone = data_store.getVariable<Set>("Set/ZoneLinear");

  auto &field_zone_to_mixelem     = data_store.getVariable<Field_Zone2MixElem>("zone_to_mixelem");
  auto &field_zone_to_num_mixelem = data_store.getVariable<Field_Zone2Int>("zone_to_num_mixelem");
  auto &field_mixelem_to_material = data_store.getVariable<Field_MixElem2Material>("mixelem_to_material");
  auto &field_mixelem_to_fraction = data_store.getVariable<Field_MixElem2Double>("mixelem_to_fraction");

  Field_Zone2Double *coef[3];
  for(int m = 0; m < 3; ++ m){
    coef[m] = &createField<Field_Zone2Double>(data_store, coef_name[m], al_v, set_zone);
    kConst(*coef[m], 0.0);
  }

  for(SdomId sdom_id : field_zone_to_mixelem.getWorkList()){
    int num_zones = set_zone.size(sdom_id);

    auto zone_to_mixelem     = field_zone_to_mixelem.getView(sdom_id);
    auto zone_to_num_mixelem = field_zone_to_num_mixelem.getView(sdom_id);
    auto mixelem_to_material = field_mixelem_to_material.getView(sdom_id);
    auto mixelem_to_fraction = field_mixelem_to_fraction.getView(sdom_id);

    auto c0 = coef[0]->getView(sdom_id);
    auto c1 = coef[1]->getView(sdom_id);
    auto c2 = coef[2]->getView(sdom_id);

#if defined(KRIPKE_USE_UMPIRE) && (defined(KRIPKE_USE_CUDA) || defined(KRIPKE_USE_HIP))
    if(coef[0]->getAllocationSpace() == Kripke::GPU){
      auto d_zone_to_mixelem     = field_zone_to_mixelem.getDeviceView(sdom_id);
      auto d_zone_to_num_mixelem = field_zone_to_num_mixelem.getDeviceView(sdom_id);
      auto d_mixelem_to_material = field_mixelem_to_material.getDeviceView(sdom_id);
      auto d_mixelem_to_fraction = field_mixelem_to_fraction.getDeviceView(sdom_id);
      auto d_c0 = coef[0]->getDeviceView(sdom_id);
      auto d_c1 = coef[1]->getDeviceView(sdom_id);
      auto d_c2 = coef[2]->getDeviceView(sdom_id);

      double sigt0 = sigt_material[0];
      double sigt1 = sigt_material[1];
      double sigt2 = sigt_material[2];

#if defined(KRIPKE_USE_CUDA)
      RAJA::forall<RAJA::cuda_exec<256>>(
#elif defined(KRIPKE_USE_HIP)
      RAJA::forall<RAJA::hip_exec<256>>(
#endif
        RAJA::TypedRangeSegment<Zone>(0, num_zones),
        KRIPKE_LAMBDA (Zone z){
          MixElem first = d_zone_to_mixelem(z);
          int n = d_zone_to_num_mixelem(z);
          for(int m = 0; m < n; ++ m){
            MixElem mixelem(*first + m);
            Material mat = d_mixelem_to_material(mixelem);
            double material_sigt = (*mat == 0) ? sigt0
                                 : ((*mat == 1) ? sigt1 : sigt2);
            double value = d_mixelem_to_fraction(mixelem) * material_sigt;
            if(*mat == 0){
              d_c0(z) += value;
            }
            else if(*mat == 1){
              d_c1(z) += value;
            }
            else{
              d_c2(z) += value;
            }
          }
        });
      continue;
    }
#endif

    for(Zone z{0}; z < num_zones; ++ z){
      MixElem mix_start = zone_to_mixelem(z);
      MixElem mix_stop  = mix_start + zone_to_num_mixelem(z);
      for(MixElem mix = mix_start; mix < mix_stop; ++ mix){
        Material mat = mixelem_to_material(mix);
        double value = mixelem_to_fraction(mix) * sigt_material[*mat];
        if(*mat == 0){
          c0(z) += value;
        }
        else if(*mat == 1){
          c1(z) += value;
        }
        else{
          c2(z) += value;
        }
      }
    }
  }
}


/**
 * Fused population + particle-balance reduction for one subdomain.
 *
 * The particle-count reduction (part_red and its per-subdomain fold into
 * part_ptr) is deliberately identical to PopulationSdom so the reported
 * particle count is bit-for-bit unchanged; the source and per-material
 * collision terms are accumulated in the same contiguous traversal, which is
 * what keeps the cost of enabling the balance edit to a small fraction of
 * the already-required population edit.
 */
struct PopulationBalanceSdom {

  static const std::string KernelName;

  template<typename AL>
  RAJA_INLINE
  void operator()(AL al,
                  Kripke::SdomId sdom_id,
                  Set const              &set_dir,
                  Set const              &set_group,
                  Set const              &set_zone,
                  Field_Flux             &field_psi,
                  Field_Flux             &field_rhs,
                  Field_Direction2Double &field_w,
                  Field_Zone2Double      &field_volume,
                  Field_Zone2Double      &field_coef0,
                  Field_Zone2Double      &field_coef1,
                  Field_Zone2Double      &field_coef2,
                  double                 *part_ptr,
                  double                 *source_ptr,
                  double                 *collision_ptr) const
  {
    using Policy = Kripke::Arch::Policy_Population<AL>;
    using ReducePolicy = typename Policy::ReducePolicy;
    using ExecPolicy = typename Policy::ExecPolicy;

    auto sdom_al = getSdomAL(al, sdom_id);

    int num_directions = set_dir.size(sdom_id);
    int num_groups     = set_group.size(sdom_id);
    int num_zones      = set_zone.size(sdom_id);

    auto psi    = sdom_al.getView(field_psi);
    auto rhs    = sdom_al.getView(field_rhs);
    auto w      = sdom_al.getView(field_w);
    auto volume = sdom_al.getView(field_volume);
    auto coef0  = sdom_al.getView(field_coef0);
    auto coef1  = sdom_al.getView(field_coef1);
    auto coef2  = sdom_al.getView(field_coef2);

    RAJA::ReduceSum<ReducePolicy, double> part_red(0.0);
    RAJA::ReduceSum<ReducePolicy, double> source_red(0.0);
    RAJA::ReduceSum<ReducePolicy, double> col0_red(0.0);
    RAJA::ReduceSum<ReducePolicy, double> col1_red(0.0);
    RAJA::ReduceSum<ReducePolicy, double> col2_red(0.0);

    RAJA::kernel<ExecPolicy>(
        camp::make_tuple(
            RAJA::TypedRangeSegment<Direction>(0, num_directions),
            RAJA::TypedRangeSegment<Group>(0, num_groups),
            RAJA::TypedRangeSegment<Zone>(0, num_zones) ),
        KRIPKE_LAMBDA (Direction d, Group g, Zone z) {

          double w_volume = w(d) * volume(z);
          double w_volume_psi = w_volume * psi(d, g, z);

          part_red   += w_volume_psi;
          source_red += w_volume * rhs(d, g, z);
          col0_red   += w_volume_psi * coef0(z);
          col1_red   += w_volume_psi * coef1(z);
          col2_red   += w_volume_psi * coef2(z);
        }
    );

    *part_ptr       += (double)part_red;
    *source_ptr     += (double)source_red;
    collision_ptr[0] += (double)col0_red;
    collision_ptr[1] += (double)col1_red;
    collision_ptr[2] += (double)col2_red;
  }

};

const std::string PopulationBalanceSdom::KernelName = "PopulationBalance";


/**
 * Particle count and particle balance edit for the most recent sweep,
 * evaluated in a single fused pass.
 *
 * The sweep solves, in every zone z, direction d and group g, the
 * diamond-difference equation
 *
 *   rhs + sum_dim a_dim * psi_in(dim) = (sigt_zonal + sum_dim a_dim) * psi,
 *   a_dim = 2*|Omega_dim| / dlen_dim,
 *
 * with the diamond relation psi_out(dim) = 2*psi - psi_in(dim). Rearranging
 * gives the exact per-cell discrete balance
 *
 *   w*V*(rhs - sigt_zonal*psi)
 *     = sum_dim w*|Omega_dim|*A_dim * (psi_out(dim) - psi_in(dim)),
 *
 * i.e. the net outward particle rate through the cell's six faces. Summed
 * over every cell, direction and group, every internal face appears once as
 * an outgoing face and once as an incoming face and cancels exactly; only
 * outflow across the problem boundary survives, which is the leakage. So
 *
 *   leakage = source - sum_material collision_material
 *
 * holds as an identity of the discretization actually solved, independently
 * of mesh/material alignment and of the quadrature set. The previous edit
 * re-derived leakage from the plane buffers using the direction-set's first
 * direction cosine for every direction (wrong for product quadratures) and
 * counted collisions without the material volume fractions (wrong for mixed
 * zones), giving order-one residuals on mixed meshes and ~1e-4 residuals on
 * aligned meshes with a real quadrature.
 *
 * The collision split uses the same volume-fraction-weighted material cross
 * sections that form sigt_zonal in the sweep, stored by createBalanceCoefs.
 */
double Kripke::Kernel::populationAndBalance(Kripke::Core::DataStore &data_store,
    double const *sigt_material, BalanceEdit &edit)
{
  KRIPKE_TIMER(data_store, Population);

  (void)sigt_material;

  ArchLayoutV al_v = data_store.getVariable<ArchLayout>("al").al_v;

  Set const &set_dir   = data_store.getVariable<Set>("Set/Direction");
  Set const &set_group = data_store.getVariable<Set>("Set/Group");
  Set const &set_zone  = data_store.getVariable<Set>("Set/Zone");

  auto &field_psi    = data_store.getVariable<Field_Flux>("psi");
  auto &field_rhs    = data_store.getVariable<Field_Flux>("rhs");
  auto &field_w      = data_store.getVariable<Field_Direction2Double>("quadrature/w");
  auto &field_volume = data_store.getVariable<Field_Zone2Double>("volume");

  auto &field_coef0 = data_store.getVariable<Field_Zone2Double>(coef_name[0]);
  auto &field_coef1 = data_store.getVariable<Field_Zone2Double>(coef_name[1]);
  auto &field_coef2 = data_store.getVariable<Field_Zone2Double>(coef_name[2]);

  double part = 0.0;
  double source = 0.0;
  double collision[3] = {0.0, 0.0, 0.0};

  for(Kripke::SdomId sdom_id : field_psi.getWorkList()){
    Kripke::dispatch(al_v, PopulationBalanceSdom{}, sdom_id,
                     set_dir, set_group, set_zone,
                     field_psi, field_rhs, field_w, field_volume,
                     field_coef0, field_coef1, field_coef2,
                     &part, &source, collision);
  }

  // Single reduction across ranks for all five scalars.
  double vals[5] = {part, source, collision[0], collision[1], collision[2]};
  auto const &comm = data_store.getVariable<Kripke::Core::Comm>("comm");
  comm.allReduceSumDouble(vals, 5);

  double total_collision = vals[2] + vals[3] + vals[4];

  edit.source       = vals[1];
  edit.collision[0] = vals[2];
  edit.collision[1] = vals[3];
  edit.collision[2] = vals[4];
  // Discrete identity: net outward face rate = emission - collision.
  edit.leakage      = vals[1] - total_collision;

  return vals[0];
}
