/*!
 * \copy
 *     Copyright (c) 2024, Cisco Systems
 *     All rights reserved.
 *
 *     Redistribution and use in source and binary forms, with or without
 *     modification, are permitted provided that the following conditions
 *     are met:
 *
 *        * Redistributions of source code must retain the above copyright
 *          notice, this list of conditions and the following disclaimer.
 *
 *        * Redistributions in binary form must reproduce the above copyright
 *          notice, this list of conditions and the following disclaimer in
 *          the documentation and/or other materials provided with the
 *          distribution.
 *
 *     THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 *     "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 *     LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 *     FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 *     COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 *     INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 *     BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 *     LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 *     CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 *     LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 *     ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *     POSSIBILITY OF SUCH DAMAGE.
 *
 *
 * \file    scaling_lists.cpp
 *
 * \brief   Example: encode then decode a short I/P sequence with custom
 *          H.264 scaling lists, writing the Annex-B stream to a file.
 *
 *************************************************************************************
 */

#include <cstdio>
#include <cstring>
#include <vector>

#include "codec_api.h"
#include "codec_app_def.h"
#include "codec_def.h"

namespace {

const int kWidth = 64;
const int kHeight = 64;
const int kFrames = 12;
const int kQp = 24;

void FillSource (SSourcePicture& sPic, std::vector<unsigned char>& rBuf, int iFrame) {
  rBuf.resize (kWidth * kHeight * 3 / 2);
  // deterministic, textured content so every macroblock carries some detail
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      rBuf[y * kWidth + x] = static_cast<unsigned char> ((x * 7 + y * 13 + iFrame * 29) & 255);
    }
  }
  for (int i = 0; i < kWidth * kHeight / 4; ++i) {
    rBuf[kWidth * kHeight + i] = static_cast<unsigned char> ((i * 11 + iFrame * 17) & 255);
    rBuf[kWidth * kHeight + kWidth * kHeight / 4 + i] =
      static_cast<unsigned char> ((i * 23 + iFrame * 5) & 255);
  }
  memset (&sPic, 0, sizeof (sPic));
  sPic.iPicWidth = kWidth;
  sPic.iPicHeight = kHeight;
  sPic.iColorFormat = videoFormatI420;
  sPic.iStride[0] = kWidth;
  sPic.iStride[1] = sPic.iStride[2] = kWidth / 2;
  sPic.pData[0] = rBuf.data();
  sPic.pData[1] = rBuf.data() + kWidth * kHeight;
  sPic.pData[2] = rBuf.data() + kWidth * kHeight + kWidth * kHeight / 4;
  sPic.uiTimeStamp = static_cast<unsigned int> (iFrame * 40);
}

void BuildScalingLists (unsigned char pLists[6][16]) {
  // six distinct, non-uniform 4x4 lists, entries strictly within [1,255]
  for (int iList = 0; iList < 6; ++iList) {
    for (int i = 0; i < 16; ++i) {
      pLists[iList][i] = static_cast<unsigned char> (6 + ((iList * 31 + i * 13) % 90));
    }
  }
}

void AppendBitstream (const SFrameBSInfo& rInfo, std::vector<unsigned char>& rOut) {
  for (int iLayer = 0; iLayer < rInfo.iLayerNum; ++iLayer) {
    const SLayerBSInfo& rLayer = rInfo.sLayerInfo[iLayer];
    int iTotal = 0;
    for (int k = 0; k < rLayer.iNalCount; ++k)
      iTotal += rLayer.pNalLengthInByte[k];
    rOut.insert (rOut.end(), rLayer.pBsBuf, rLayer.pBsBuf + iTotal);
  }
}

} // namespace

int main (int argc, char** argv) {
  const char* pOutPath = (argc > 1) ? argv[1] : "scaling_lists.264";

  ISVCEncoder* pEncoder = NULL;
  if (WelsCreateSVCEncoder (&pEncoder) != 0 || pEncoder == NULL) {
    std::fprintf (stderr, "failed to create encoder\n");
    return 1;
  }
  int iQuiet = WELS_LOG_QUIET;
  pEncoder->SetOption (ENCODER_OPTION_TRACE_LEVEL, &iQuiet);

  SEncParamExt sParam;
  memset (&sParam, 0, sizeof (sParam));
  sParam.iUsageType = CAMERA_VIDEO_REAL_TIME;
  sParam.iPicWidth = kWidth;
  sParam.iPicHeight = kHeight;
  sParam.fMaxFrameRate = 25.0f;
  sParam.iRCMode = RC_OFF_MODE;                 // fixed QP
  sParam.iTemporalLayerNum = 1;
  sParam.iSpatialLayerNum = 1;
  sParam.uiIntraPeriod = 16;
  sParam.iNumRefFrame = 1;
  sParam.bEnableFrameSkip = false;
  sParam.iMultipleThreadIdc = 1;
  sParam.bEnableDenoise = false;
  sParam.iEntropyCodingModeFlag = 1;           // CABAC

  SSpatialLayerConfig& rLayer = sParam.sSpatialLayers[0];
  rLayer.uiProfileIdc = PRO_HIGH;
  rLayer.iVideoWidth = kWidth;
  rLayer.iVideoHeight = kHeight;
  rLayer.fFrameRate = 25.0f;
  rLayer.iDLayerQp = kQp;

  sParam.bEnableScalingLists = true;
  BuildScalingLists (sParam.uiScalingLists4x4);

  if (pEncoder->InitializeExt (&sParam) != cmResultSuccess) {
    std::fprintf (stderr, "encoder initialization rejected the scaling list configuration\n");
    WelsDestroySVCEncoder (pEncoder);
    return 1;
  }

  ISVCDecoder* pDecoder = NULL;
  if (WelsCreateDecoder (&pDecoder) != 0 || pDecoder == NULL) {
    std::fprintf (stderr, "failed to create decoder\n");
    pEncoder->Uninitialize();
    WelsDestroySVCEncoder (pEncoder);
    return 1;
  }
  SDecodingParam sDecParam;
  memset (&sDecParam, 0, sizeof (sDecParam));
  sDecParam.sVideoProperty.eVideoBsType = VIDEO_BITSTREAM_AVC;
  sDecParam.eEcActiveIdc = ERROR_CON_DISABLE;
  pDecoder->Initialize (&sDecParam);
  pDecoder->SetOption (DECODER_OPTION_TRACE_LEVEL, &iQuiet);

  FILE* pFile = std::fopen (pOutPath, "wb");
  if (pFile == NULL) {
    std::fprintf (stderr, "cannot open %s for writing\n", pOutPath);
    pDecoder->Uninitialize();
    WelsDestroyDecoder (pDecoder);
    pEncoder->Uninitialize();
    WelsDestroySVCEncoder (pEncoder);
    return 1;
  }

  std::vector<unsigned char> sSrcBuf;
  std::vector<unsigned char> sAnnexB;
  int iDecoded = 0;
  long long iTotalBytes = 0;

  for (int iFrame = 0; iFrame < kFrames; ++iFrame) {
    SSourcePicture sPic;
    FillSource (sPic, sSrcBuf, iFrame);

    SFrameBSInfo sInfo;
    memset (&sInfo, 0, sizeof (sInfo));
    if (pEncoder->EncodeFrame (&sPic, &sInfo) != cmResultSuccess) {
      std::fprintf (stderr, "encoding failed on frame %d\n", iFrame);
      break;
    }

    std::vector<unsigned char> sFrameBs;
    AppendBitstream (sInfo, sFrameBs);
    sAnnexB.insert (sAnnexB.end(), sFrameBs.begin(), sFrameBs.end());
    iTotalBytes += static_cast<long long> (sFrameBs.size());

    unsigned char* pDst[3] = {NULL, NULL, NULL};
    SBufferInfo sBufInfo;
    memset (&sBufInfo, 0, sizeof (sBufInfo));
    pDecoder->DecodeFrame2 (sFrameBs.data(), static_cast<int> (sFrameBs.size()), pDst, &sBufInfo);
    if (sBufInfo.iBufferStatus == 1)
      ++iDecoded;
  }

  // drain any delayed frames
  while (true) {
    unsigned char* pDst[3] = {NULL, NULL, NULL};
    SBufferInfo sBufInfo;
    memset (&sBufInfo, 0, sizeof (sBufInfo));
    pDecoder->DecodeFrame2 (NULL, 0, pDst, &sBufInfo);
    if (sBufInfo.iBufferStatus != 1) {
      memset (&sBufInfo, 0, sizeof (sBufInfo));
      pDecoder->FlushFrame (pDst, &sBufInfo);
    }
    if (sBufInfo.iBufferStatus != 1)
      break;
    ++iDecoded;
  }

  if (!sAnnexB.empty())
    std::fwrite (sAnnexB.data(), 1, sAnnexB.size(), pFile);
  std::fclose (pFile);

  std::printf ("frames=%d decoded=%d bytes=%lld file=%s\n",
               kFrames, iDecoded, iTotalBytes, pOutPath);

  pDecoder->Uninitialize();
  WelsDestroyDecoder (pDecoder);
  pEncoder->Uninitialize();
  WelsDestroySVCEncoder (pEncoder);
  return 0;
}
