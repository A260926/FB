//
// Copyright (c) 2014-26, Lawrence Livermore National Security, LLC
// and Kripke project contributors. See the Kripke/COPYRIGHT file for details.
//
// SPDX-License-Identifier: (BSD-3-Clause)
//

#include <Kripke/Kernel.h>

#include <Kripke.h>
#include <Kripke/Arch/SweepSubdomains.h>
#include <Kripke/Arch/Population.h>
#include <Kripke/Timing.h>
#include <Kripke/VarTypes.h>

#include <type_traits>

using namespace Kripke;
using namespace Kripke::Core;



struct SweepSdom {

  static const std::string KernelName;

  template<typename AL>
  RAJA_INLINE
  void operator()(AL al, Kripke::Core::DataStore &data_store,
                  Kripke::SdomId              sdom_id,
                  Kripke::Kernel::BalanceEdit *balance,
                  double const               * /*balance_sigt*/) const
  {

    using ExecPolicy = typename Kripke::Arch::Policy_SweepSubdomains<AL>::ExecPolicy;
    using ReducePolicy = typename Kripke::Arch::Policy_Population<AL>::ReducePolicy;

    auto sdom_al = getSdomAL(al, sdom_id);

    int num_directions = data_store.getVariable<Set>("Set/Direction").size(sdom_id);
    int num_groups = data_store.getVariable<Set>("Set/Group").size(sdom_id);
    int local_imax = data_store.getVariable<Set>("Set/ZoneI").size(sdom_id);
    int local_jmax = data_store.getVariable<Set>("Set/ZoneJ").size(sdom_id);
    int local_kmax = data_store.getVariable<Set>("Set/ZoneK").size(sdom_id);

    auto xcos = sdom_al.getView(data_store.getVariable<Field_Direction2Double>("quadrature/xcos"));
    auto ycos = sdom_al.getView(data_store.getVariable<Field_Direction2Double>("quadrature/ycos"));
    auto zcos = sdom_al.getView(data_store.getVariable<Field_Direction2Double>("quadrature/zcos"));
    auto view_id = data_store.getVariable<Field_Direction2Int>("quadrature/id").getView(sdom_id);
    auto view_jd = data_store.getVariable<Field_Direction2Int>("quadrature/jd").getView(sdom_id);
    auto view_kd = data_store.getVariable<Field_Direction2Int>("quadrature/kd").getView(sdom_id);

    auto dx = sdom_al.getView(data_store.getVariable<Field_ZoneI2Double>("dx"));
    auto dy = sdom_al.getView(data_store.getVariable<Field_ZoneJ2Double>("dy"));
    auto dz = sdom_al.getView(data_store.getVariable<Field_ZoneK2Double>("dz"));

    auto sigt = sdom_al.getView(data_store.getVariable<Kripke::Field_SigmaTZonal>("sigt_zonal"));
    auto psi = sdom_al.getView(data_store.getVariable<Kripke::Field_Flux>("psi"));
    auto rhs = sdom_al.getView(data_store.getVariable<Kripke::Field_Flux>("rhs"));

    auto psi_lf = sdom_al.getView(data_store.getVariable<Field_IPlane>("i_plane"));
    auto psi_fr = sdom_al.getView(data_store.getVariable<Field_JPlane>("j_plane"));
    auto psi_bo = sdom_al.getView(data_store.getVariable<Field_KPlane>("k_plane"));

    // Assumption: all directions in this sdom have same mesh traversal

    Direction d0{0};
    int id = view_id(d0);
    int jd = view_jd(d0);
    int kd = view_kd(d0);

    ZoneI start_i((id>0) ? 0 : local_imax-1);
    ZoneJ start_j((jd>0) ? 0 : local_jmax-1);
    ZoneK start_k((kd>0) ? 0 : local_kmax-1);

    ZoneI end_i((id>0) ? local_imax : -1);
    ZoneJ end_j((jd>0) ? local_jmax : -1);
    ZoneK end_k((kd>0) ? local_kmax : -1);

    auto zone_layout = data_store.getVariable<ProductSet<3>>("Set/Zone").getLayout(sdom_id);

    auto segments = camp::make_tuple(
        RAJA::TypedRangeSegment<Direction>(0, num_directions),
        RAJA::TypedRangeSegment<Group>(0, num_groups),
        RAJA::TypedRangeStrideSegment<ZoneK>(*start_k, *end_k, kd),
        RAJA::TypedRangeStrideSegment<ZoneJ>(*start_j, *end_j, jd),
        RAJA::TypedRangeStrideSegment<ZoneI>(*start_i, *end_i, id)
    );

    /*
     * No balance edit requested: run the unchanged sweep kernel so the
     * transport arithmetic (and hence every reported solver quantity) is
     * exactly the same as the balance-free run.
     */
    if(balance == nullptr){
      RAJA::kernel<ExecPolicy>(
          segments,
          KRIPKE_LAMBDA (Direction d, Group g, ZoneK k, ZoneJ j, ZoneI i) {

              double xcos_dxi = 2.0 * xcos(d) / dx(i);
              double ycos_dyj = 2.0 * ycos(d) / dy(j);
              double zcos_dzk = 2.0 * zcos(d) / dz(k);

              Zone z(zone_layout(*k, *j, *i));

              /* Calculate new zonal flux */
              double psi_d_g_z = (rhs(d,g,z)
                  + psi_lf(d, g, j, k) * xcos_dxi
                  + psi_fr(d, g, i, k) * ycos_dyj
                  + psi_bo(d, g, i, j) * zcos_dzk)
                  / (xcos_dxi + ycos_dyj + zcos_dzk + sigt(g, z));

              psi(d, g, z) = psi_d_g_z;

              /* Apply diamond-difference relationships */
              psi_lf(d, g, j, k) = 2.0 * psi_d_g_z - psi_lf(d, g, j, k);
              psi_fr(d, g, i, k) = 2.0 * psi_d_g_z - psi_fr(d, g, i, k);
              psi_bo(d, g, i, j) = 2.0 * psi_d_g_z - psi_bo(d, g, i, j);

          }
      );
      return;
    }

    /*
     * Balance-enabled sweep.  The transport update is byte-for-byte the same
     * as above; the only additions are a few accumulations of values already
     * live in this cell:
     *   source      += w(d) * V(z) * rhs(d,g,z)
     *   collision m += w(d) * V(z) * psi(d,g,z) * mat_weight_m(z)
     * where mat_weight_m(z) = fraction(m,z) * sigt_m was precomputed.
     * Boundary leakage is summed afterwards from the completed plane buffers
     * in Kernel::balance, so the hot sweep loop carries no face-boundary
     * branches.
     */
    auto w      = sdom_al.getView(data_store.getVariable<Field_Direction2Double>("quadrature/w"));
    auto volume = sdom_al.getView(data_store.getVariable<Field_Zone2Double>("volume"));
    auto mat_weight0 = sdom_al.getView(data_store.getVariable<Field_Zone2Double>("balance/matweight0"));
    auto mat_weight1 = sdom_al.getView(data_store.getVariable<Field_Zone2Double>("balance/matweight1"));
    auto mat_weight2 = sdom_al.getView(data_store.getVariable<Field_Zone2Double>("balance/matweight2"));

    if constexpr(std::is_same_v<typename AL::arch_t, ArchT_Sequential>){

      // The sequential policy runs this kernel single-threaded; plain
      // per-subdomain accumulators are race-free and keep the hot loop free
      // of reducer bookkeeping.
      double acc_source = 0.0;
      double acc_collision0 = 0.0;
      double acc_collision1 = 0.0;
      double acc_collision2 = 0.0;

      RAJA::kernel<ExecPolicy>(
          segments,
          [&] (Direction d, Group g, ZoneK k, ZoneJ j, ZoneI i) {

              double xcos_dxi = 2.0 * xcos(d) / dx(i);
              double ycos_dyj = 2.0 * ycos(d) / dy(j);
              double zcos_dzk = 2.0 * zcos(d) / dz(k);

              Zone z(zone_layout(*k, *j, *i));

              double psi_d_g_z = (rhs(d,g,z)
                  + psi_lf(d, g, j, k) * xcos_dxi
                  + psi_fr(d, g, i, k) * ycos_dyj
                  + psi_bo(d, g, i, j) * zcos_dzk)
                  / (xcos_dxi + ycos_dyj + zcos_dzk + sigt(g, z));

              psi(d, g, z) = psi_d_g_z;

              psi_lf(d, g, j, k) = 2.0 * psi_d_g_z - psi_lf(d, g, j, k);
              psi_fr(d, g, i, k) = 2.0 * psi_d_g_z - psi_fr(d, g, i, k);
              psi_bo(d, g, i, j) = 2.0 * psi_d_g_z - psi_bo(d, g, i, j);

              double w_volume = w(d) * volume(z);
              acc_source += w_volume * rhs(d, g, z);
              double w_psi_volume = w_volume * psi_d_g_z;
              acc_collision0 += w_psi_volume * mat_weight0(z);
              acc_collision1 += w_psi_volume * mat_weight1(z);
              acc_collision2 += w_psi_volume * mat_weight2(z);
          }
      );

      balance->source       += acc_source;
      balance->collision[0] += acc_collision0;
      balance->collision[1] += acc_collision1;
      balance->collision[2] += acc_collision2;
    }
    else {

      // Parallel (OpenMP/CUDA/HIP) policies: use RAJA reductions.
      RAJA::ReduceSum<ReducePolicy, double> red_source(0.0);
      RAJA::ReduceSum<ReducePolicy, double> red_collision0(0.0);
      RAJA::ReduceSum<ReducePolicy, double> red_collision1(0.0);
      RAJA::ReduceSum<ReducePolicy, double> red_collision2(0.0);

      RAJA::kernel<ExecPolicy>(
          segments,
          KRIPKE_LAMBDA (Direction d, Group g, ZoneK k, ZoneJ j, ZoneI i) {

              double xcos_dxi = 2.0 * xcos(d) / dx(i);
              double ycos_dyj = 2.0 * ycos(d) / dy(j);
              double zcos_dzk = 2.0 * zcos(d) / dz(k);

              Zone z(zone_layout(*k, *j, *i));

              double psi_d_g_z = (rhs(d,g,z)
                  + psi_lf(d, g, j, k) * xcos_dxi
                  + psi_fr(d, g, i, k) * ycos_dyj
                  + psi_bo(d, g, i, j) * zcos_dzk)
                  / (xcos_dxi + ycos_dyj + zcos_dzk + sigt(g, z));

              psi(d, g, z) = psi_d_g_z;

              psi_lf(d, g, j, k) = 2.0 * psi_d_g_z - psi_lf(d, g, j, k);
              psi_fr(d, g, i, k) = 2.0 * psi_d_g_z - psi_fr(d, g, i, k);
              psi_bo(d, g, i, j) = 2.0 * psi_d_g_z - psi_bo(d, g, i, j);

              double w_volume = w(d) * volume(z);
              red_source += w_volume * rhs(d, g, z);
              double w_psi_volume = w_volume * psi_d_g_z;
              red_collision0 += w_psi_volume * mat_weight0(z);
              red_collision1 += w_psi_volume * mat_weight1(z);
              red_collision2 += w_psi_volume * mat_weight2(z);
          }
      );

#if defined(KRIPKE_USE_CUDA)
      RAJA::synchronize<RAJA::cuda_synchronize>();
#elif defined(KRIPKE_USE_HIP)
      RAJA::synchronize<RAJA::hip_synchronize>();
#endif

      balance->source       += static_cast<double>(red_source);
      balance->collision[0] += static_cast<double>(red_collision0);
      balance->collision[1] += static_cast<double>(red_collision1);
      balance->collision[2] += static_cast<double>(red_collision2);
    }
  }
};

const std::string SweepSdom::KernelName = "sweepSubdomain";

void Kripke::Kernel::sweepSubdomain(Kripke::Core::DataStore &data_store,
    Kripke::SdomId sdom_id, BalanceEdit *balance, double const *balance_sigt)
{
  KRIPKE_TIMER(data_store, SweepSubdomain);

  ArchLayoutV al_v = data_store.getVariable<ArchLayout>("al").al_v;

  Kripke::dispatch(al_v, SweepSdom{}, data_store, sdom_id, balance, balance_sigt);

}
