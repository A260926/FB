//
// Copyright (c) 2014-26, Lawrence Livermore National Security, LLC
// and Kripke project contributors. See the Kripke/COPYRIGHT file for details.
//
// SPDX-License-Identifier: (BSD-3-Clause)
//

#include <Kripke/Kernel.h>

#include <Kripke.h>
#include <Kripke/Core/Comm.h>
#include <Kripke/Core/PartitionSpace.h>
#include <Kripke/Timing.h>
#include <Kripke/VarTypes.h>

#include <vector>

using namespace Kripke;
using namespace Kripke::Core;

/**
 * Precompute the per-zone, per-material collision weights
 *
 *   mat_weight[m](z) = fraction(m, z) * sigt_m
 *
 * from the painted mixture information and the material total cross
 * sections.  The sweep's zonal cross section is the sum of these weights,
 * sigt_zonal(g,z) = sum_m mat_weight[m](z).  Keeping the material split in
 * these three zone fields lets the balance accumulation inside the sweep
 * kernel update the three material collision totals with three simple
 * FMAs per cell instead of walking the per-zone mixture list inside the
 * latency-sensitive sweep loop.
 */
void Kripke::Kernel::prepareBalanceWeights(Kripke::Core::DataStore &data_store,
    double const *sigt_material)
{
  ArchLayoutV al_v = data_store.getVariable<ArchLayout>("al").al_v;

  Set const &set_zone_linear = data_store.getVariable<Set>("Set/ZoneLinear");

  auto &field_weight0 = createField<Field_Zone2Double>(
      data_store, "balance/matweight0", al_v, set_zone_linear);
  auto &field_weight1 = createField<Field_Zone2Double>(
      data_store, "balance/matweight1", al_v, set_zone_linear);
  auto &field_weight2 = createField<Field_Zone2Double>(
      data_store, "balance/matweight2", al_v, set_zone_linear);

  auto &field_zone_to_mixelem     = data_store.getVariable<Field_Zone2MixElem>("zone_to_mixelem");
  auto &field_zone_to_num_mixelem = data_store.getVariable<Field_Zone2Int>("zone_to_num_mixelem");
  auto &field_mixelem_to_material = data_store.getVariable<Field_MixElem2Material>("mixelem_to_material");
  auto &field_mixelem_to_fraction = data_store.getVariable<Field_MixElem2Double>("mixelem_to_fraction");

  for(SdomId sdom_id : field_weight0.getWorkList()){

    int num_zones = set_zone_linear.size(sdom_id);

    auto weight0 = field_weight0.getView(sdom_id);
    auto weight1 = field_weight1.getView(sdom_id);
    auto weight2 = field_weight2.getView(sdom_id);

    auto zone_to_mixelem     = field_zone_to_mixelem.getView(sdom_id);
    auto zone_to_num_mixelem = field_zone_to_num_mixelem.getView(sdom_id);
    auto mixelem_to_material = field_mixelem_to_material.getView(sdom_id);
    auto mixelem_to_fraction = field_mixelem_to_fraction.getView(sdom_id);

    RAJA::forall<RAJA::seq_exec>(
      RAJA::TypedRangeSegment<Zone>(0, num_zones),
      [=](Zone z){
        double w[3] = {0.0, 0.0, 0.0};
        MixElem mix_start = zone_to_mixelem(z);
        MixElem mix_stop  = mix_start + zone_to_num_mixelem(z);
        for(MixElem mix = mix_start; mix < mix_stop; ++ mix){
          Material mat = mixelem_to_material(mix);
          w[*mat] += mixelem_to_fraction(mix) * sigt_material[*mat];
        }
        weight0(z) = w[0];
        weight1(z) = w[1];
        weight2(z) = w[2];
      }
    );
  }
}

/**
 * Boundary-leakage edit for the most recent sweep.
 *
 * After the sweep, the i/j/k plane buffers of a subdomain hold its terminal
 * outgoing face values along the octant's traversal.  A dimension contributes
 * to the problem-boundary leakage exactly when the subdomain has no downwind
 * neighbor in that dimension (downwind == -1).  Every quadrature direction
 * uses its own cosine magnitude (a direction set shares one octant/sign but
 * the polar cosines differ between quadrature points).
 */
static double computeBoundaryLeakage(Kripke::Core::DataStore &data_store,
    SdomId sdom_id)
{
  Set const &set_dir   = data_store.getVariable<Set>("Set/Direction");
  Set const &set_group = data_store.getVariable<Set>("Set/Group");
  Set const &set_zonei = data_store.getVariable<Set>("Set/ZoneI");
  Set const &set_zonej = data_store.getVariable<Set>("Set/ZoneJ");
  Set const &set_zonek = data_store.getVariable<Set>("Set/ZoneK");

  auto &field_w      = data_store.getVariable<Field_Direction2Double>("quadrature/w");
  auto &field_xcos   = data_store.getVariable<Field_Direction2Double>("quadrature/xcos");
  auto &field_ycos   = data_store.getVariable<Field_Direction2Double>("quadrature/ycos");
  auto &field_zcos   = data_store.getVariable<Field_Direction2Double>("quadrature/zcos");
  auto &field_dx     = data_store.getVariable<Field_ZoneI2Double>("dx");
  auto &field_dy     = data_store.getVariable<Field_ZoneJ2Double>("dy");
  auto &field_dz     = data_store.getVariable<Field_ZoneK2Double>("dz");
  auto &field_iplane = data_store.getVariable<Field_IPlane>("i_plane");
  auto &field_jplane = data_store.getVariable<Field_JPlane>("j_plane");
  auto &field_kplane = data_store.getVariable<Field_KPlane>("k_plane");
  auto &field_downwind = data_store.getVariable<Field_Adjacency>("downwind");

  int num_directions = set_dir.size(sdom_id);
  int num_groups     = set_group.size(sdom_id);
  int local_imax     = set_zonei.size(sdom_id);
  int local_jmax     = set_zonej.size(sdom_id);
  int local_kmax     = set_zonek.size(sdom_id);

  auto w    = field_w.getView(sdom_id);
  auto xcos = field_xcos.getView(sdom_id);
  auto ycos = field_ycos.getView(sdom_id);
  auto zcos = field_zcos.getView(sdom_id);
  auto dx   = field_dx.getView(sdom_id);
  auto dy   = field_dy.getView(sdom_id);
  auto dz   = field_dz.getView(sdom_id);

  auto psi_i = field_iplane.getView(sdom_id);
  auto psi_j = field_jplane.getView(sdom_id);
  auto psi_k = field_kplane.getView(sdom_id);

  auto downwind = field_downwind.getView(sdom_id);

  double leakage = 0.0;

  for(Direction d{0}; d < num_directions; ++ d){
    for(Group g{0}; g < num_groups; ++ g){

      if(downwind(Dimension{0}) == -1){
        for(ZoneK k{0}; k < local_kmax; ++ k){
          for(ZoneJ j{0}; j < local_jmax; ++ j){
            leakage += w(d) * xcos(d) * dy(j) * dz(k) * psi_i(d, g, j, k);
          }
        }
      }

      if(downwind(Dimension{1}) == -1){
        for(ZoneK k{0}; k < local_kmax; ++ k){
          for(ZoneI i{0}; i < local_imax; ++ i){
            leakage += w(d) * ycos(d) * dx(i) * dz(k) * psi_j(d, g, i, k);
          }
        }
      }

      if(downwind(Dimension{2}) == -1){
        for(ZoneJ j{0}; j < local_jmax; ++ j){
          for(ZoneI i{0}; i < local_imax; ++ i){
            leakage += w(d) * zcos(d) * dx(i) * dy(j) * psi_k(d, g, i, j);
          }
        }
      }
    }
  }

  return leakage;
}

/**
 * Particle balance edit finalization.
 *
 * The source and collision-by-material contributions are accumulated
 * directly inside the sweep kernels (see SweepSubdomain.cpp); the boundary
 * leakage is summed from the completed plane buffers here.  The local
 * subdomain edits are then summed and the five totals are reduced across
 * MPI ranks.
 *
 * For the full upwind sweep these quantities satisfy the discrete
 * conservation identity
 *   source = collision[0] + collision[1] + collision[2] + leakage
 * to floating-point roundoff.
 */
void Kripke::Kernel::balance(Kripke::Core::DataStore &data_store,
    std::vector<BalanceEdit> &sdom_balance, BalanceEdit &edit)
{
  // Add the boundary leakage for every local PQR subdomain.
  auto &field_iplane = data_store.getVariable<Field_IPlane>("i_plane");
  for(SdomId sdom_id : field_iplane.getWorkList()){
    sdom_balance[*sdom_id].leakage += computeBoundaryLeakage(data_store, sdom_id);
  }

  double vals[5] = {0.0, 0.0, 0.0, 0.0, 0.0};

  for(BalanceEdit const &sdom_edit : sdom_balance){
    vals[0] += sdom_edit.source;
    vals[1] += sdom_edit.collision[0];
    vals[2] += sdom_edit.collision[1];
    vals[3] += sdom_edit.collision[2];
    vals[4] += sdom_edit.leakage;
  }

  // Reduce across ranks
  auto const &comm = data_store.getVariable<Kripke::Core::Comm>("comm");
  comm.allReduceSumDouble(vals, 5);

  edit.source       = vals[0];
  edit.collision[0] = vals[1];
  edit.collision[1] = vals[2];
  edit.collision[2] = vals[3];
  edit.leakage      = vals[4];
}
