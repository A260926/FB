#ifndef PtexSeparableFilter_h
#define PtexSeparableFilter_h

/*
PTEX SOFTWARE
Copyright 2014 Disney Enterprises, Inc.  All rights reserved

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the
    distribution.

  * The names "Disney", "Walt Disney Pictures", "Walt Disney Animation
    Studios" or the names of its contributors may NOT be used to
    endorse or promote products derived from this software without
    specific prior written permission from Walt Disney Pictures.

Disclaimer: THIS SOFTWARE IS PROVIDED BY WALT DISNEY PICTURES AND
CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING,
BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY, FITNESS
FOR A PARTICULAR PURPOSE, NONINFRINGEMENT AND TITLE ARE DISCLAIMED.
IN NO EVENT SHALL WALT DISNEY PICTURES, THE COPYRIGHT HOLDER OR
CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND BASED ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGES.
*/

#include "Ptexture.h"
#include "PtexSeparableKernel.h"

PTEX_NAMESPACE_BEGIN

class PtexSeparableKernel;

// One axis kernel entry carrying its value weight together with the analytic
// derivatives of that weight with respect to the *starting face* normalized
// coordinates (u0, v0).  The derivative components are always labeled in the
// starting-face basis; kernel rotations only permute/reverse axis entries,
// never relabel the derivative coordinates.  Data-component rotation for
// efm_tanvec is handled separately at accumulation time.
struct PtexDerivWeight {
    float w;    // kernel weight (ku[i] / kv[j] in the value chain)
    float du;   // d(w) / d(u0)
    float dv;   // d(w) / d(v0)
};

// Derivative-aware mirror of PtexSeparableKernel for the quad bilinear path.
// The geometry fields and every transform below are line-for-line mirrors of
// PtexSeparableKernel so the derivative traversal follows exactly the same
// split/merge/rotate/subface/downres decisions as the value chain.  Unlike
// the value kernel, zero-weight end taps are retained because they can still
// have a nonzero derivative at a floor-selected interval knot.
class PtexDerivKernel {
 public:
    Res res;                    // resolution the kernel was built for
    int u, v;                   // uv offset within the target face data
    int uw, vw;                 // kernel width in each axis
    int rot;                    // cumulative rotation applied to this piece
    PtexDerivWeight ku[PtexSeparableKernel::kmax];
    PtexDerivWeight kv[PtexSeparableKernel::kmax];

    PtexDerivKernel()
        : res(0), u(0), v(0), uw(0), vw(0), rot(0)
    {
        memset(ku, 0, sizeof(ku));
        memset(kv, 0, sizeof(kv));
    }

    // Seed the two bilinear axes from a freshly built PtexBilinearFilter
    // kernel.  ju/jv are the Jacobian mapping the caller (u0, v0) to the
    // coordinates handed to buildKernel (border reduction/clamp factor and
    // the 1/2 subface scaling).  The floor-selected interval gives the
    // floor tap slope -R and the next tap slope +R along the build axis.
    void initBilinear(const PtexSeparableKernel& k, float ju, float jv)
    {
        res = k.res;
        u = k.u;
        v = k.v;
        uw = k.uw;
        vw = k.vw;
        rot = k.rot;
        float ru = (float)k.res.u();
        float rv = (float)k.res.v();
        for (int i = 0; i < uw && i < PtexSeparableKernel::kmax; ++i) {
            ku[i].w = k.ku[i];
            ku[i].du = (i == 0 ? -ru : ru) * ju;
            ku[i].dv = 0.0f;
        }
        for (int j = 0; j < vw && j < PtexSeparableKernel::kmax; ++j) {
            kv[j].w = k.kv[j];
            kv[j].du = 0.0f;
            kv[j].dv = (j == 0 ? -rv : rv) * jv;
        }
    }

    float weight() const
    {
        float su = 0, sv = 0;
        for (int i = 0; i < uw; ++i) su += ku[i].w;
        for (int j = 0; j < vw; ++j) sv += kv[j].w;
        return su * sv;
    }

    // --- transforms mirroring PtexSeparableKernel (same index semantics) ---
    void mergeL(BorderMode mode);
    void mergeR(BorderMode mode);
    void mergeB(BorderMode mode);
    void mergeT(BorderMode mode);

    void splitL(PtexDerivKernel& k);
    void splitR(PtexDerivKernel& k);
    void splitB(PtexDerivKernel& k);
    void splitT(PtexDerivKernel& k);

    void flipU();
    void flipV();
    void swapUV();
    void rotate(int rotVal);

    bool adjustMainToSubface(int eid);
    void adjustSubfaceToMain(int eid);

    void downresU();
    void downresV();
    void upresU();
    void upresV();

    float makeSymmetric(float initialWeight);
};

class PtexSeparableFilter : public PtexFilter
{
 public:
    virtual void release() { delete this; }
    virtual void eval(float* result, int firstchan, int nchannels,
                      int faceid, float u, float v,
                      float uw1, float vw1, float uw2, float vw2,
                      float width, float blur);

    // Analytic derivative evaluation for the quad bilinear filter.  Runs the
    // same production chain as eval() but carries analytic derivative weights
    // through every topology transform.  Returns false only for bad state.
    bool evalBilinearWithDerivatives(float* value, float* du, float* dv,
                                     int firstchan, int nchannels,
                                     int faceid, float u, float v,
                                     float uw1, float vw1, float uw2, float vw2,
                                     float width, float blur);

 protected:
    PtexSeparableFilter(PtexTexture* tx, const PtexFilter::Options& opts ) :
        _tx(tx), _options(opts), _result(0), _weight(0),
        _firstChanOffset(0), _nchan(0), _ntxchan(_tx->numChannels()),
        _dt(tx->dataType()), _uMode(tx->uBorderMode()), _vMode(tx->vBorderMode()),
        _efm(tx->edgeFilterMode())
    {
        // if caller was compiled with older version of struct, set default for new opts
        if (_options.__structSize < (char*)&_options.noedgeblend - (char*)&_options) {
            _options.noedgeblend = 0;
        }
    }
    virtual ~PtexSeparableFilter() {}

    virtual void buildKernel(PtexSeparableKernel& k, float u, float v, float uw, float vw,
                             Res faceRes) = 0;

    void splitAndApply(PtexSeparableKernel& k, int faceid, const Ptex::FaceInfo& f);
    void applyAcrossEdge(PtexSeparableKernel& k, int faceid, const Ptex::FaceInfo& f, int eid);
    void applyToCorner(PtexSeparableKernel& k, int faceid, const Ptex::FaceInfo& f, int eid);
    void applyToCornerFace(PtexSeparableKernel& k, const Ptex::FaceInfo& f, int eid,
                           int cfaceid, const Ptex::FaceInfo& cf, int ceid);
    void apply(PtexSeparableKernel& k, int faceid, const Ptex::FaceInfo& f);

    // Derivative-aware mirrors of the chain above.  accV/accDU/accDV receive
    // unscaled per-channel accumulated values (stored data units) and
    // derivatives; dweight tracks the same cumulative normalization weight as
    // the value path's _weight (adjusted for high-valence corner gathering).
    void derivSplitAndApply(PtexDerivKernel& dk, int faceid, const Ptex::FaceInfo& f,
                            float* accV, float* accDU, float* accDV, float& dweight);
    void derivApplyAcrossEdge(PtexDerivKernel& dk, int faceid, const Ptex::FaceInfo& f, int eid,
                              float* accV, float* accDU, float* accDV, float& dweight);
    void derivApplyToCorner(PtexDerivKernel& dk, int faceid, const Ptex::FaceInfo& f, int eid,
                            float* accV, float* accDU, float* accDV, float& dweight);
    void derivApplyToCornerFace(PtexDerivKernel& dk, const Ptex::FaceInfo& f, int eid,
                                int cfaceid, const Ptex::FaceInfo& cf, int ceid,
                                float* accV, float* accDU, float* accDV, float& dweight);
    void derivApply(PtexDerivKernel& dk, int faceid, const Ptex::FaceInfo& f,
                    float* accV, float* accDU, float* accDV);

    PtexTexture* _tx;           // texture being evaluated
    Options _options;           // options
    float* _result;             // temp result
    float _weight;              // accumulated weight of data in _result
    int _firstChanOffset;       // byte offset of first channel to eval
    int _nchan;                 // number of channels to eval
    int _ntxchan;               // number of channels in texture
    DataType _dt;               // data type of texture
    BorderMode _uMode, _vMode;  // border modes (clamp,black,periodic)
    EdgeFilterMode _efm; // edge filter mode (rotate when kernel is rotated or not)
};

PTEX_NAMESPACE_END

#endif
