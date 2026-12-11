//
// Copyright (c) 2014-26, Lawrence Livermore National Security, LLC
// and Kripke project contributors. See the Kripke/COPYRIGHT file for details.
//
// SPDX-License-Identifier: (BSD-3-Clause)
//

#include <Kripke/Kernel.h>

#include <Kripke.h>
#include <Kripke/Core/Comm.h>
#include <Kripke/Timing.h>
#include <Kripke/VarTypes.h>

using namespace Kripke;
using namespace Kripke::Core;

namespace {
  // The L/L+ normalization gives, for the scalar moment (nm = 0),
  //   sum_d w(d) * flux(d,g,z) = 4*pi * moment(0,g,z).
  // rhs is built from phi_out by LPlusTimes, so the source angular sum is
  // 4*pi * phi_out(0) without a direction-dimension traversal.
  constexpr double FOUR_PI = 4.0 * M_PI;
}

/**
 * Build the per-zone balance coefficient fields
 *   coef_m(z) = fraction(m,z) * sigt_m
 * from the mesh painting data.  These let the population kernel accumulate
 * the per-material collision rates with three FMAs instead of a mixed-element
 * lookup inside the hot loop.
 */
void Kripke::Kernel::buildBalanceCoefficients(Kripke::Core::DataStore &data_store,
    double const sigt_material[3])
{
  ArchLayoutV al_v = data_store.getVariable<ArchLayout>("al").al_v;

  Set const &set_zone = data_store.getVariable<Set>("Set/Zone");
  Set const &set_zone_linear = data_store.getVariable<Set>("Set/ZoneLinear");

  auto &field_coef0 = createField<Field_Zone2Double>(
      data_store, "balance/coef0", al_v, set_zone_linear);
  auto &field_coef1 = createField<Field_Zone2Double>(
      data_store, "balance/coef1", al_v, set_zone_linear);
  auto &field_coef2 = createField<Field_Zone2Double>(
      data_store, "balance/coef2", al_v, set_zone_linear);
  Kripke::Kernel::kConst(field_coef0, 0.0);
  Kripke::Kernel::kConst(field_coef1, 0.0);
  Kripke::Kernel::kConst(field_coef2, 0.0);

  auto &field_zone_to_mixelem     = data_store.getVariable<Field_Zone2MixElem>("zone_to_mixelem");
  auto &field_zone_to_num_mixelem = data_store.getVariable<Field_Zone2Int>("zone_to_num_mixelem");
  auto &field_mixelem_to_material = data_store.getVariable<Field_MixElem2Material>("mixelem_to_material");
  auto &field_mixelem_to_fraction = data_store.getVariable<Field_MixElem2Double>("mixelem_to_fraction");

  for(SdomId sdom_id : field_coef0.getWorkList()){
    int num_zones = set_zone.size(sdom_id);

    auto coef0 = field_coef0.getView(sdom_id);
    auto coef1 = field_coef1.getView(sdom_id);
    auto coef2 = field_coef2.getView(sdom_id);
    auto zone_to_mixelem     = field_zone_to_mixelem.getView(sdom_id);
    auto zone_to_num_mixelem = field_zone_to_num_mixelem.getView(sdom_id);
    auto mixelem_to_material = field_mixelem_to_material.getView(sdom_id);
    auto mixelem_to_fraction = field_mixelem_to_fraction.getView(sdom_id);

    for(Zone z{0};z < num_zones;++ z){
      MixElem mix_start = zone_to_mixelem(z);
      int num_mix = zone_to_num_mixelem(z);
      for(int off = 0;off < num_mix;++ off){
        MixElem mix(*mix_start + off);
        Material mat = mixelem_to_material(mix);
        double value = mixelem_to_fraction(mix) * sigt_material[*mat];
        if(*mat == 0){
          coef0(z) = value;
        }
        else if(*mat == 1){
          coef1(z) = value;
        }
        else{
          coef2(z) = value;
        }
      }
    }
  }
}

/**
 * Particle balance edit for the most recent sweep.
 *
 *   source    = sum_{d,g,z} w(d) * vol(z) * rhs(d,g,z)
 *             = 4*pi * sum_{g,z} vol(z) * phi_out(0,g,z)
 *   collision = per-material rates, accumulated inside population() from the
 *               post-sweep psi using the fraction*sigt coefficient fields
 *   leakage   = sum over outflow faces on the problem boundary of
 *               w(d) * |Omega_d . n| * area * psi_face(d,g)
 *
 * Leakage uses each direction's own direction cosine and the outgoing plane
 * buffers.  Together with the fraction-corrected collision rates, the
 * diamond-difference sweep satisfies
 *
 *   source = sum(collision) + leakage
 *
 * to floating point roundoff for any mesh/material alignment and any
 * quadrature set.
 */
void Kripke::Kernel::balance(Kripke::Core::DataStore &data_store,
    double const collision[3], BalanceEdit &edit)
{
  Set const &set_dir   = data_store.getVariable<Set>("Set/Direction");
  Set const &set_group = data_store.getVariable<Set>("Set/Group");
  Set const &set_zone  = data_store.getVariable<Set>("Set/Zone");
  Set const &set_zonei = data_store.getVariable<Set>("Set/ZoneI");
  Set const &set_zonej = data_store.getVariable<Set>("Set/ZoneJ");
  Set const &set_zonek = data_store.getVariable<Set>("Set/ZoneK");

  auto &field_phi_out = data_store.getVariable<Field_Moments>("phi_out");
  auto &field_w       = data_store.getVariable<Field_Direction2Double>("quadrature/w");
  auto &field_xcos    = data_store.getVariable<Field_Direction2Double>("quadrature/xcos");
  auto &field_ycos    = data_store.getVariable<Field_Direction2Double>("quadrature/ycos");
  auto &field_zcos    = data_store.getVariable<Field_Direction2Double>("quadrature/zcos");
  auto &field_volume  = data_store.getVariable<Field_Zone2Double>("volume");
  auto &field_dx      = data_store.getVariable<Field_ZoneI2Double>("dx");
  auto &field_dy      = data_store.getVariable<Field_ZoneJ2Double>("dy");
  auto &field_dz      = data_store.getVariable<Field_ZoneK2Double>("dz");

  auto &field_iplane   = data_store.getVariable<Field_IPlane>("i_plane");
  auto &field_jplane   = data_store.getVariable<Field_JPlane>("j_plane");
  auto &field_kplane   = data_store.getVariable<Field_KPlane>("k_plane");
  auto &field_downwind = data_store.getVariable<Field_Adjacency>("downwind");

  double source = 0.0;
  double leakage = 0.0;
  Moment scalar{0};

  // Source from the scalar source moment: group*zone work, no direction loop.
  for(SdomId sdom_id : field_phi_out.getWorkList()){

    int num_groups = set_group.size(sdom_id);
    int num_zones  = set_zone.size(sdom_id);

    auto phi_out = field_phi_out.getView(sdom_id);
    auto volume  = field_volume.getView(sdom_id);

    for(Group g{0};g < num_groups;++ g){
      for(Zone z{0};z < num_zones;++ z){
        source += FOUR_PI * volume(z) * phi_out(scalar, g, z);
      }
    }
  }

  // Leakage through the problem boundary: after the sweep, the plane
  // buffers of a subdomain hold its outgoing face values.
  for(SdomId sdom_id : field_iplane.getWorkList()){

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

    for(Direction d{0};d < num_directions;++ d){
      for(Group g{0};g < num_groups;++ g){

        if(downwind(Dimension{0}) == -1){
          double w_mu = w(d) * xcos(d);
          for(ZoneK k{0};k < local_kmax;++ k){
            for(ZoneJ j{0};j < local_jmax;++ j){
              leakage += w_mu * dy(j) * dz(k) * psi_i(d,g,j,k);
            }
          }
        }

        if(downwind(Dimension{1}) == -1){
          double w_eta = w(d) * ycos(d);
          for(ZoneK k{0};k < local_kmax;++ k){
            for(ZoneI i{0};i < local_imax;++ i){
              leakage += w_eta * dx(i) * dz(k) * psi_j(d,g,i,k);
            }
          }
        }

        if(downwind(Dimension{2}) == -1){
          double w_xi = w(d) * zcos(d);
          for(ZoneJ j{0};j < local_jmax;++ j){
            for(ZoneI i{0};i < local_imax;++ i){
              leakage += w_xi * dx(i) * dy(j) * psi_k(d,g,i,j);
            }
          }
        }
      }
    }
  }

  // Reduce across ranks
  double vals[5] = {source, collision[0], collision[1], collision[2], leakage};
  auto const &comm = data_store.getVariable<Kripke::Core::Comm>("comm");
  comm.allReduceSumDouble(vals, 5);

  edit.source       = vals[0];
  edit.collision[0] = vals[1];
  edit.collision[1] = vals[2];
  edit.collision[2] = vals[3];
  edit.leakage      = vals[4];
}
