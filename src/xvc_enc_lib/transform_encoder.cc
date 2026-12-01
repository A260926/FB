/******************************************************************************
* Copyright (C) 2018, Divideon.
*
* This library is free software; you can redistribute it and/or
* modify it under the terms of the GNU Lesser General Public
* License as published by the Free Software Foundation; either
* version 2.1 of the License, or (at your option) any later version.
*
* This library is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
* Lesser General Public License for more details.
*
* You should have received a copy of the GNU Lesser General Public
* License along with this library; if not, write to the Free Software
* Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
*
* This library is also available under a commercial license.
* Please visit https://xvc.io/license/ for more information.
******************************************************************************/

#include "xvc_enc_lib/transform_encoder.h"

#include <limits>

#include "xvc_common_lib/joint_chroma.h"
#include "xvc_common_lib/restrictions.h"

namespace xvc {

TransformEncoder::TransformEncoder(const EncoderSimdFunctions &simd,
                                   int bitdepth, int num_components,
                                   const YuvPicture &orig_pic,
                                   const EncoderSettings &encoder_settings)
  : encoder_settings_(encoder_settings),
  min_pel_(0),
  max_pel_((1 << bitdepth) - 1),
  num_components_(num_components),
  cu_metric_(simd.sample_metric, bitdepth, encoder_settings_.structural_ssd ?
             MetricType::kStructuralSsd : MetricType::kSsd,
             encoder_settings_.structural_strength),
  inv_transform_(bitdepth),
  fwd_transform_(bitdepth),
  inv_quant_(),
  fwd_quant_(bitdepth, encoder_settings),
  temp_pred_({ { { constants::kMaxBlockSize, constants::kMaxBlockSize },
  { constants::kMaxBlockSize, constants::kMaxBlockSize },
  { constants::kMaxBlockSize, constants::kMaxBlockSize } } }),
  temp_resi_orig_(kBufferStride_, constants::kMaxBlockSize),
  temp_resi_(kBufferStride_, constants::kMaxBlockSize),
  temp_coeff_(kBufferStride_, constants::kMaxBlockSize) {
}

TransformEncoder::RdCost
TransformEncoder::CompressAndEvalTransform(CodingUnit *cu, YuvComponent comp,
                                           const Qp &qp,
                                           const SyntaxWriter &writer,
                                           const YuvPicture &orig_pic,
                                           TxSearchFlags search_flags,
                                           const Cost *prev_cost,
                                           Distortion *out_dist_zero,
                                           CuWriter *cu_writer,
                                           YuvPicture *rec_pic) {
  const auto get_transform_cost = [&](Distortion dist) {
    if (dist == std::numeric_limits<Distortion>::max()) {
      return RdCost{ std::numeric_limits<Cost>::max(), dist, dist };
    }
    Distortion dist_resi = dist;
    if (encoder_settings_.fast_inter_transform_dist &&
        !encoder_settings_.structural_ssd &&
        cu->IsInter() && cu->GetCbf(comp)) {
      // Set new distortion based on residual instead of reconstructed samples
      // TODO(PH) Consider removing this case (it only adds extra complexity)
      const int width = cu->GetWidth(comp);
      const int height = cu->GetHeight(comp);
      dist_resi = cu_metric_.CompareShort(qp, comp, width, height,
                                          temp_resi_orig_, temp_resi_);
    }
    RdoSyntaxWriter rdo_writer(writer, 0);
    if (cu->IsIntra() && util::IsLuma(comp)) {
      // TODO(PH) Consider remove this case (intra mode signaling is same)
      cu_writer->WriteComponent(*cu, comp, &rdo_writer);
    } else {
      cu_writer->WriteResidualDataRdoCbf(*cu, comp, &rdo_writer);
    }
    Bits bits = rdo_writer.GetNumWrittenBits();
    Cost cost = dist_resi + static_cast<Cost>(bits * qp.GetLambda() + 0.5);
    return RdCost{ cost, dist, dist_resi };
  };

  RdCost best_cost = { std::numeric_limits<Cost>::max(), 0 , 0 };
  if (prev_cost) {
    best_cost.cost = *prev_cost;
  }
  // best state is either applied (to rec_pic) or saved (best_cu_state_)
  bool best_is_applied = prev_cost != nullptr;

  // Evaluate default transform
  if ((search_flags & TxSearchFlags::kNormalTx) != TxSearchFlags::kNone) {
    if (best_is_applied) {
      best_is_applied = false;
      cu->SaveStateTo(&best_cu_state_, *rec_pic, comp);
    }
    cu->SetTransformSkip(comp, false);
    cu->SetTransformFromSelectIdx(comp, -1);
    Distortion dist_normal =
      TransformAndReconstruct(cu, comp, qp, writer, orig_pic, rec_pic);
    RdCost cost = get_transform_cost(dist_normal);
    if (cost < best_cost) {
      best_cost = cost;
      best_is_applied = true;
    }
  }

  // Evaluate cbf zero
  if ((search_flags & TxSearchFlags::kCbfZero) != TxSearchFlags::kNone) {
    Distortion dist_zero =
      cu_metric_.CompareSample(*cu, comp, orig_pic, GetPredBuffer(comp));
    if (out_dist_zero) {
      *out_dist_zero = dist_zero;
    }
    if (cu->GetCbf(comp)) {
      RdoSyntaxWriter zero_writer(writer, 0);
      if (!Restrictions::Get().disable_transform_cbf) {
        zero_writer.WriteCbf(*cu, comp, false);
      } else {
        // Slow method, perform full coeff writing of zero coefficients
        if (best_is_applied) {
          best_is_applied = false;
          cu->SaveStateTo(&best_cu_state_, *rec_pic, comp);
        }
        cu->SetRootCbf(true);
        cu->ClearCbf(comp);
        ReconstructZeroCbf(cu, comp, orig_pic, rec_pic);
        cu_writer->WriteResidualDataRdoCbf(*cu, comp, &zero_writer);
      }
      Bits bits_zero = zero_writer.GetNumWrittenBits();
      Cost cost = dist_zero +
        static_cast<Cost>(bits_zero * qp.GetLambda() + 0.5);
      if (cost < best_cost.cost) {
        cu->ClearCbf(comp);
        ReconstructZeroCbf(cu, comp, orig_pic, rec_pic);
        best_cost = { cost, dist_zero, dist_zero };
        best_is_applied = true;
      }
    }
  }

  // Evaluate transform skip
  if ((search_flags & TxSearchFlags::kTransformTskip) != TxSearchFlags::kNone &&
      cu->CanTransformSkip(comp) &&
      !Restrictions::Get().disable_ext2_transform_skip) {
    if (best_is_applied) {
      best_is_applied = false;
      cu->SaveStateTo(&best_cu_state_, *rec_pic, comp);
    }
    cu->SetTransformSkip(comp, true);
    cu->SetTransformFromSelectIdx(comp, -1);
    Distortion dist_txskip =
      TransformAndReconstruct(cu, comp, qp, writer, orig_pic, rec_pic);
    RdCost cost = get_transform_cost(dist_txskip);
    if (cost < best_cost) {
      best_cost = cost;
      best_is_applied = true;
    }
  }

  // Evaluate transform select
  bool best_has_coeff = best_is_applied ? cu->GetCbf(comp) :
    best_cu_state_.tx.cbf[static_cast<int>(comp)];
  int nbr_tx_select_idx = 0;
  if ((search_flags & TxSearchFlags::kTransformSelect) != TxSearchFlags::kNone
      && util::IsLuma(comp)
      && !Restrictions::Get().disable_ext2_transform_select) {
    nbr_tx_select_idx = constants::kMaxTransformSelectIdx;
  }
  if (encoder_settings_.fast_transform_select_eval &&
    (search_flags & TxSearchFlags::kCbfZero) != TxSearchFlags::kNone &&
      !best_has_coeff) {
    nbr_tx_select_idx = 0;
  }
  for (int tx_select = 0; tx_select < nbr_tx_select_idx; tx_select++) {
    if (best_is_applied) {
      best_is_applied = false;
      cu->SaveStateTo(&best_cu_state_, *rec_pic, comp);
    }
    cu->SetTransformSkip(comp, false);
    cu->SetTransformFromSelectIdx(comp, tx_select);
    Distortion dist =
      TransformAndReconstruct(cu, comp, qp, writer, orig_pic, rec_pic);
    RdCost cost = get_transform_cost(dist);
    if (cost < best_cost) {
      best_cost = cost;
      best_is_applied = true;
    }
  }

  if (!best_is_applied) {
    cu->LoadStateFrom(best_cu_state_, rec_pic, comp);
  }
  return{ best_cost.cost, best_cost.dist_reco, best_cost.dist_resi };
}

Distortion
TransformEncoder::TransformAndReconstruct(CodingUnit *cu, YuvComponent comp,
                                          const Qp & qp,
                                          const SyntaxWriter &syntax_writer,
                                          const YuvPicture &orig_pic,
                                          YuvPicture *rec_pic) {
  const int cu_x = cu->GetPosX(comp);
  const int cu_y = cu->GetPosY(comp);
  const int width = cu->GetWidth(comp);
  const int height = cu->GetHeight(comp);
  const bool skip_transform = cu->GetTransformSkip(comp);
  CoeffBuffer cu_coeff = cu->GetCoeff(comp);

  // Calculate residual
  auto orig_buffer = orig_pic.GetSampleBuffer(comp, cu_x, cu_y);
  SampleBuffer &pred_buffer = GetPredBuffer(comp);
  temp_resi_orig_.Subtract(width, height, orig_buffer, pred_buffer);

  // Transform
  if (!skip_transform) {
    fwd_transform_.Transform(*cu, comp, temp_resi_orig_, &temp_coeff_);
  } else {
    fwd_transform_.TransformSkip(width, height, temp_resi_orig_, &temp_coeff_);
  }

  // Quant
  int non_zero;
  if (encoder_settings_.rdo_quant) {
    non_zero =
      fwd_quant_.QuantRdo(*cu, comp, qp, cu->GetPicType(), syntax_writer,
                          temp_coeff_.GetDataPtr(), temp_coeff_.GetStride(),
                          cu_coeff.GetDataPtr(), cu_coeff.GetStride());
  } else {
    non_zero =
      fwd_quant_.QuantFast(*cu, comp, qp, cu->GetPicType(),
                           temp_coeff_.GetDataPtr(), temp_coeff_.GetStride(),
                           cu_coeff.GetDataPtr(), cu_coeff.GetStride());
  }
  cu->SetDcCoeffOnly(comp, non_zero == 1 && *cu_coeff.GetDataPtr());
  if (util::IsLuma(comp) && cu->GetTransformSelectIdx() > 0 &&
      cu->IsIntra() && non_zero < constants::kTransformSelectMinSigCoeffs) {
    // enforce transform select idx signaling invariant for intra
    return std::numeric_limits<Distortion>::max();
  }
  if (util::IsLuma(comp) && cu->HasTransformSelectIdx() &&
      cu->IsInter() && !non_zero) {
    // enforce transform select idx signaling invariant for inter
    return std::numeric_limits<Distortion>::max();
  }
  if (skip_transform && !non_zero) {
    // prevent transform skip without coefficients
    return std::numeric_limits<Distortion>::max();
  }
  bool cbf = non_zero != 0;
  if (!cbf && Restrictions::Get().disable_transform_cbf) {
    cu_coeff.ZeroOut(width, height);
    cbf = true;
  }
  cu->SetCbf(comp, cbf);

  SampleBuffer reco_buffer = rec_pic->GetSampleBuffer(comp, cu_x, cu_y);
  if (cbf) {
    // Dequant
    inv_quant_.Inverse(comp, qp, width, height, rec_pic->GetBitdepth(),
                       cu_coeff.GetDataPtr(), cu_coeff.GetStride(),
                       temp_coeff_.GetDataPtr(), temp_coeff_.GetStride());

    // Inv transform
    if (!skip_transform) {
      inv_transform_.Transform(*cu, comp, temp_coeff_, &temp_resi_);
    } else {
      inv_transform_.TransformSkip(width, height, temp_coeff_, &temp_resi_);
    }

    // Reconstruct
    reco_buffer.AddClip(width, height, pred_buffer, temp_resi_,
                        min_pel_, max_pel_);
  } else {
    reco_buffer.CopyFrom(width, height, pred_buffer);
  }

  return cu_metric_.CompareSample(*cu, comp, orig_pic, reco_buffer);
}

Bits TransformEncoder::GetCuBitsResidual(const CodingUnit &cu,
                                         const SyntaxWriter &bitstream_writer,
                                         CuWriter *cu_writer) {
  RdoSyntaxWriter rdo_writer(bitstream_writer, 0);
  for (int c = 0; c < num_components_; c++) {
    const YuvComponent comp = YuvComponent(c);
    cu_writer->WriteResidualDataRdoCbf(cu, comp, &rdo_writer);
  }
  return rdo_writer.GetNumWrittenBits();
}

Bits TransformEncoder::GetCuBitsFull(const CodingUnit &cu,
                                     const SyntaxWriter &bitstream_writer,
                                     CuWriter *cu_writer) {
  RdoSyntaxWriter rdo_writer(bitstream_writer, 0);
  for (int c = 0; c < num_components_; c++) {
    const YuvComponent comp = YuvComponent(c);
    cu_writer->WriteComponent(cu, comp, &rdo_writer);
  }
  return rdo_writer.GetNumWrittenBits();
}

uint64_t TransformEncoder::GetChromaSse(const CodingUnit &cu,
                                        const YuvPicture &orig_pic,
                                        const YuvPicture *rec_pic) const {
  uint64_t sse = 0;
  for (int c = static_cast<int>(YuvComponent::kU);
       c < num_components_; c++) {
    const YuvComponent comp = static_cast<YuvComponent>(c);
    const int width = cu.GetWidth(comp);
    const int height = cu.GetHeight(comp);
    SampleBufferConst orig = orig_pic.GetSampleBuffer(comp, cu.GetPosX(comp),
                                                      cu.GetPosY(comp));
    SampleBufferConst rec = rec_pic->GetSampleBuffer(comp, cu.GetPosX(comp),
                                                     cu.GetPosY(comp));
    const Sample *src = orig.GetDataPtr();
    const Sample *dst = rec.GetDataPtr();
    for (int y = 0; y < height; y++) {
      for (int x = 0; x < width; x++) {
        const int diff = static_cast<int>(src[x]) - static_cast<int>(dst[x]);
        sse += static_cast<uint64_t>(diff * diff);
      }
      src += orig.GetStride();
      dst += rec.GetStride();
    }
  }
  return sse;
}

Distortion TransformEncoder::GetChromaMetricDistortion(const CodingUnit &cu,
                                                       const YuvPicture &orig,
                                                       const YuvPicture *rec)
  const {
  Distortion dist = 0;
  for (int c = static_cast<int>(YuvComponent::kU);
       c < num_components_; c++) {
    const YuvComponent comp = static_cast<YuvComponent>(c);
    SampleBufferConst rec_buffer =
      rec->GetSampleBuffer(comp, cu.GetPosX(comp), cu.GetPosY(comp));
    dist += cu_metric_.CompareSample(cu, comp, orig, rec_buffer);
  }
  return dist;
}

bool TransformEncoder::EvaluateJointChroma(CodingUnit *cu, const Qp &qp,
                                           const SyntaxWriter &writer,
                                           const YuvPicture &orig_pic,
                                           CuWriter *cu_writer,
                                           YuvPicture *rec_pic,
                                           Distortion *out_dist_delta) {
  *out_dist_delta = 0;
  const YuvComponent comp_u = YuvComponent::kU;
  const YuvComponent comp_v = YuvComponent::kV;
  const int width = cu->GetWidth(comp_u);
  const int height = cu->GetHeight(comp_u);
  const int max_value = (1 << orig_pic.GetBitdepth()) - 1;
  const bool skip_u = cu->GetTransformSkip(comp_u);
  const bool skip_v = cu->GetTransformSkip(comp_v);

  // Joint chroma is only defined when U and V use the same transform
  // configuration. A zero cbf on one plane is allowed: the paired inverse
  // lifting then transfers the other plane's contribution to both.
  if (skip_u != skip_v) {
    return false;
  }

  // Snapshot the independent candidate (coeffs, cbf flags and reco samples).
  cu->SetJointChromaMode(false);
  CodingUnit::ResidualState independent_state;
  cu->SaveStateTo(&independent_state, *rec_pic);
  const Distortion independent_metric =
    GetChromaMetricDistortion(*cu, orig_pic, rec_pic);
  const uint64_t independent_sse = GetChromaSse(*cu, orig_pic, rec_pic);

  // Independent candidate bit cost, including an explicit zero mode bit.
  RdoSyntaxWriter independent_writer(writer, 0);
  independent_writer.WriteJointChromaMode(false);
  cu_writer->WriteResidualDataRdoCbf(*cu, comp_u, &independent_writer);
  cu_writer->WriteResidualDataRdoCbf(*cu, comp_v, &independent_writer);
  const Bits independent_bits = independent_writer.GetNumWrittenBits();

  // Dequantized coefficients for the lifting residuals.
  CoeffBufferStorage lift_coeff_u(kBufferStride_, constants::kMaxBlockSize);
  CoeffBufferStorage lift_coeff_v(kBufferStride_, constants::kMaxBlockSize);
  ResidualBufferStorage resi_a(kBufferStride_, constants::kMaxBlockSize);
  ResidualBufferStorage resi_b(kBufferStride_, constants::kMaxBlockSize);
  {
    SampleBufferConst orig_u = orig_pic.GetSampleBuffer(
      comp_u, cu->GetPosX(comp_u), cu->GetPosY(comp_u));
    SampleBufferConst orig_v = orig_pic.GetSampleBuffer(
      comp_v, cu->GetPosX(comp_v), cu->GetPosY(comp_v));
    const SampleBuffer &pred_u = GetPredBuffer(comp_u);
    const SampleBuffer &pred_v = GetPredBuffer(comp_v);
    temp_resi_orig_.Subtract(width, height, orig_u, pred_u);
    temp_resi_.Subtract(width, height, orig_v, pred_v);
    const Residual *ru = temp_resi_orig_.GetDataPtr();
    const Residual *rv = temp_resi_.GetDataPtr();
    Residual *ra = resi_a.GetDataPtr();
    Residual *rb = resi_b.GetDataPtr();
    for (int y = 0; y < height; y++) {
      for (int x = 0; x < width; x++) {
        int a, b;
        JointChromaForward(ru[x], rv[x], &a, &b);
        ra[x] = static_cast<Residual>(a);
        rb[x] = static_cast<Residual>(b);
      }
      ru += temp_resi_orig_.GetStride();
      rv += temp_resi_.GetStride();
      ra += resi_a.GetStride();
      rb += resi_b.GetStride();
    }
  }

  // Forward transform of the two lifting residuals using U and V settings.
  if (!skip_u) {
    fwd_transform_.Transform(*cu, comp_u, resi_a, &lift_coeff_u);
  } else {
    fwd_transform_.TransformSkip(width, height, resi_a, &lift_coeff_u);
  }
  if (!skip_v) {
    fwd_transform_.Transform(*cu, comp_v, resi_b, &lift_coeff_v);
  } else {
    fwd_transform_.TransformSkip(width, height, resi_b, &lift_coeff_v);
  }

  // Quantize into the CU coefficient storage.
  CoeffBuffer coeff_u = cu->GetCoeff(comp_u);
  CoeffBuffer coeff_v = cu->GetCoeff(comp_v);
  int non_zero_u;
  int non_zero_v;
  if (encoder_settings_.rdo_quant) {
    non_zero_u =
      fwd_quant_.QuantRdo(*cu, comp_u, qp, cu->GetPicType(), writer,
                          lift_coeff_u.GetDataPtr(), lift_coeff_u.GetStride(),
                          coeff_u.GetDataPtr(), coeff_u.GetStride());
    non_zero_v =
      fwd_quant_.QuantRdo(*cu, comp_v, qp, cu->GetPicType(), writer,
                          lift_coeff_v.GetDataPtr(), lift_coeff_v.GetStride(),
                          coeff_v.GetDataPtr(), coeff_v.GetStride());
  } else {
    non_zero_u =
      fwd_quant_.QuantFast(*cu, comp_u, qp, cu->GetPicType(),
                           lift_coeff_u.GetDataPtr(), lift_coeff_u.GetStride(),
                           coeff_u.GetDataPtr(), coeff_u.GetStride());
    non_zero_v =
      fwd_quant_.QuantFast(*cu, comp_v, qp, cu->GetPicType(),
                           lift_coeff_v.GetDataPtr(), lift_coeff_v.GetStride(),
                           coeff_v.GetDataPtr(), coeff_v.GetStride());
  }
  const bool cbf_u = non_zero_u != 0;
  const bool cbf_v = non_zero_v != 0;
  // A zero-cbf plane does not signal transform skip, so the decoder infers
  // false. Normalize the encoder transform state to the same value. When one
  // coded plane is empty its inverse transform output is zero, but the paired
  // inverse lifting still transfers the other plane's contribution into it
  // (see JointChromaReconstructPair).
  if (!cbf_u) {
    cu->SetTransformSkip(comp_u, false);
  }
  if (!cbf_v) {
    cu->SetTransformSkip(comp_v, false);
  }
  const bool eff_skip_u = cu->GetTransformSkip(comp_u);
  const bool eff_skip_v = cu->GetTransformSkip(comp_v);
  // If both coded planes are empty the joint candidate carries no residual at
  // all and cannot improve on the independent candidate.
  if (!cbf_u && !cbf_v) {
    cu->LoadStateFrom(independent_state, rec_pic);
    cu->SetJointChromaMode(false);
    return false;
  }

  cu->SetDcCoeffOnly(comp_u, non_zero_u == 1 && *coeff_u.GetDataPtr());
  cu->SetDcCoeffOnly(comp_v, non_zero_v == 1 && *coeff_v.GetDataPtr());
  cu->SetCbf(comp_u, cbf_u);
  cu->SetCbf(comp_v, cbf_v);
  cu->SetJointChromaMode(true);

  // Inverse quant/transform and paired inverse lifting.
  ResidualBufferStorage inv_a(kBufferStride_, constants::kMaxBlockSize);
  ResidualBufferStorage inv_b(kBufferStride_, constants::kMaxBlockSize);
  if (cbf_u) {
    inv_quant_.Inverse(comp_u, qp, width, height, rec_pic->GetBitdepth(),
                       coeff_u.GetDataPtr(), coeff_u.GetStride(),
                       temp_coeff_.GetDataPtr(), temp_coeff_.GetStride());
    if (!eff_skip_u) {
      inv_transform_.Transform(*cu, comp_u, temp_coeff_, &resi_a);
    } else {
      inv_transform_.TransformSkip(width, height, temp_coeff_, &resi_a);
    }
  } else {
    resi_a.ZeroOut(width, height);
  }
  if (cbf_v) {
    inv_quant_.Inverse(comp_v, qp, width, height, rec_pic->GetBitdepth(),
                       coeff_v.GetDataPtr(), coeff_v.GetStride(),
                       temp_coeff_.GetDataPtr(), temp_coeff_.GetStride());
    if (!eff_skip_v) {
      inv_transform_.Transform(*cu, comp_v, temp_coeff_, &resi_b);
    } else {
      inv_transform_.TransformSkip(width, height, temp_coeff_, &resi_b);
    }
  } else {
    resi_b.ZeroOut(width, height);
  }

  {
    SampleBuffer reco_u = rec_pic->GetSampleBuffer(comp_u,
                                                   cu->GetPosX(comp_u),
                                                   cu->GetPosY(comp_u));
    SampleBuffer reco_v = rec_pic->GetSampleBuffer(comp_v,
                                                   cu->GetPosX(comp_v),
                                                   cu->GetPosY(comp_v));
    const SampleBuffer &pred_u = GetPredBuffer(comp_u);
    const SampleBuffer &pred_v = GetPredBuffer(comp_v);
    const Residual *ra = resi_a.GetDataPtr();
    const Residual *rb = resi_b.GetDataPtr();
    const Sample *pu = pred_u.GetDataPtr();
    const Sample *pv = pred_v.GetDataPtr();
    Sample *ru = reco_u.GetDataPtr();
    Sample *rv = reco_v.GetDataPtr();
    for (int y = 0; y < height; y++) {
      for (int x = 0; x < width; x++) {
        int u, v;
        JointChromaReconstructPair(ra[x], rb[x], pu[x], pv[x], max_value,
                                   &u, &v);
        ru[x] = static_cast<Sample>(u);
        rv[x] = static_cast<Sample>(v);
      }
      ra += resi_a.GetStride();
      rb += resi_b.GetStride();
      pu += pred_u.GetStride();
      pv += pred_v.GetStride();
      ru += reco_u.GetStride();
      rv += reco_v.GetStride();
    }
  }

  const uint64_t joint_sse = GetChromaSse(*cu, orig_pic, rec_pic);
  RdoSyntaxWriter joint_writer(writer, 0);
  joint_writer.WriteJointChromaMode(true);
  cu_writer->WriteResidualDataRdoCbf(*cu, comp_u, &joint_writer);
  cu_writer->WriteResidualDataRdoCbf(*cu, comp_v, &joint_writer);
  const Bits joint_bits = joint_writer.GetNumWrittenBits();

  JointChromaCost independent_cost;
  independent_cost.distortion = independent_sse;
  independent_cost.bits = independent_bits;
  independent_cost.lambda = qp.GetLambda();
  JointChromaCost joint_cost;
  joint_cost.distortion = joint_sse;
  joint_cost.bits = joint_bits;
  joint_cost.lambda = qp.GetLambda();
  if (JointChromaSelectMode(independent_cost, joint_cost)) {
    // Joint state is already applied to the CU and reconstruction picture.
    *out_dist_delta = GetChromaMetricDistortion(*cu, orig_pic, rec_pic) -
      independent_metric;
    cu->SetJointChromaMode(true);
    return true;
  }

  // Joint lost (or tied): atomically restore the independent candidate so
  // that no half-committed U/V state remains.
  cu->LoadStateFrom(independent_state, rec_pic);
  cu->SetJointChromaMode(false);
  return false;
}

void TransformEncoder::ReconstructZeroCbf(CodingUnit *cu, YuvComponent comp,
                                          const YuvPicture &orig_pic,
                                          YuvPicture *rec_pic) {
  const int cu_x = cu->GetPosX(comp);
  const int cu_y = cu->GetPosY(comp);
  const int width = cu->GetWidth(comp);
  const int height = cu->GetHeight(comp);
  const SampleBuffer &pred_buffer = GetPredBuffer(comp);
  SampleBuffer reco_buffer = rec_pic->GetSampleBuffer(comp, cu_x, cu_y);
  reco_buffer.CopyFrom(width, height, pred_buffer);
}

}   // namespace xvc
