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

/**
 * Particle balance edit for the most recent sweep.
 *
 *   source    = sum_{d,g,z} w(d) * vol(z) * rhs(d,g,z)
 *   collision = sum_{d,g,z} w(d) * vol(z) * sigt(g,z) * psi(d,g,z),
 *               broken down by material
 *   leakage   = sum over outflow faces on the problem boundary of
 *               w(d) * |Omega_d . n| * area * psi_face(d,g)
 *
 * For the full upwind sweep these should satisfy
 *   source = sum(collision) + leakage
 */
void Kripke::Kernel::balance(Kripke::Core::DataStore &data_store,
    double const *sigt_material, BalanceEdit &edit)
{
  Set const &set_dir   = data_store.getVariable<Set>("Set/Direction");
  Set const &set_group = data_store.getVariable<Set>("Set/Group");
  Set const &set_zone  = data_store.getVariable<Set>("Set/Zone");
  Set const &set_zonei = data_store.getVariable<Set>("Set/ZoneI");
  Set const &set_zonej = data_store.getVariable<Set>("Set/ZoneJ");
  Set const &set_zonek = data_store.getVariable<Set>("Set/ZoneK");

  auto &field_psi    = data_store.getVariable<Field_Flux>("psi");
  auto &field_rhs    = data_store.getVariable<Field_Flux>("rhs");
  auto &field_w      = data_store.getVariable<Field_Direction2Double>("quadrature/w");
  auto &field_xcos   = data_store.getVariable<Field_Direction2Double>("quadrature/xcos");
  auto &field_ycos   = data_store.getVariable<Field_Direction2Double>("quadrature/ycos");
  auto &field_zcos   = data_store.getVariable<Field_Direction2Double>("quadrature/zcos");
  auto &field_volume = data_store.getVariable<Field_Zone2Double>("volume");
  auto &field_dx     = data_store.getVariable<Field_ZoneI2Double>("dx");
  auto &field_dy     = data_store.getVariable<Field_ZoneJ2Double>("dy");
  auto &field_dz     = data_store.getVariable<Field_ZoneK2Double>("dz");

  auto &field_zone_to_mixelem     = data_store.getVariable<Field_Zone2MixElem>("zone_to_mixelem");
  auto &field_zone_to_num_mixelem = data_store.getVariable<Field_Zone2Int>("zone_to_num_mixelem");
  auto &field_mixelem_to_material = data_store.getVariable<Field_MixElem2Material>("mixelem_to_material");

  auto &field_iplane   = data_store.getVariable<Field_IPlane>("i_plane");
  auto &field_jplane   = data_store.getVariable<Field_JPlane>("j_plane");
  auto &field_kplane   = data_store.getVariable<Field_KPlane>("k_plane");
  auto &field_downwind = data_store.getVariable<Field_Adjacency>("downwind");

  double source = 0.0;
  double collision[3] = {0.0, 0.0, 0.0};
  double leakage = 0.0;

  for(SdomId sdom_id : field_psi.getWorkList()){

    int num_directions = set_dir.size(sdom_id);
    int num_groups     = set_group.size(sdom_id);
    int num_zones      = set_zone.size(sdom_id);

    auto psi    = field_psi.getView(sdom_id);
    auto rhs    = field_rhs.getView(sdom_id);
    auto w      = field_w.getView(sdom_id);
    auto volume = field_volume.getView(sdom_id);

    auto zone_to_mixelem     = field_zone_to_mixelem.getView(sdom_id);
    auto zone_to_num_mixelem = field_zone_to_num_mixelem.getView(sdom_id);
    auto mixelem_to_material = field_mixelem_to_material.getView(sdom_id);

    // Emission density integrated over phase space
    for(Direction d{0};d < num_directions;++ d){
      for(Group g{0};g < num_groups;++ g){
        for(Zone z{0};z < num_zones;++ z){
          source += w(d) * volume(z) * rhs(d,g,z);
        }
      }
    }

    // Collision rate, resolved by material
    for(Direction d{0};d < num_directions;++ d){
      for(Group g{0};g < num_groups;++ g){
        for(Zone z{0};z < num_zones;++ z){
          double wpsi_v = w(d) * psi(d,g,z) * volume(z);
          MixElem mix_start = zone_to_mixelem(z);
          MixElem mix_stop  = mix_start + zone_to_num_mixelem(z);
          for(MixElem mix = mix_start;mix < mix_stop;++ mix){
            Material mat = mixelem_to_material(mix);
            collision[*mat] += sigt_material[*mat] * wpsi_v;
          }
        }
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

    // all directions in a direction set share one octant
    Direction d0{0};

    for(Direction d{0};d < num_directions;++ d){
      for(Group g{0};g < num_groups;++ g){

        if(downwind(Dimension{0}) == -1){
          for(ZoneK k{0};k < local_kmax;++ k){
            for(ZoneJ j{0};j < local_jmax;++ j){
              leakage += w(d) * xcos(d0) * dy(j) * dz(k) * psi_i(d,g,j,k);
            }
          }
        }

        if(downwind(Dimension{1}) == -1){
          for(ZoneK k{0};k < local_kmax;++ k){
            for(ZoneI i{0};i < local_imax;++ i){
              leakage += w(d) * ycos(d0) * dx(i) * dz(k) * psi_j(d,g,i,k);
            }
          }
        }

        if(downwind(Dimension{2}) == -1){
          for(ZoneJ j{0};j < local_jmax;++ j){
            for(ZoneI i{0};i < local_imax;++ i){
              leakage += w(d) * zcos(d0) * dx(i) * dy(j) * psi_k(d,g,i,j);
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
