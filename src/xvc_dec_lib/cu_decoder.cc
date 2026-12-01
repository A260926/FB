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
  temp_coeff_(kBufferStride_, constants::kMaxBlockSize) {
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
    if (cu->GetJointChromaMode() && pic_data_.GetJointChroma()) {
      // Luma (if part of this CU) is reconstructed independently, then both
      // chroma planes together from the paired lifting coefficients.
      if (util::IsLuma(pic_data_.GetComponents(cu->GetCuTree())[0])) {
        DecompressComponent(cu, YuvComponent::kY, cu->GetQp());
      }
      DecompressJointChroma(cu);
      return;
    }
    for (YuvComponent comp : pic_data_.GetComponents(cu->GetCuTree())) {
      DecompressComponent(cu, comp, cu->GetQp());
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
  PredictComponent(cu, comp, &pred_buffer);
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

void CuDecoder::DecompressJointChroma(CodingUnit *cu) {
  const YuvComponent comp_u = YuvComponent::kU;
  const YuvComponent comp_v = YuvComponent::kV;
  const Qp &qp = cu->GetQp();
  const int width = cu->GetWidth(comp_u);
  const int height = cu->GetHeight(comp_u);
  const int bitdepth = decoded_pic_.GetBitdepth();
  const int max_value = (1 << bitdepth) - 1;
  // Predict both chroma planes from the same prediction state used by the
  // encoder. Any luma plane of this CU has already been reconstructed.
  SampleBuffer pred_u = temp_pred_;
  SampleBufferStorage pred_v_storage(constants::kMaxBlockSize,
                                     constants::kMaxBlockSize);
  SampleBuffer pred_v = pred_v_storage;
  PredictComponent(cu, comp_u, &pred_u);
  PredictComponent(cu, comp_v, &pred_v);

  // Dequant and inverse transform the two lifting signals.
  ResidualBufferStorage resi_a(kBufferStride_, constants::kMaxBlockSize);
  ResidualBufferStorage resi_b(kBufferStride_, constants::kMaxBlockSize);
  if (cu->GetCbf(comp_u)) {
    CoeffBuffer coeff_u = cu->GetCoeff(comp_u);
    quantize_.Inverse(comp_u, qp, width, height, bitdepth,
                      coeff_u.GetDataPtr(), coeff_u.GetStride(),
                      temp_coeff_.GetDataPtr(), temp_coeff_.GetStride());
    if (!cu->GetTransformSkip(comp_u)) {
      inv_transform_.Transform(*cu, comp_u, temp_coeff_, &resi_a);
    } else {
      inv_transform_.TransformSkip(width, height, temp_coeff_, &resi_a);
    }
  } else {
    resi_a.ZeroOut(width, height);
  }
  if (cu->GetCbf(comp_v)) {
    CoeffBuffer coeff_v = cu->GetCoeff(comp_v);
    quantize_.Inverse(comp_v, qp, width, height, bitdepth,
                      coeff_v.GetDataPtr(), coeff_v.GetStride(),
                      temp_coeff_.GetDataPtr(), temp_coeff_.GetStride());
    if (!cu->GetTransformSkip(comp_v)) {
      inv_transform_.Transform(*cu, comp_v, temp_coeff_, &resi_b);
    } else {
      inv_transform_.TransformSkip(width, height, temp_coeff_, &resi_b);
    }
  } else {
    resi_b.ZeroOut(width, height);
  }

  // Paired inverse lifting, prediction add and sample clipping.
  SampleBuffer rec_u = decoded_pic_.GetSampleBuffer(comp_u, cu->GetPosX(comp_u),
                                                    cu->GetPosY(comp_u));
  SampleBuffer rec_v = decoded_pic_.GetSampleBuffer(comp_v, cu->GetPosX(comp_v),
                                                    cu->GetPosY(comp_v));
  const Residual *ra = resi_a.GetDataPtr();
  const Residual *rb = resi_b.GetDataPtr();
  const Sample *pu = pred_u.GetDataPtr();
  const Sample *pv = pred_v.GetDataPtr();
  Sample *ru = rec_u.GetDataPtr();
  Sample *rv = rec_v.GetDataPtr();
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
    ru += rec_u.GetStride();
    rv += rec_v.GetStride();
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

void CuDecoder::PredictIntra(const CodingUnit &cu, YuvComponent comp,
                             SampleBuffer *pred_buffer) {  const IntraMode intra_mode = cu.GetIntraMode(comp);
  IntraPrediction::RefState ref_state;
  intra_pred_.FillReferenceState(cu, comp, decoded_pic_, &ref_state);
  intra_pred_.Predict(intra_mode, cu, comp, ref_state, decoded_pic_,
                      pred_buffer);
}

}   // namespace xvc
