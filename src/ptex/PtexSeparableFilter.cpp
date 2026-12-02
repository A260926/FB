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

#include "PtexPlatform.h"
#include <cmath>
#include <vector>
#include <assert.h>

#include "PtexSeparableFilter.h"
#include "PtexSeparableKernel.h"
#include "PtexUtils.h"


PTEX_NAMESPACE_BEGIN

void PtexSeparableFilter::eval(float* result, int firstChan, int nChannels,
                               int faceid, float u, float v,
                               float uw1, float vw1, float uw2, float vw2,
                               float width, float blur)
{
    // init
    if (!_tx || nChannels <= 0) return;
    if (faceid < 0 || faceid >= _tx->numFaces()) return;
    _firstChanOffset = firstChan*DataSize(_dt);
    _nchan = std::min(nChannels, _ntxchan-firstChan);

    // get face info
    const FaceInfo& f = _tx->getFaceInfo(faceid);

    // if neighborhood is constant, just return constant value of face
    if (f.isNeighborhoodConstant()) {
        char* d = (char*) _tx->getConstantData(faceid) + _firstChanOffset;
        Ptex::ConvertToFloat(result, d, _dt, _nchan);
        return;
    }

    // find filter width as bounding box of vectors w1 and w2
    float uw = std::abs(uw1) + std::abs(uw2), vw = std::abs(vw1) + std::abs(vw2);

    // handle border modes
    bool return_black = false;

    switch (_uMode) {
    case m_clamp: u = std::clamp(u, 0.0f, 1.0f); break;
    case m_periodic: u = u-std::floor(u); break;
    case m_black: if (u <= -1.0f || u >= 2.0f) return_black = true; break;
    }

    switch (_vMode) {
    case m_clamp: v = std::clamp(v, 0.0f, 1.0f); break;
    case m_periodic: v = v-std::floor(v); break;
    case m_black: if (v <= -1.0f || v >= 2.0f) return_black = true; break;
    }

    if (return_black) {
        memset(result, 0, sizeof(float)*_nchan);
        return;
    }

    // build kernel
    PtexSeparableKernel k;
    if (f.isSubface()) {
        // for a subface, build the kernel as if it were on a main face and then downres
        uw = uw * width + blur * 2.0f;
        vw = vw * width + blur * 2.0f;
        buildKernel(k, u*.5f, v*.5f, uw*.5f, vw*.5f,
                    Ptex::Res((int8_t)(f.res.ulog2+1),(int8_t)(f.res.vlog2+1)));
        if (k.res.ulog2 == 0) k.upresU();
        if (k.res.vlog2 == 0) k.upresV();
        k.res.ulog2--; k.res.vlog2--;
    }
    else {
        uw = uw * width + blur;
        vw = vw * width + blur;
        buildKernel(k, u, v, uw, vw, f.res);
    }
    k.stripZeros();

    // check kernel (debug only)
    assert(k.uw > 0 && k.vw > 0);
    assert(k.uw <= PtexSeparableKernel::kmax && k.vw <= PtexSeparableKernel::kmax);
    _weight = k.weight();

    // allocate temporary result
    _result = (float*) alloca(sizeof(float)*_nchan);
    memset(_result, 0, sizeof(float)*_nchan);

    // apply to faces
    splitAndApply(k, faceid, f);

    // normalize (both for data type and cumulative kernel weight applied)
    // and output result
    float scale = 1.0f / (_weight * OneValue(_dt));
    for (int i = 0; i < _nchan; i++) result[i] = float(_result[i] * scale);

    // clear temp result
    _result = 0;
}


void PtexSeparableFilter::splitAndApply(PtexSeparableKernel& k, int faceid, const Ptex::FaceInfo& f)
{
    // do we need to split? (i.e. does kernel span an edge?)
    bool splitR = (k.u+k.uw > k.res.u()), splitL = (k.u < 0);
    bool splitT = (k.v+k.vw > k.res.v()), splitB = (k.v < 0);

    if (_options.noedgeblend) {
        if (splitR) k.mergeR(_uMode);
        if (splitL) k.mergeL(_uMode);
        if (splitT) k.mergeT(_vMode);
        if (splitB) k.mergeB(_vMode);
        apply(k, faceid, f);
        return;
    }

    if (splitR || splitL || splitT || splitB) {
        PtexSeparableKernel ka, kc;
        if (splitR) {
            if (f.adjface(e_right) >= 0) {
                k.splitR(ka);
                if (splitT) {
                    if (f.adjface(e_top) >= 0) {
                        ka.splitT(kc);
                        applyToCorner(kc, faceid, f, e_top);
                    }
                    else ka.mergeT(_vMode);
                }
                if (splitB) {
                    if (f.adjface(e_bottom) >= 0) {
                        ka.splitB(kc);
                        applyToCorner(kc, faceid, f, e_right);
                    }
                    else ka.mergeB(_vMode);
                }
                applyAcrossEdge(ka, faceid, f, e_right);
            }
            else k.mergeR(_uMode);
        }
        if (splitL) {
            if (f.adjface(e_left) >= 0) {
                k.splitL(ka);
                if (splitT) {
                    if (f.adjface(e_top) >= 0) {
                        ka.splitT(kc);
                        applyToCorner(kc, faceid, f, e_left);
                    }
                    else ka.mergeT(_vMode);
                }
                if (splitB) {
                    if (f.adjface(e_bottom) >= 0) {
                        ka.splitB(kc);
                        applyToCorner(kc, faceid, f, e_bottom);
                    }
                    else ka.mergeB(_vMode);
                }
                applyAcrossEdge(ka, faceid, f, e_left);
            }
            else k.mergeL(_uMode);
        }
        if (splitT) {
            if (f.adjface(e_top) >= 0) {
                k.splitT(ka);
                applyAcrossEdge(ka, faceid, f, e_top);
            }
            else k.mergeT(_vMode);
        }
        if (splitB) {
            if (f.adjface(e_bottom) >= 0) {
                k.splitB(ka);
                applyAcrossEdge(ka, faceid, f, e_bottom);
            }
            else k.mergeB(_vMode);
        }
    }

    // do local face
    apply(k, faceid, f);
}


void PtexSeparableFilter::applyAcrossEdge(PtexSeparableKernel& k,
                                          int faceid, const Ptex::FaceInfo& f, int eid)
{
    int afid = f.adjface(eid), aeid = f.adjedge(eid);
    const Ptex::FaceInfo* af = &_tx->getFaceInfo(afid);
    int rot = eid - aeid + 2;

    // adjust uv coord and res for face/subface boundary
    bool fIsSubface = f.isSubface(), afIsSubface = af->isSubface();
    if (fIsSubface != afIsSubface) {
        if (afIsSubface) {
            // main face to subface transition
            // adjust res and offset uv coord for primary subface
            bool primary = k.adjustMainToSubface(eid);
            if (!primary) {
                // advance ajacent face and edge id to secondary subface
                int neid = (aeid + 3) % 4;
                afid = af->adjface(neid);
                aeid = af->adjedge(neid);
                af = &_tx->getFaceInfo(afid);
                rot += neid - aeid + 2;
            }
        }
        else {
            // subface to main face transition
            // Note: the transform depends on which subface the kernel is
            // coming from.  The "primary" subface is the one the main
            // face is pointing at.  The secondary subface adjustment
            // happens to be the same as for the primary subface for the
            // next edge, so the cases can be combined.
            bool primary = (af->adjface(aeid) == faceid);
            k.adjustSubfaceToMain(eid - primary);
        }
    }

    // rotate and apply (resplit if going to a subface)
    k.rotate(rot);
    if (afIsSubface) splitAndApply(k, afid, *af);
    else apply(k, afid, *af);
}


void PtexSeparableFilter::applyToCorner(PtexSeparableKernel& k, int faceid,
                                        const Ptex::FaceInfo& f, int eid)
{
    // traverse clockwise around corner vertex and gather corner faces
    int afid = faceid, aeid = eid;
    const FaceInfo* af = &f;
    bool prevIsSubface = af->isSubface();

    const int MaxValence = 10;
    int cfaceId[MaxValence];
    int cedgeId[MaxValence];
    const FaceInfo* cface[MaxValence];

    int numCorners = 0;
    for (int i = 0; i < MaxValence; i++) {
        // advance to next face
        int prevFace = afid;
        afid = af->adjface(aeid);
        aeid = (af->adjedge(aeid) + 1) % 4;

        // we hit a boundary or reached starting face
        // note: we need to check edge id too because we might have
        // a periodic texture (w/ toroidal topology) where all 4 corners
        // are from the same face
        if (afid < 0 || (afid == faceid && aeid == eid)) {
            numCorners = i - 2;
            break;
        }

        // record face info
        af = &_tx->getFaceInfo(afid);
        cfaceId[i] = afid;
        cedgeId[i] = aeid;
        cface[i] = af;

        // check to see if corner is a subface "tee"
        bool isSubface = af->isSubface();
        if (prevIsSubface && !isSubface && af->adjface((aeid+3)%4) == prevFace)
        {
            // adjust the eid depending on whether we started from
            // the primary or secondary subface.
            bool primary = (i==1);
            k.adjustSubfaceToMain(eid + primary * 2);
            k.rotate(eid - aeid + 3 - primary);
            splitAndApply(k, afid, *af);
            return;
        }
        prevIsSubface = isSubface;
    }

    if (numCorners == 1) {
        // regular case (valence 4)
        applyToCornerFace(k, f, eid, cfaceId[1], *cface[1], cedgeId[1]);
    }
    else if (numCorners > 1) {
        // valence 5+, make kernel symmetric and apply equally to each face
        // first, rotate to standard orientation, u=v=0
        k.rotate(eid + 2);
        float initialWeight = k.weight();
        float newWeight = k.makeSymmetric(initialWeight);
        for (int i = 1; i <= numCorners; i++) {
            PtexSeparableKernel kc = k;
            applyToCornerFace(kc, f, 2, cfaceId[i], *cface[i], cedgeId[i]);
        }
        // adjust weight for symmetrification and for additional corners
        _weight += newWeight * (float)numCorners - initialWeight;
    }
    else {
        // valence 2 or 3, ignore corner face (just adjust weight)
        _weight -= k.weight();
    }
}


void PtexSeparableFilter::applyToCornerFace(PtexSeparableKernel& k, const Ptex::FaceInfo& f, int eid,
                                            int cfid, const Ptex::FaceInfo& cf, int ceid)
{
    // adjust uv coord and res for face/subface boundary
    bool fIsSubface = f.isSubface(), cfIsSubface = cf.isSubface();
    if (fIsSubface != cfIsSubface) {
        if (cfIsSubface) k.adjustMainToSubface(eid + 3);
        else k.adjustSubfaceToMain(eid + 3);
    }

    // rotate and apply (resplit if going to a subface)
    k.rotate(eid - ceid + 2);
    if (cfIsSubface) splitAndApply(k, cfid, cf);
    else apply(k, cfid, cf);
}


void PtexSeparableFilter::apply(PtexSeparableKernel& k, int faceid, const Ptex::FaceInfo& f)
{
    assert(k.u >= 0 && k.u + k.uw <= k.res.u());
    assert(k.v >= 0 && k.v + k.vw <= k.res.v());

    if (k.uw <= 0 || k.vw <= 0) return;

    if (f.isConstant() ||
        ( (k.res.ulog2 == 0 || f.res.ulog2 == 0) &&
          (k.res.vlog2 == 0 || f.res.vlog2 == 0) ))
    {
        // texture is constant, or kernel will be after downresing to texture res
        k.applyConst(_result, (char*)_tx->getConstantData(faceid) +_firstChanOffset, _dt, _nchan);
        return;
    }

    // downres kernel if needed
    while (k.res.ulog2 > f.res.ulog2) k.downresU();
    while (k.res.vlog2 > f.res.vlog2) k.downresV();

    // get face data, and apply
    PtexPtr<PtexFaceData> dh ( _tx->getData(faceid, k.res) );
    if (!dh) return;

    if (dh->isConstant()) {
        k.applyConst(_result, (char*)dh->getData()+_firstChanOffset, _dt, _nchan);
        return;
    }

    // allocate temporary result for tanvec mode (if needed)
    bool tanvecMode = (_efm == efm_tanvec) && (_nchan >= 2) && (k.rot > 0);
    float* result = tanvecMode ? (float*) alloca(sizeof(float)*_nchan) : _result;
    if (tanvecMode) memset(result, 0, sizeof(float)*_nchan);

    if (dh->isTiled()) {
        Ptex::Res tileres = dh->tileRes();
        PtexSeparableKernel kt;
        kt.res = tileres;
        int tileresu = tileres.u();
        int tileresv = tileres.v();
        int ntilesu = k.res.u() / tileresu;
        for (int v = k.v, vw = k.vw; vw > 0; vw -= kt.vw, v += kt.vw) {
            int tilev = v / tileresv;
            kt.v = v % tileresv;
            kt.vw = std::min(vw, tileresv - kt.v);
            kt.kv = k.kv + v - k.v;
            for (int u = k.u, uw = k.uw; uw > 0; uw -= kt.uw, u += kt.uw) {
                int tileu = u / tileresu;
                kt.u = u % tileresu;
                kt.uw = std::min(uw, tileresu - kt.u);
                kt.ku = k.ku + u - k.u;
                PtexPtr<PtexFaceData> th ( dh->getTile(tilev * ntilesu + tileu) );
                if (th) {
                    if (th->isConstant())
                        kt.applyConst(result, (char*)th->getData()+_firstChanOffset, _dt, _nchan);
                    else
                        kt.apply(result, (char*)th->getData()+_firstChanOffset, _dt, _nchan, _ntxchan);
                }
            }
        }
    }
    else {
        k.apply(result, (char*)dh->getData()+_firstChanOffset, _dt, _nchan, _ntxchan);
    }

    if (tanvecMode) {
        // rotate tangent-space vector data and update main result
        switch (k.rot) {
            case 0: // rot==0 included for completeness, but tanvecMode should be false in this case
                _result[0] += result[0];
                _result[1] += result[1];
                break;
            case 1:
                _result[0] -= result[1];
                _result[1] += result[0];
                break;
            case 2:
                _result[0] -= result[0];
                _result[1] -= result[1];
                break;
            case 3:
                _result[0] += result[1];
                _result[1] -= result[0];
                break;
        }
        for (int i = 2; i < _nchan; i++) _result[i] += result[i];
    }
}


// ============================================================================
// Analytic derivatives for the quad bilinear filter.
//
// The derivative kernel PtexDerivKernel mirrors PtexSeparableKernel's
// geometry and transforms, but every axis entry additionally carries the
// derivative of its weight with respect to the *starting face* normalized
// coordinates (u0, v0).  The chain below is a structural mirror of the value
// chain above so that cross-face blending, corners, subfaces, border modes,
// resolution reduction and tiled storage all attribute derivatives exactly
// as the value weights are routed.
// ============================================================================

void PtexDerivKernel::mergeL(BorderMode mode)
{
    int w = -u;
    if (w > 0) {
        if (mode != m_black) {
            // fold the leading out-of-range weights into the first in-range tap
            for (int i = 0; i < w; ++i) {
                ku[w].w  += ku[i].w;
                ku[w].du += ku[i].du;
                ku[w].dv += ku[i].dv;
            }
        }
        int newuw = uw - w;
        for (int i = 0; i < newuw; ++i) ku[i] = ku[w + i];
        uw = newuw;
        u = 0;
    }
}

void PtexDerivKernel::mergeR(BorderMode mode)
{
    int w = uw + u - res.u();
    if (w > 0) {
        int fold = uw - w - 1;  // last in-range tap receives the overflow
        if (mode != m_black) {
            for (int i = 0; i < w; ++i) {
                int src = uw - w + i;
                ku[fold].w  += ku[src].w;
                ku[fold].du += ku[src].du;
                ku[fold].dv += ku[src].dv;
            }
        }
        uw -= w;
    }
}

void PtexDerivKernel::mergeB(BorderMode mode)
{
    int w = -v;
    if (w > 0) {
        if (mode != m_black) {
            for (int j = 0; j < w; ++j) {
                kv[w].w  += kv[j].w;
                kv[w].du += kv[j].du;
                kv[w].dv += kv[j].dv;
            }
        }
        int newvw = vw - w;
        for (int j = 0; j < newvw; ++j) kv[j] = kv[w + j];
        vw = newvw;
        v = 0;
    }
}

void PtexDerivKernel::mergeT(BorderMode mode)
{
    int w = vw + v - res.v();
    if (w > 0) {
        int fold = vw - w - 1;
        if (mode != m_black) {
            for (int j = 0; j < w; ++j) {
                int src = vw - w + j;
                kv[fold].w  += kv[src].w;
                kv[fold].du += kv[src].du;
                kv[fold].dv += kv[src].dv;
            }
        }
        vw -= w;
    }
}

void PtexDerivKernel::splitL(PtexDerivKernel& k)
{
    // split off left piece of width w into k
    int w = -u;
    if (w < uw) {
        k.res = res;
        k.u = res.u() - w;
        k.v = v;
        k.uw = w;
        k.vw = vw;
        k.rot = 0;  // PtexSeparableKernel::set() resets the rotation
        for (int j = 0; j < vw; ++j) k.kv[j] = kv[j];
        for (int i = 0; i < w; ++i) k.ku[i] = ku[i];

        u = 0;
        uw -= w;
        for (int i = 0; i < uw; ++i) ku[i] = ku[w + i];
    }
    else {
        // entire kernel is split off
        k = *this;
        k.u += res.u();
        u = 0; uw = 0;
    }
}

void PtexDerivKernel::splitR(PtexDerivKernel& k)
{
    // split off right piece of width w into k
    int w = u + uw - res.u();
    if (w < uw) {
        k.res = res;
        k.u = 0;
        k.v = v;
        k.uw = w;
        k.vw = vw;
        k.rot = 0;
        for (int j = 0; j < vw; ++j) k.kv[j] = kv[j];
        for (int i = 0; i < w; ++i) k.ku[i] = ku[uw - w + i];

        uw -= w;
    }
    else {
        k = *this;
        k.u -= res.u();
        u = 0; uw = 0;
    }
}

void PtexDerivKernel::splitB(PtexDerivKernel& k)
{
    // split off bottom piece of width w into k
    int w = -v;
    if (w < vw) {
        k.res = res;
        k.u = u;
        k.v = res.v() - w;
        k.uw = uw;
        k.vw = w;
        k.rot = 0;
        for (int i = 0; i < uw; ++i) k.ku[i] = ku[i];
        for (int j = 0; j < w; ++j) k.kv[j] = kv[j];

        v = 0;
        vw -= w;
        for (int j = 0; j < vw; ++j) kv[j] = kv[w + j];
    }
    else {
        k = *this;
        k.v += res.v();
        v = 0; vw = 0;
    }
}

void PtexDerivKernel::splitT(PtexDerivKernel& k)
{
    // split off top piece of width w into k
    int w = v + vw - res.v();
    if (w < vw) {
        k.res = res;
        k.u = u;
        k.v = 0;
        k.uw = uw;
        k.vw = w;
        k.rot = 0;
        for (int i = 0; i < uw; ++i) k.ku[i] = ku[i];
        for (int j = 0; j < w; ++j) k.kv[j] = kv[vw - w + j];

        vw -= w;
    }
    else {
        k = *this;
        k.v -= res.v();
        v = 0; vw = 0;
    }
}

void PtexDerivKernel::flipU()
{
    u = res.u() - u - uw;
    for (int i = 0, j = uw - 1; i < j; ++i, --j) std::swap(ku[i], ku[j]);
}

void PtexDerivKernel::flipV()
{
    v = res.v() - v - vw;
    for (int i = 0, j = vw - 1; i < j; ++i, --j) std::swap(kv[i], kv[j]);
}

void PtexDerivKernel::swapUV()
{
    res.swapuv();
    std::swap(u, v);
    std::swap(uw, vw);
    for (int i = 0; i < PtexSeparableKernel::kmax; ++i) std::swap(ku[i], kv[i]);
}

void PtexDerivKernel::rotate(int rotVal)
{
    // rotate kernel 'rot' steps ccw (same mapping as PtexSeparableKernel)
    switch (rotVal & 3) {
    default: return;
    case 1: flipU(); swapUV(); break;
    case 2: flipU(); flipV(); break;
    case 3: flipV(); swapUV(); break;
    }
    rot = (rot + rotVal) & 3;
}

bool PtexDerivKernel::adjustMainToSubface(int eid)
{
    // mirror of PtexSeparableKernel::adjustMainToSubface
    if (res.ulog2 == 0) upresU();
    if (res.vlog2 == 0) upresV();

    if (res.ulog2 > 0) res.ulog2--;
    if (res.vlog2 > 0) res.vlog2--;

    bool primary = 0;
    int resu = res.u(), resv = res.v();
    switch (eid & 3) {
    case e_bottom:
        primary = (u < resu);
        v -= resv;
        if (!primary) u -= resu;
        break;
    case e_right:
        primary = (v < resv);
        if (!primary) v -= resv;
        break;
    case e_top:
        primary = (u >= resu);
        if (primary) u -= resu;
        break;
    case e_left:
        primary = (v >= resv);
        u -= resu;
        if (primary) v -= resv;
        break;
    }
    return primary;
}

void PtexDerivKernel::adjustSubfaceToMain(int eid)
{
    switch (eid & 3) {
    case e_bottom: v += res.v(); break;
    case e_right:  break;
    case e_top:    u += res.u(); break;
    case e_left:   u += res.u(); v += res.v(); break;
    }
    res.ulog2++;
    res.vlog2++;
}

void PtexDerivKernel::downresU()
{
    PtexDerivWeight* src = ku;
    PtexDerivWeight* dst = ku;

    // skip odd leading sample (if any)
    if (u & 1) {
        dst++;
        src++;
        uw--;
    }

    // combine even pairs
    for (int i = uw / 2; i > 0; i--) {
        dst->w  = src[0].w  + src[1].w;
        dst->du = src[0].du + src[1].du;
        dst->dv = src[0].dv + src[1].dv;
        dst++;
        src += 2;
    }

    // copy odd trailing sample (if any)
    if (uw & 1) {
        *dst++ = *src++;
    }

    u /= 2;
    uw = int(dst - ku);
    res.ulog2--;
}

void PtexDerivKernel::downresV()
{
    PtexDerivWeight* src = kv;
    PtexDerivWeight* dst = kv;

    if (v & 1) {
        dst++;
        src++;
        vw--;
    }

    for (int i = vw / 2; i > 0; i--) {
        dst->w  = src[0].w  + src[1].w;
        dst->du = src[0].du + src[1].du;
        dst->dv = src[0].dv + src[1].dv;
        dst++;
        src += 2;
    }

    if (vw & 1) {
        *dst++ = *src++;
    }

    v /= 2;
    vw = int(dst - kv);
    res.vlog2--;
}

void PtexDerivKernel::upresU()
{
    PtexDerivWeight* src = ku + uw - 1;
    PtexDerivWeight* dst = ku + uw * 2 - 2;
    for (int i = uw; i > 0; i--) {
        PtexDerivWeight e = *src;
        e.w *= 0.5f; e.du *= 0.5f; e.dv *= 0.5f;
        dst[0] = e;
        dst[1] = e;
        dst -= 2;
        src--;
    }
    uw *= 2;
    u *= 2;
    res.ulog2++;
}

void PtexDerivKernel::upresV()
{
    PtexDerivWeight* src = kv + vw - 1;
    PtexDerivWeight* dst = kv + vw * 2 - 2;
    for (int i = vw; i > 0; i--) {
        PtexDerivWeight e = *src;
        e.w *= 0.5f; e.du *= 0.5f; e.dv *= 0.5f;
        dst[0] = e;
        dst[1] = e;
        dst -= 2;
        src--;
    }
    vw *= 2;
    v *= 2;
    res.vlog2++;
}

float PtexDerivKernel::makeSymmetric(float initialWeight)
{
    assert(u == 0 && v == 0);

    // downres higher-res dimension until equal
    if (res.ulog2 > res.vlog2) {
        do { downresU(); } while (res.ulog2 > res.vlog2);
    }
    else if (res.vlog2 > res.ulog2) {
        do { downresV(); } while (res.vlog2 > res.ulog2);
    }

    // truncate excess samples in longer dimension
    uw = vw = std::min(uw, vw);

    // combine corresponding u and v samples and compute new kernel weight
    float newWeight = 0;
    for (int i = 0; i < uw; i++) {
        PtexDerivWeight sum;
        sum.w  = ku[i].w  + kv[i].w;
        sum.du = ku[i].du + kv[i].du;
        sum.dv = ku[i].dv + kv[i].dv;
        ku[i] = kv[i] = sum;
        newWeight += sum.w;
    }
    newWeight *= newWeight;

    // compute scale factor to compensate for weight change
    float scale = newWeight == 0 ? 1.f : initialWeight / newWeight;

    if (scale >= 1) {
        // scale by 1 (i.e. do nothing)
    }
    else {
        if (scale < -1) {
            for (int i = 0; i < uw; i++) {
                ku[i].w  *= -1;
                ku[i].du *= -1;
                ku[i].dv *= -1;
            }
            newWeight = -newWeight;
        }
        else {
            for (int i = 0; i < uw; i++) {
                ku[i].w  *= scale;
                ku[i].du *= scale;
                ku[i].dv *= scale;
            }
            newWeight = initialWeight;
        }
    }
    return newWeight;
}


namespace {

// Accumulate one separable tap block into per-channel value/derivative sums.
// data is already offset by the requested first channel (byte offset applied
// by the caller); nTxChan is the interleaved channel stride of the block.
template<class T>
void derivAccumTaps(const PtexDerivWeight* ku, int uw,
                     const PtexDerivWeight* kv, int vw,
                     int resu, int baseU, int baseV,
                     const void* data, int nChan, int nTxChan,
                     float* pv, float* pdu, float* pdv)
{
    const T* base = static_cast<const T*>(data);
    for (int j = 0; j < vw; ++j) {
        const PtexDerivWeight& vj = kv[j];
        for (int i = 0; i < uw; ++i) {
            const PtexDerivWeight& ui = ku[i];
            float w    = ui.w * vj.w;
            float dwu  = ui.du * vj.w + ui.w * vj.du;
            float dwv  = ui.dv * vj.w + ui.w * vj.dv;
            const T* p = base + ((baseV + j) * resu + (baseU + i)) * nTxChan;
            for (int c = 0; c < nChan; ++c) {
                float tv = (float)p[c];
                pv[c]  += tv * w;
                pdu[c] += tv * dwu;
                pdv[c] += tv * dwv;
            }
        }
    }
}

void derivAccumDispatch(DataType dt,
                       const PtexDerivWeight* ku, int uw,
                       const PtexDerivWeight* kv, int vw,
                       int resu, int baseU, int baseV,
                       const void* data, int nChan, int nTxChan,
                       float* pv, float* pdu, float* pdv)
{
    switch (dt) {
    case dt_uint8:
        derivAccumTaps<uint8_t>(ku, uw, kv, vw, resu, baseU, baseV,
                                data, nChan, nTxChan, pv, pdu, pdv);
        break;
    case dt_uint16:
        derivAccumTaps<uint16_t>(ku, uw, kv, vw, resu, baseU, baseV,
                                 data, nChan, nTxChan, pv, pdu, pdv);
        break;
    case dt_half:
        derivAccumTaps<PtexHalf>(ku, uw, kv, vw, resu, baseU, baseV,
                                 data, nChan, nTxChan, pv, pdu, pdv);
        break;
    case dt_float:
    default:
        derivAccumTaps<float>(ku, uw, kv, vw, resu, baseU, baseV,
                              data, nChan, nTxChan, pv, pdu, pdv);
        break;
    }
}

// Total weight and its starting-coordinate derivatives for an axis pair.
inline void derivAxisProduct(const PtexDerivKernel& dk,
                             float& W, float& DWu, float& DWv)
{
    float suW = 0, suDu = 0, suDv = 0;
    float svW = 0, svDu = 0, svDv = 0;
    for (int i = 0; i < dk.uw; ++i) {
        suW += dk.ku[i].w; suDu += dk.ku[i].du; suDv += dk.ku[i].dv;
    }
    for (int j = 0; j < dk.vw; ++j) {
        svW += dk.kv[j].w; svDu += dk.kv[j].du; svDv += dk.kv[j].dv;
    }
    W   = suW * svW;
    DWu = suDu * svW + suW * svDu;
    DWv = suDv * svW + suW * svDv;
}

inline void derivAxisSliceProduct(const PtexDerivWeight* ku, int uw,
                                  const PtexDerivWeight* kv, int vw,
                                  float& W, float& DWu, float& DWv)
{
    float suW = 0, suDu = 0, suDv = 0;
    float svW = 0, svDu = 0, svDv = 0;
    for (int i = 0; i < uw; ++i) {
        suW += ku[i].w; suDu += ku[i].du; suDv += ku[i].dv;
    }
    for (int j = 0; j < vw; ++j) {
        svW += kv[j].w; svDu += kv[j].du; svDv += kv[j].dv;
    }
    W   = suW * svW;
    DWu = suDu * svW + suW * svDu;
    DWv = suDv * svW + suW * svDv;
}

// Rotate one channel vector by the kernel rotation (efm_tanvec) and add it
// to the running totals.  The same rotation applies to value and derivative
// vectors so all outputs share the starting-face tangent basis.
void derivAddRotated(float* accV, float* accDU, float* accDV,
                     const float* pv, const float* pdu, const float* pdv,
                     int nChan, int rot)
{
    if (nChan >= 2 && (rot & 3) != 0) {
        float r0 = pv[0],  r1 = pv[1];
        float d0 = pdu[0], d1 = pdu[1];
        float e0 = pdv[0], e1 = pdv[1];
        switch (rot & 3) {
        case 1:
            accV[0]  -= r1;  accV[1]  += r0;
            accDU[0] -= d1;  accDU[1] += d0;
            accDV[0] -= e1;  accDV[1] += e0;
            break;
        case 2:
            accV[0]  -= r0;  accV[1]  -= r1;
            accDU[0] -= d0;  accDU[1] -= d1;
            accDV[0] -= e0;  accDV[1] -= e1;
            break;
        case 3:
            accV[0]  += r1;  accV[1]  -= r0;
            accDU[0] += d1;  accDU[1] -= d0;
            accDV[0] += e1;  accDV[1] -= e0;
            break;
        }
        for (int c = 2; c < nChan; ++c) {
            accV[c]  += pv[c];
            accDU[c] += pdu[c];
            accDV[c] += pdv[c];
        }
    }
    else {
        for (int c = 0; c < nChan; ++c) {
            accV[c]  += pv[c];
            accDU[c] += pdu[c];
            accDV[c] += pdv[c];
        }
    }
}

} // anonymous namespace


void PtexSeparableFilter::derivApply(PtexDerivKernel& dk, int faceid,
                                      const Ptex::FaceInfo& f,
                                      float* accV, float* accDU, float* accDV)
{
    assert(dk.u >= 0 && dk.u + dk.uw <= dk.res.u());
    assert(dk.v >= 0 && dk.v + dk.vw <= dk.res.v());

    if (dk.uw <= 0 || dk.vw <= 0) return;

    if (f.isConstant() ||
        ( (dk.res.ulog2 == 0 || f.res.ulog2 == 0) &&
          (dk.res.vlog2 == 0 || f.res.vlog2 == 0) ))
    {
        // constant texture, or kernel after downresing to texture res
        std::vector<float> cv(_nchan);
        const char* d = (const char*)_tx->getConstantData(faceid) + _firstChanOffset;
        Ptex::ConvertToFloat(cv.data(), d, _dt, _nchan);
        float W, DWu, DWv;
        derivAxisProduct(dk, W, DWu, DWv);
        for (int c = 0; c < _nchan; ++c) {
            accV[c]  += cv[c] * W;
            accDU[c] += cv[c] * DWu;
            accDV[c] += cv[c] * DWv;
        }
        return;
    }

    // downres kernel if needed (same pairing as the value chain)
    while (dk.res.ulog2 > f.res.ulog2) dk.downresU();
    while (dk.res.vlog2 > f.res.vlog2) dk.downresV();

    // get face data, and apply
    PtexPtr<PtexFaceData> dh ( _tx->getData(faceid, dk.res) );
    if (!dh) return;

    if (dh->isConstant()) {
        std::vector<float> cv(_nchan);
        const char* d = (const char*)dh->getData() + _firstChanOffset;
        Ptex::ConvertToFloat(cv.data(), d, _dt, _nchan);
        float W, DWu, DWv;
        derivAxisProduct(dk, W, DWu, DWv);
        for (int c = 0; c < _nchan; ++c) {
            accV[c]  += cv[c] * W;
            accDU[c] += cv[c] * DWu;
            accDV[c] += cv[c] * DWv;
        }
        return;
    }

    // per-piece accumulators; tanvec rotation is applied once per leaf piece,
    // exactly as in PtexSeparableFilter::apply.
    std::vector<float> pv(_nchan, 0.0f);
    std::vector<float> pdu(_nchan, 0.0f);
    std::vector<float> pdv(_nchan, 0.0f);

    if (dh->isTiled()) {
        Ptex::Res tileres = dh->tileRes();
        int tileresu = tileres.u();
        int tileresv = tileres.v();
        int ntilesu = dk.res.u() / tileresu;

        int vGeom = dk.v, vwRem = dk.vw;
        int vEntry = 0;
        while (vwRem > 0) {
            int tilev = vGeom / tileresv;
            int tvLocal = vGeom % tileresv;
            int tvw = std::min(vwRem, tileresv - tvLocal);

            int uGeom = dk.u, uwRem = dk.uw;
            int uEntry = 0;
            while (uwRem > 0) {
                int tileu = uGeom / tileresu;
                int tuLocal = uGeom % tileresu;
                int tuw = std::min(uwRem, tileresu - tuLocal);

                PtexPtr<PtexFaceData> th ( dh->getTile(tilev * ntilesu + tileu) );
                if (th) {
                    const PtexDerivWeight* kuSlice = dk.ku + uEntry;
                    const PtexDerivWeight* kvSlice = dk.kv + vEntry;
                    if (th->isConstant()) {
                        std::vector<float> cv(_nchan);
                        const char* d = (const char*)th->getData() + _firstChanOffset;
                        Ptex::ConvertToFloat(cv.data(), d, _dt, _nchan);
                        float W, DWu, DWv;
                        derivAxisSliceProduct(kuSlice, tuw, kvSlice, tvw, W, DWu, DWv);
                        for (int c = 0; c < _nchan; ++c) {
                            pv[c]  += cv[c] * W;
                            pdu[c] += cv[c] * DWu;
                            pdv[c] += cv[c] * DWv;
                        }
                    }
                    else {
                        const void* data = (const char*)th->getData() + _firstChanOffset;
                        derivAccumDispatch(_dt, kuSlice, tuw, kvSlice, tvw,
                                           tileresu, tuLocal, tvLocal,
                                           data, _nchan, _ntxchan,
                                           pv.data(), pdu.data(), pdv.data());
                    }
                }

                uGeom += tuw;
                uwRem -= tuw;
                uEntry += tuw;
            }

            vGeom += tvw;
            vwRem -= tvw;
            vEntry += tvw;
        }
    }
    else {
        const void* data = (const char*)dh->getData() + _firstChanOffset;
        derivAccumDispatch(_dt, dk.ku, dk.uw, dk.kv, dk.vw,
                           dk.res.u(), dk.u, dk.v,
                           data, _nchan, _ntxchan,
                           pv.data(), pdu.data(), pdv.data());
    }

    derivAddRotated(accV, accDU, accDV, pv.data(), pdu.data(), pdv.data(),
                    _nchan, dk.rot);
}


void PtexSeparableFilter::derivSplitAndApply(PtexDerivKernel& dk, int faceid,
                                             const Ptex::FaceInfo& f,
                                             float* accV, float* accDU, float* accDV,
                                             float& dweight)
{
    // do we need to split? (i.e. does kernel span an edge?)
    bool splitR = (dk.u + dk.uw > dk.res.u()), splitL = (dk.u < 0);
    bool splitT = (dk.v + dk.vw > dk.res.v()), splitB = (dk.v < 0);

    if (_options.noedgeblend) {
        if (splitR) dk.mergeR(_uMode);
        if (splitL) dk.mergeL(_uMode);
        if (splitT) dk.mergeT(_vMode);
        if (splitB) dk.mergeB(_vMode);
        derivApply(dk, faceid, f, accV, accDU, accDV);
        return;
    }

    if (splitR || splitL || splitT || splitB) {
        PtexDerivKernel ka, kc;
        if (splitR) {
            if (f.adjface(e_right) >= 0) {
                dk.splitR(ka);
                if (splitT) {
                    if (f.adjface(e_top) >= 0) {
                        ka.splitT(kc);
                        derivApplyToCorner(kc, faceid, f, e_top,
                                           accV, accDU, accDV, dweight);
                    }
                    else ka.mergeT(_vMode);
                }
                if (splitB) {
                    if (f.adjface(e_bottom) >= 0) {
                        ka.splitB(kc);
                        derivApplyToCorner(kc, faceid, f, e_right,
                                           accV, accDU, accDV, dweight);
                    }
                    else ka.mergeB(_vMode);
                }
                derivApplyAcrossEdge(ka, faceid, f, e_right,
                                     accV, accDU, accDV, dweight);
            }
            else dk.mergeR(_uMode);
        }
        if (splitL) {
            if (f.adjface(e_left) >= 0) {
                dk.splitL(ka);
                if (splitT) {
                    if (f.adjface(e_top) >= 0) {
                        ka.splitT(kc);
                        derivApplyToCorner(kc, faceid, f, e_left,
                                           accV, accDU, accDV, dweight);
                    }
                    else ka.mergeT(_vMode);
                }
                if (splitB) {
                    if (f.adjface(e_bottom) >= 0) {
                        ka.splitB(kc);
                        derivApplyToCorner(kc, faceid, f, e_bottom,
                                           accV, accDU, accDV, dweight);
                    }
                    else ka.mergeB(_vMode);
                }
                derivApplyAcrossEdge(ka, faceid, f, e_left,
                                     accV, accDU, accDV, dweight);
            }
            else dk.mergeL(_uMode);
        }
        if (splitT) {
            if (f.adjface(e_top) >= 0) {
                dk.splitT(ka);
                derivApplyAcrossEdge(ka, faceid, f, e_top,
                                     accV, accDU, accDV, dweight);
            }
            else dk.mergeT(_vMode);
        }
        if (splitB) {
            if (f.adjface(e_bottom) >= 0) {
                dk.splitB(ka);
                derivApplyAcrossEdge(ka, faceid, f, e_bottom,
                                     accV, accDU, accDV, dweight);
            }
            else dk.mergeB(_vMode);
        }
    }

    // do local face
    derivApply(dk, faceid, f, accV, accDU, accDV);
}


void PtexSeparableFilter::derivApplyAcrossEdge(PtexDerivKernel& dk, int faceid,
                                               const Ptex::FaceInfo& f, int eid,
                                               float* accV, float* accDU, float* accDV,
                                               float& dweight)
{
    int afid = f.adjface(eid), aeid = f.adjedge(eid);
    const Ptex::FaceInfo* af = &_tx->getFaceInfo(afid);
    int rot = eid - aeid + 2;

    // adjust uv coord and res for face/subface boundary
    bool fIsSubface = f.isSubface(), afIsSubface = af->isSubface();
    if (fIsSubface != afIsSubface) {
        if (afIsSubface) {
            // main face to subface transition
            bool primary = dk.adjustMainToSubface(eid);
            if (!primary) {
                // advance adjacent face and edge id to secondary subface
                int neid = (aeid + 3) % 4;
                afid = af->adjface(neid);
                aeid = af->adjedge(neid);
                af = &_tx->getFaceInfo(afid);
                rot += neid - aeid + 2;
            }
        }
        else {
            // subface to main face transition
            bool primary = (af->adjface(aeid) == faceid);
            dk.adjustSubfaceToMain(eid - primary);
        }
    }

    // rotate and apply (resplit if going to a subface)
    dk.rotate(rot);
    if (afIsSubface) derivSplitAndApply(dk, afid, *af,
                                        accV, accDU, accDV, dweight);
    else derivApply(dk, afid, *af, accV, accDU, accDV);
}


void PtexSeparableFilter::derivApplyToCorner(PtexDerivKernel& dk, int faceid,
                                             const Ptex::FaceInfo& f, int eid,
                                             float* accV, float* accDU, float* accDV,
                                             float& dweight)
{
    // traverse clockwise around corner vertex and gather corner faces
    int afid = faceid, aeid = eid;
    const FaceInfo* af = &f;
    bool prevIsSubface = af->isSubface();

    const int MaxValence = 10;
    int cfaceId[MaxValence];
    int cedgeId[MaxValence];
    const FaceInfo* cface[MaxValence];

    int numCorners = 0;
    for (int i = 0; i < MaxValence; i++) {
        // advance to next face
        int prevFace = afid;
        afid = af->adjface(aeid);
        aeid = (af->adjedge(aeid) + 1) % 4;

        // we hit a boundary or reached starting face
        if (afid < 0 || (afid == faceid && aeid == eid)) {
            numCorners = i - 2;
            break;
        }

        // record face info
        af = &_tx->getFaceInfo(afid);
        cfaceId[i] = afid;
        cedgeId[i] = aeid;
        cface[i] = af;

        // check to see if corner is a subface "tee"
        bool isSubface = af->isSubface();
        if (prevIsSubface && !isSubface && af->adjface((aeid+3)%4) == prevFace)
        {
            // adjust the eid depending on whether we started from the
            // primary or secondary subface.
            bool primary = (i==1);
            dk.adjustSubfaceToMain(eid + primary * 2);
            dk.rotate(eid - aeid + 3 - primary);
            derivSplitAndApply(dk, afid, *af,
                               accV, accDU, accDV, dweight);
            return;
        }
        prevIsSubface = isSubface;
    }

    if (numCorners == 1) {
        // regular case (valence 4)
        derivApplyToCornerFace(dk, f, eid, cfaceId[1], *cface[1], cedgeId[1],
                               accV, accDU, accDV, dweight);
    }
    else if (numCorners > 1) {
        // valence 5+, make kernel symmetric and apply equally to each face
        dk.rotate(eid + 2);
        float initialWeight = dk.weight();
        float newWeight = dk.makeSymmetric(initialWeight);
        for (int i = 1; i <= numCorners; i++) {
            PtexDerivKernel kc = dk;
            derivApplyToCornerFace(kc, f, 2, cfaceId[i], *cface[i], cedgeId[i],
                                   accV, accDU, accDV, dweight);
        }
        // adjust weight for symmetrification and for additional corners
        dweight += newWeight * (float)numCorners - initialWeight;
    }
    else {
        // valence 2 or 3, ignore corner face (just adjust weight)
        dweight -= dk.weight();
    }
}


void PtexSeparableFilter::derivApplyToCornerFace(PtexDerivKernel& dk,
                                                  const Ptex::FaceInfo& f, int eid,
                                                  int cfid, const Ptex::FaceInfo& cf, int ceid,
                                                  float* accV, float* accDU, float* accDV,
                                                  float& dweight)
{
    // adjust uv coord and res for face/subface boundary
    bool fIsSubface = f.isSubface(), cfIsSubface = cf.isSubface();
    if (fIsSubface != cfIsSubface) {
        if (cfIsSubface) dk.adjustMainToSubface(eid + 3);
        else dk.adjustSubfaceToMain(eid + 3);
    }

    // rotate and apply (resplit if going to a subface)
    dk.rotate(eid - ceid + 2);
    if (cfIsSubface) derivSplitAndApply(dk, cfid, cf,
                                        accV, accDU, accDV, dweight);
    else derivApply(dk, cfid, cf, accV, accDU, accDV);
}


bool PtexSeparableFilter::evalBilinearWithDerivatives(
        float* value, float* du, float* dv,
        int firstChan, int nChannels,
        int faceid, float u, float v,
        float uw1, float vw1, float uw2, float vw2,
        float width, float blur)
{
    auto zeroOutputs = [&]() {
        for (int i = 0; i < nChannels; ++i) {
            if (value) value[i] = 0.0f;
            if (du)    du[i] = 0.0f;
            if (dv)    dv[i] = 0.0f;
        }
    };

    // init / validation (mirrors PtexSeparableFilter::eval)
    if (!_tx || nChannels <= 0) { zeroOutputs(); return false; }
    if (faceid < 0 || faceid >= _tx->numFaces()) { zeroOutputs(); return false; }
    _firstChanOffset = firstChan * DataSize(_dt);
    _nchan = std::min(nChannels, _ntxchan - firstChan);
    if (_nchan <= 0) { zeroOutputs(); return false; }

    const FaceInfo& f = _tx->getFaceInfo(faceid);

    // if neighborhood is constant, just return the constant value; the
    // derivative is zero because no coordinate-dependent filtering occurs.
    if (f.isNeighborhoodConstant()) {
        char* d = (char*) _tx->getConstantData(faceid) + _firstChanOffset;
        Ptex::ConvertToFloat(value, d, _dt, _nchan);
        for (int i = 0; i < _nchan; ++i) { du[i] = 0.0f; dv[i] = 0.0f; }
        for (int i = _nchan; i < nChannels; ++i) {
            value[i] = du[i] = dv[i] = 0.0f;
        }
        return true;
    }

    // find filter width as bounding box of vectors w1 and w2 (fixed while
    // differentiating with respect to u/v)
    float uw = std::abs(uw1) + std::abs(uw2);
    float vw = std::abs(vw1) + std::abs(vw2);

    // border handling: apply the same coordinate map as eval and record the
    // Jacobian of the build coordinate with respect to the caller (u0, v0).
    bool return_black = false;
    float cu = u, cv = v;
    float ju = 1.0f, jv = 1.0f;

    switch (_uMode) {
    case m_clamp:
        cu = std::clamp(u, 0.0f, 1.0f);
        // Outside [0,1] the clamped value is constant -> zero derivative.
        // At the boundary itself use the inner-side (identity) derivative.
        ju = (u >= 0.0f && u <= 1.0f) ? 1.0f : 0.0f;
        if (u == 0.0f || u == 1.0f) ju = 1.0f;
        break;
    case m_periodic:
        cu = u - std::floor(u);
        // On each reduced interval d(cu)/d(u0) == 1; at a seam the reduced
        // interval starting at 0 supplies the required right derivative.
        ju = 1.0f;
        break;
    case m_black:
        if (u <= -1.0f || u >= 2.0f) return_black = true;
        break;
    }

    switch (_vMode) {
    case m_clamp:
        cv = std::clamp(v, 0.0f, 1.0f);
        jv = (v >= 0.0f && v <= 1.0f) ? 1.0f : 0.0f;
        if (v == 0.0f || v == 1.0f) jv = 1.0f;
        break;
    case m_periodic:
        cv = v - std::floor(v);
        jv = 1.0f;
        break;
    case m_black:
        if (v <= -1.0f || v >= 2.0f) return_black = true;
        break;
    }

    if (return_black) {
        zeroOutputs();
        return true;  // black border is a valid supported result (constant zero)
    }

    // build the same kernel as the value path (resolution selection is shared
    // and is deliberately not differentiated), then seed derivative weights.
    PtexSeparableKernel k;
    PtexDerivKernel dk;
    if (f.isSubface()) {
        // for a subface, build the kernel as if it were on a main face and
        // then downres (identical bookkeeping to eval)
        uw = uw * width + blur * 2.0f;
        vw = vw * width + blur * 2.0f;
        buildKernel(k, cu*.5f, cv*.5f, uw*.5f, vw*.5f,
                    Ptex::Res((int8_t)(f.res.ulog2+1), (int8_t)(f.res.vlog2+1)));
        dk.initBilinear(k, ju * 0.5f, jv * 0.5f);
        if (dk.res.ulog2 == 0) dk.upresU();
        if (dk.res.vlog2 == 0) dk.upresV();
        dk.res.ulog2--;
        dk.res.vlog2--;
    }
    else {
        uw = uw * width + blur;
        vw = vw * width + blur;
        buildKernel(k, cu, cv, uw, vw, f.res);
        dk.initBilinear(k, ju, jv);
        // Note: the value path calls k.stripZeros() here.  The derivative
        // path intentionally keeps zero-weight end taps because they may
        // carry a nonzero derivative at a floor-selected knot.
    }

    float dweight = dk.weight();

    // allocate accumulators (raw stored-data units, unnormalized)
    std::vector<float> accV(_nchan, 0.0f);
    std::vector<float> accDU(_nchan, 0.0f);
    std::vector<float> accDV(_nchan, 0.0f);

    // run the production chain mirror
    derivSplitAndApply(dk, faceid, f,
                       accV.data(), accDU.data(), accDV.data(), dweight);

    // normalize (same scale as eval: cumulative kernel weight and data type)
    float scale = 1.0f / (dweight * OneValue(_dt));
    for (int i = 0; i < _nchan; ++i) {
        value[i] = accV[i] * scale;
        du[i]    = accDU[i] * scale;
        dv[i]    = accDV[i] * scale;
    }
    for (int i = _nchan; i < nChannels; ++i) {
        value[i] = du[i] = dv[i] = 0.0f;
    }
    return true;
}

PTEX_NAMESPACE_END
