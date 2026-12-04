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

#include "xvc_dec_lib/cu_decoder.h"

#include <cassert>

#include "xvc_common_lib/joint_chroma.h"
#include "xvc_common_lib/restrictions.h"
#include "xvc_common_lib/utils.h"

namespace xvc {

CuDecoder::CuDecoder(const SimdFunctions &simd, YuvPicture *decoded_pic,
                     PictureData *pic_data)
  : min_pel_(0),
  max_pel_((1 << decoded_pic->GetBitdepth()) - 1),
  decoded_pic_(*decoded_pic),
  pic_data_(*pic_data),
  inter_pred_(simd.inter_prediction, *decoded_pic, decoded_pic->GetBitdepth()),
  intra_pred_(decoded_pic->GetBitdepth()),
  inv_transform_(decoded_pic->GetBitdepth()),
  quantize_(),
  cu_reader_(pic_data, intra_pred_),
  temp_pred_(kBufferStride_, constants::kMaxBlockSize),
  temp_resi_(kBufferStride_, constants::kMaxBlockSize),
  temp_coeff_(kBufferStride_, constants::kMaxBlockSize),
  joint_pred_u_(kBufferStride_, constants::kMaxBlockSize),
  joint_pred_v_(kBufferStride_, constants::kMaxBlockSize),
  joint_resi_a_(kBufferStride_, constants::kMaxBlockSize),
  joint_resi_b_(kBufferStride_, constants::kMaxBlockSize) {
}

void CuDecoder::DecodeCtu(int rsaddr, SyntaxReader *reader) {
  ReadCtu(rsaddr, reader);

  CodingUnit *ctu = pic_data_.GetCtu(CuTree::Primary, rsaddr);
  pic_data_.ClearMarkCuInPic(ctu);
  DecompressCu(ctu);
  if (pic_data_.HasSecondaryCuTree()) {
    CodingUnit *ctu2 = pic_data_.GetCtu(CuTree::Secondary, rsaddr);
    pic_data_.ClearMarkCuInPic(ctu2);
    DecompressCu(ctu2);
  }
}

void CuDecoder::ReadCtu(int rsaddr, SyntaxReader * reader) {
  CodingUnit *ctu = pic_data_.GetCtu(CuTree::Primary, rsaddr);
  bool read_delta_qp = cu_reader_.ReadCtu(ctu, reader);
  if (pic_data_.HasSecondaryCuTree()) {
    CodingUnit *ctu2 = pic_data_.GetCtu(CuTree::Secondary, rsaddr);
    read_delta_qp |= cu_reader_.ReadCtu(ctu2, reader);
  }
  int qp = pic_data_.GetPicQp()->GetQpRaw(YuvComponent::kY);
  if (pic_data_.GetAdaptiveQp() > 0 && read_delta_qp) {
    int predicted_qp = ctu->GetPredictedQp();
    qp = reader->ReadQp(predicted_qp, qp, pic_data_.GetAdaptiveQp());
  } else if (pic_data_.GetAdaptiveQp() == 2) {
    qp = ctu->GetPredictedQp();
  }
  ctu->SetQp(qp);
  if (pic_data_.HasSecondaryCuTree()) {
    CodingUnit *ctu2 = pic_data_.GetCtu(CuTree::Secondary, rsaddr);
    ctu2->SetQp(qp);
  }
  if (Restrictions::Get().disable_ext_implicit_last_ctu) {
    if (reader->ReadEndOfSlice()) {
      assert(0);
    }
  }
}

void CuDecoder::DecompressCu(CodingUnit *cu) {
  if (cu->GetSplit() != SplitType::kNone) {
    for (CodingUnit *sub_cu : cu->GetSubCu()) {
      if (sub_cu) {
        sub_cu->SetQp(cu->GetQp(YuvComponent::kY));
        DecompressCu(sub_cu);
      }
    }
  } else {
    pic_data_.MarkUsedInPic(cu);
    const std::vector<YuvComponent> &components =
      pic_data_.GetComponents(cu->GetCuTree());
    bool has_u = false;
    bool has_v = false;
    bool has_y = false;
    for (YuvComponent comp : components) {
      has_y |= comp == YuvComponent::kY;
      has_u |= comp == YuvComponent::kU;
      has_v |= comp == YuvComponent::kV;
    }
    if (cu->GetJointChromaMode() && has_u && has_v) {
      // Joint chroma pair: luma is reconstructed independently first (when
      // present in this CU tree), then U/V share one inverse lifting step.
      if (has_y) {
        DecompressComponent(cu, YuvComponent::kY, cu->GetQp());
      }
      DecompressJointChromaPair(cu, cu->GetQp());
    } else {
      for (YuvComponent comp : components) {
        DecompressComponent(cu, comp, cu->GetQp());
      }
    }
  }
}

void CuDecoder::PredictComponent(CodingUnit *cu, YuvComponent comp,
                                 SampleBuffer *pred_buffer) {
  if (cu->IsIntra()) {
    PredictIntra(*cu, comp, pred_buffer);
  } else {
    inter_pred_.CalculateMV(cu);
    inter_pred_.MotionCompensation(*cu, comp, pred_buffer);
  }
}

void CuDecoder::InversePlaneResidual(CodingUnit *cu, YuvComponent comp,
                                    const Qp &qp,
                                    ResidualBuffer *out_resi) {
  const int width = cu->GetWidth(comp);
  const int height = cu->GetHeight(comp);
  CoeffBuffer cu_coeff_buf = cu->GetCoeff(comp);
  quantize_.Inverse(comp, qp, width, height, decoded_pic_.GetBitdepth(),
                    cu_coeff_buf.GetDataPtr(), cu_coeff_buf.GetStride(),
                    temp_coeff_.GetDataPtr(), temp_coeff_.GetStride());

  // Inverse transform. The output residual stays in the signed transform
  // domain; no sample-range clipping is applied here.
  if (!cu->GetTransformSkip(comp)) {
    inv_transform_.Transform(*cu, comp, temp_coeff_, out_resi);
  } else {
    inv_transform_.TransformSkip(width, height, temp_coeff_, out_resi);
  }
}

void CuDecoder::DecompressJointChromaPair(CodingUnit *cu, const Qp &qp) {
  const YuvComponent u = YuvComponent::kU;
  const YuvComponent v = YuvComponent::kV;
  const int width = cu->GetWidth(u);
  const int height = cu->GetHeight(u);

  // Both candidates decode from the same prediction samples.
  PredictComponent(cu, u, &joint_pred_u_);
  PredictComponent(cu, v, &joint_pred_v_);

  // A is coded with the original U transform/QP and B with the original V
  // transform/QP; the quantized inverse-transform results are the lifted
  // residuals a_hat and b_hat.
  InversePlaneResidual(cu, u, qp, &joint_resi_a_);
  InversePlaneResidual(cu, v, qp, &joint_resi_b_);

  SampleBuffer dec_u = decoded_pic_.GetSampleBuffer(u, cu->GetPosX(u),
                                                   cu->GetPosY(u));
  SampleBuffer dec_v = decoded_pic_.GetSampleBuffer(v, cu->GetPosX(v),
                                                   cu->GetPosY(v));
  const ptrdiff_t pred_stride_u = joint_pred_u_.GetStride();
  const ptrdiff_t pred_stride_v = joint_pred_v_.GetStride();
  const ptrdiff_t resi_stride_a = joint_resi_a_.GetStride();
  const ptrdiff_t resi_stride_b = joint_resi_b_.GetStride();
  for (int y = 0; y < height; y++) {
    const Residual *a_row =
      joint_resi_a_.GetDataPtr() + y * resi_stride_a;
    const Residual *b_row =
      joint_resi_b_.GetDataPtr() + y * resi_stride_b;
    const Sample *pred_u_row =
      joint_pred_u_.GetDataPtr() + y * pred_stride_u;
    const Sample *pred_v_row =
      joint_pred_v_.GetDataPtr() + y * pred_stride_v;
    Sample *dec_u_row = dec_u.GetDataPtr() + y * dec_u.GetStride();
    Sample *dec_v_row = dec_v.GetDataPtr() + y * dec_v.GetStride();
    for (int x = 0; x < width; x++) {
      int u_residual = 0;
      int v_residual = 0;
      // Shared integer core, floor division towards negative infinity.
      JointChromaInverse(static_cast<int>(a_row[x]),
                         static_cast<int>(b_row[x]),
                         &u_residual, &v_residual);
      // Only the final reconstructed samples are clipped to the range.
      dec_u_row[x] = util::Clip3<Sample>(
        static_cast<int>(pred_u_row[x]) + u_residual, min_pel_, max_pel_);
      dec_v_row[x] = util::Clip3<Sample>(
        static_cast<int>(pred_v_row[x]) + v_residual, min_pel_, max_pel_);
    }
  }
}

void CuDecoder::DecompressComponent(CodingUnit *cu, YuvComponent comp,
                                    const Qp &qp) {
  int cu_x = cu->GetPosX(comp);
  int cu_y = cu->GetPosY(comp);
  int width = cu->GetWidth(comp);
  int height = cu->GetHeight(comp);
  bool cbf = cu->GetCbf(comp);
  SampleBuffer dec_buffer = decoded_pic_.GetSampleBuffer(comp, cu_x, cu_y);
  SampleBuffer &pred_buffer = cbf ? temp_pred_ : dec_buffer;

  // Predict
  if (cu->IsIntra()) {
    PredictIntra(*cu, comp, &pred_buffer);
  } else {
    inter_pred_.CalculateMV(cu);
    inter_pred_.MotionCompensation(*cu, comp, &pred_buffer);
  }
  if (!cbf) {
    return;
  }

  // Dequant
  CoeffBuffer cu_coeff_buf = cu->GetCoeff(comp);
  quantize_.Inverse(comp, qp, width, height, decoded_pic_.GetBitdepth(),
                    cu_coeff_buf.GetDataPtr(), cu_coeff_buf.GetStride(),
                    temp_coeff_.GetDataPtr(), temp_coeff_.GetStride());

  // Inverse transform
  if (!cu->GetTransformSkip(comp)) {
    inv_transform_.Transform(*cu, comp, temp_coeff_, &temp_resi_);
  } else {
    inv_transform_.TransformSkip(width, height, temp_coeff_, &temp_resi_);
  }

  // Reconstruct
  dec_buffer.AddClip(width, height, temp_pred_, temp_resi_, min_pel_, max_pel_);
}

void CuDecoder::PredictIntra(const CodingUnit &cu, YuvComponent comp,
                             SampleBuffer *pred_buffer) {
  const IntraMode intra_mode = cu.GetIntraMode(comp);
  IntraPrediction::RefState ref_state;
  intra_pred_.FillReferenceState(cu, comp, decoded_pic_, &ref_state);
  intra_pred_.Predict(intra_mode, cu, comp, ref_state, decoded_pic_,
                      pred_buffer);
}

}   // namespace xvc
