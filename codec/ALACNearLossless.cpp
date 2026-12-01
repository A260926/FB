/*
	File:		ALACNearLossless.cpp

	Bounded-error search encoder for 16-bit signed mono PCM.

	The encoder advances one sample position at a time.  At each position it
	tries every int16 reconstruction value within maxError of the source
	sample, derives the residual that makes the *unmodified* ALAC decoder
	reproduce that value, advances the fourth-order predictor and the adaptive
	Golomb entropy state, and keeps the beamWidth best paths under the ordering
	(residual-prefix bit count as a complete entropy block, cumulative squared
	error, lexicographic order of the reconstruction sequence).

	At the end of the packet the surviving paths are ordered by the real
	complete packet size (header, residual bits, END tag, partial-frame field
	and byte alignment) and the winner is compared against a raw-PCM escape
	packet.  Everything produced here is a plain ALAC mono packet.
*/

#include "ALACNearLossless.h"

#include "aglib.h"
#include "dplib.h"
#include "ALACBitUtilities.h"
#include "ALACAudioTypes.h"

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace {

/* Entropy parameters used by a mono packet: the magic cookie supplies
   mb/kb and the header supplies pbFactor = 4. */
const uint32_t kQbShift = QBSHIFT;		// 9
const uint32_t kPb = PB0;				// 40
const uint32_t kMb0 = MB0;				// 10
const uint32_t kKb = KB0;				// 14
const uint32_t kWb = (1u << KB0) - 1u;	// 16383
const uint32_t kQb = QB;				// 512
const uint32_t kMmulShift = MMULSHIFT;	// 2
const int32_t kDenHalf = 1 << (DENSHIFT_DEFAULT - 1);

const uint32_t kNumActive = 4;
const uint32_t kNumCoefs = 4;
const uint32_t kMinSamples = 8;
const uint32_t kMaxSamples = 4096;
const uint32_t kMaxErrorCap = 3;
const uint32_t kMaxBeam = 64;
const int32_t kChanBits = 16;
const uint32_t kMaxPrefix16 = MAX_PREFIX_16;			// 9
const uint32_t kMaxPrefix32 = MAX_PREFIX_32;			// 9
const uint32_t kMaxOverflowBits = MAX_DATATYPE_BITS_16;	// 16

const int32_t kInt32Max = 2147483647;
const int32_t kInt32Min = (-2147483647 - 1);

/* Decoder's sign_of_int(): -1, 0 or +1. */
inline int32_t signOf(int32_t v)
{
	return (v > 0) ? 1 : ((v < 0) ? -1 : 0);
}

inline uint32_t leadBit(uint32_t m)
{
	uint32_t c = 1u << 31;
	for (uint32_t j = 0; j < 32; j++)
	{
		if (c & m)
			return j;
		c >>= 1;
	}
	return 32;
}

inline uint32_t lg3a(uint32_t x)
{
	return 31 - leadBit(x + 3);
}

/* dyn_code_32bit(): bits consumed for a normal sample value, including the
   nine-one-bit escape and its 16 raw bits. */
inline uint32_t symbolCost(uint32_t n, uint32_t k)
{
	uint32_t m = (1u << k) - 1u;
	uint32_t div = (m != 0) ? (n / m) : 0;
	if (div < kMaxPrefix32)
	{
		uint32_t mod = n - m * div;
		uint32_t de = (mod == 0) ? 1u : 0u;
		uint32_t numBits = div + k + 1u - de;
		if (numBits <= kMaxPrefix32 + kMaxOverflowBits)
			return numBits;
	}
	return kMaxPrefix32 + kMaxOverflowBits;
}

/* dyn_code(): bits consumed for a zero-run length. */
inline uint32_t runCost(uint32_t nz, uint32_t mz, uint32_t k)
{
	uint32_t div = (mz != 0) ? (nz / mz) : 0;
	if (div >= kMaxPrefix16)
		return kMaxPrefix16 + kMaxOverflowBits;
	uint32_t mod = (mz != 0) ? (nz % mz) : 0;
	uint32_t de = (mod == 0) ? 1u : 0u;
	uint32_t numBits = div + k + 1u - de;
	if (numBits > kMaxPrefix16 + kMaxOverflowBits)
		numBits = kMaxPrefix16 + kMaxOverflowBits;
	return numBits;
}

/* Entropy state of dyn_comp after a prefix of residuals.
   "pending" means dyn_comp has decided to emit a zero-run but the run has not
   been closed yet.  A pending run that was created by the very last sample of
   a prefix is NOT emitted when the prefix ends there (dyn_comp only enters run
   mode while samples remain); extending the prefix does emit it. */
struct EntState
{
	uint32_t mb;
	int32_t zmode;
	bool pending;
	bool justTriggered;
	uint32_t runLen;
	uint32_t mz;
	uint32_t rk;
	uint64_t bits;
};

inline void entropyInit(EntState * e)
{
	e->mb = kMb0;
	e->zmode = 0;
	e->pending = false;
	e->justTriggered = false;
	e->runLen = 0;
	e->mz = 0;
	e->rk = 0;
	e->bits = 0;
}

inline void entropyAppend(EntState * e, int32_t resid)
{
	if (e->pending)
	{
		if (resid == 0)
		{
			e->runLen++;
			e->justTriggered = false;
			return;
		}
		e->bits += runCost(e->runLen, e->mz, e->rk);
		e->mb = 0;
		e->zmode = 1;
		e->pending = false;
		e->justTriggered = false;
		e->runLen = 0;
	}

	uint32_t a = (resid < 0) ? (uint32_t)(-(int64_t)resid) : (uint32_t)resid;
	uint32_t n = (a << 1) - ((resid < 0) ? 1u : 0u) - (uint32_t)e->zmode;

	uint32_t k = lg3a(e->mb >> kQbShift);
	if (k > kKb)
		k = kKb;
	e->bits += symbolCost(n, k);

	uint32_t nn = n + (uint32_t)e->zmode;
	e->mb = kPb * nn + e->mb - ((kPb * e->mb) >> kQbShift);
	if (n > 0xffffu)
		e->mb = 0xffffu;
	e->zmode = 0;

	if ((e->mb << kMmulShift) < kQb)
	{
		uint32_t kk = leadBit(e->mb) - BITOFF + ((e->mb + MOFF) >> MDENSHIFT);
		e->pending = true;
		e->justTriggered = true;
		e->runLen = 0;
		e->rk = kk;
		e->mz = ((1u << kk) - 1u) & kWb;
	}
}

inline uint64_t entropyPrefixBits(const EntState * e)
{
	uint64_t bits = e->bits;
	if (e->pending && !e->justTriggered)
		bits += runCost(e->runLen, e->mz, e->rk);
	return bits;
}

/* One search path: predictor coefficients, reconstruction history, entropy
   state, accumulated squared error and lexicographic rank in its layer. */
struct Path
{
	int16_t coefs[kNumCoefs];
	int32_t hist[5];			// hist[0] = previous reconstruction, .. hist[4] = 5 back
	EntState ent;
	uint64_t sqErr;
	int32_t rank;
};

struct Candidate
{
	Path path;
	uint32_t parent;
	int32_t v;
	int32_t resid;
	uint64_t keyBits;
	int32_t parentRank;
};

inline bool candidateLess(const Candidate & a, const Candidate & b)
{
	if (a.keyBits != b.keyBits)
		return a.keyBits < b.keyBits;
	if (a.path.sqErr != b.path.sqErr)
		return a.path.sqErr < b.path.sqErr;
	if (a.parentRank != b.parentRank)
		return a.parentRank < b.parentRank;
	return a.v < b.v;
}

/* Coefficient adaptation of unpc_block()/pc_block() for numactive == 4.
   del0 starts as the residual (pc value).  Coefficients are int16 exactly as
   in the original code. */
inline void updateCoefs4(int16_t coefs[kNumCoefs], const int32_t b[kNumCoefs],
						 int32_t del0, int32_t sg)
{
	int16_t a0 = coefs[0], a1 = coefs[1], a2 = coefs[2], a3 = coefs[3];

	if (sg > 0)
	{
		int32_t sgn = signOf(b[3]);
		a3 = (int16_t)(a3 - sgn);
		del0 -= 1 * ((sgn * b[3]) >> DENSHIFT_DEFAULT);
		if (del0 > 0)
		{
			sgn = signOf(b[2]);
			a2 = (int16_t)(a2 - sgn);
			del0 -= 2 * ((sgn * b[2]) >> DENSHIFT_DEFAULT);
			if (del0 > 0)
			{
				sgn = signOf(b[1]);
				a1 = (int16_t)(a1 - sgn);
				del0 -= 3 * ((sgn * b[1]) >> DENSHIFT_DEFAULT);
				if (del0 > 0)
					a0 = (int16_t)(a0 - signOf(b[0]));
			}
		}
	}
	else if (sg < 0)
	{
		int32_t sgn = -signOf(b[3]);
		a3 = (int16_t)(a3 - sgn);
		del0 -= 1 * ((sgn * b[3]) >> DENSHIFT_DEFAULT);
		if (del0 < 0)
		{
			sgn = -signOf(b[2]);
			a2 = (int16_t)(a2 - sgn);
			del0 -= 2 * ((sgn * b[2]) >> DENSHIFT_DEFAULT);
			if (del0 < 0)
			{
				sgn = -signOf(b[1]);
				a1 = (int16_t)(a1 - sgn);
				del0 -= 3 * ((sgn * b[1]) >> DENSHIFT_DEFAULT);
				if (del0 < 0)
					a0 = (int16_t)(a0 + signOf(b[0]));
			}
		}
	}

	coefs[0] = a0;
	coefs[1] = a1;
	coefs[2] = a2;
	coefs[3] = a3;
}

/* Apply the decoder's signed 16-bit (chanBits) truncation:
   (v << chanshift) >> chanshift with an arithmetic right shift. */
inline int32_t truncateChanBits(int32_t v)
{
	return ((int32_t)((uint32_t)v << (32 - kChanBits))) >> (32 - kChanBits);
}

/* Compute the residual that makes the decoder reproduce v at position i.
   Returns false only when the candidate cannot be expressed by the decoder
   at all (the entropy coder supports up to a 25-bit magnitude, which is far
   beyond any residual that survives the chanBits truncation).  For i >= 5 it
   also returns the predictor differences b[] for the coefficient update. */
inline bool residualFor(const Path & p, uint32_t i, int32_t v, int32_t * resid,
						int32_t b[kNumCoefs])
{
	if (i == 0)
	{
		*resid = v;
		return true;
	}
	if (i < kNumActive + 1)
	{
		*resid = truncateChanBits(v - p.hist[0]);
		return true;
	}

	int32_t top = p.hist[4];
	b[0] = top - p.hist[0];
	b[1] = top - p.hist[1];
	b[2] = top - p.hist[2];
	b[3] = top - p.hist[3];

	/* Exactly reproduce the int32 arithmetic of the decoder's sum1
	   expression, discarding candidates that would overflow. */
	int64_t s = kDenHalf;
	for (uint32_t k = 0; k < kNumCoefs; k++)
	{
		int64_t prod = (int64_t)p.coefs[k] * (int64_t)b[k];
		if (prod > kInt32Max || prod < kInt32Min)
			return false;
		s -= prod;
		if (s > kInt32Max || s < kInt32Min)
			return false;
	}
	int32_t sum1 = (int32_t)(s >> DENSHIFT_DEFAULT);

	*resid = truncateChanBits(v - top - sum1);
	return true;
}

inline void shiftHist(Path * p, int32_t v)
{
	for (uint32_t t = 4; t > 0; t--)
		p->hist[t] = p->hist[t - 1];
	p->hist[0] = v;
}

/* Write header + residual entropy block + END tag.  Returns the byte count of
   the complete packet through *outBytes.  buf must have at least capacity+64
   bytes of addressable storage (the entropy writer can touch four bytes past
   the current bit position). */
int32_t writeCompressedPacket(const int32_t * residual, uint32_t numSamples,
							  uint32_t frameSize, const int16_t initCoefs[kNumCoefs],
							  uint8_t * buf, uint32_t capacity, uint32_t * outBytes)
{
	BitBuffer bits;
	AGParamRec agParams;
	uint32_t numBits = 0;

	BitBufferInit(&bits, buf, capacity);

	uint32_t partialFrame = (numSamples == frameSize) ? 0 : 1;

	BitBufferWrite(&bits, ID_SCE, 3);
	BitBufferWrite(&bits, 0, 4);				// element instance tag
	BitBufferWrite(&bits, 0, 12);				// reserved header bits
	BitBufferWrite(&bits, (partialFrame << 3) | 0, 4);	// no shift-off, not escape
	if (partialFrame)
		BitBufferWrite(&bits, numSamples, 32);
	BitBufferWrite(&bits, 0, 16);				// mixBits = mixRes = 0
	BitBufferWrite(&bits, (0u << 4) | DENSHIFT_DEFAULT, 8);	// mode 0, denShift 9
	BitBufferWrite(&bits, (4u << 5) | kNumCoefs, 8);		// pbFactor 4, numU 4
	for (uint32_t k = 0; k < kNumCoefs; k++)
		BitBufferWrite(&bits, (uint32_t)(uint16_t)initCoefs[k], 16);

	set_standard_ag_params(&agParams, numSamples, numSamples);
	int32_t status = dyn_comp(&agParams, const_cast<int32_t *>(residual), &bits,
							  (int32_t)numSamples, kChanBits, &numBits);
	if (status != ALAC_noErr)
		return status;

	BitBufferWrite(&bits, ID_END, 3);
	BitBufferByteAlign(&bits, true);

	*outBytes = BitBufferGetPosition(&bits) / 8;
	return ALAC_noErr;
}

uint32_t escapeByteCount(uint32_t numSamples, uint32_t frameSize)
{
	uint32_t partialFrame = (numSamples == frameSize) ? 0 : 1;
	uint32_t bits = 3 + 4 + 12 + 4 + (partialFrame ? 32 : 0) + numSamples * 16 + 3;
	return (bits + 7) / 8;
}

void writeEscapePacket(const int16_t * input, uint32_t numSamples, uint32_t frameSize,
					   uint8_t * buf, uint32_t capacity)
{
	BitBuffer bits;
	uint32_t partialFrame = (numSamples == frameSize) ? 0 : 1;

	BitBufferInit(&bits, buf, capacity);
	BitBufferWrite(&bits, ID_SCE, 3);
	BitBufferWrite(&bits, 0, 4);
	BitBufferWrite(&bits, 0, 12);
	BitBufferWrite(&bits, (partialFrame << 3) | 1, 4);	// escape flag
	if (partialFrame)
		BitBufferWrite(&bits, numSamples, 32);
	for (uint32_t i = 0; i < numSamples; i++)
		BitBufferWrite(&bits, (uint32_t)(uint16_t)input[i], 16);
	BitBufferWrite(&bits, ID_END, 3);
	BitBufferByteAlign(&bits, true);
}

} // namespace

int32_t ALACNearLosslessEncodeMonoPacket(uint8_t * outBuffer, uint32_t outCapacity,
										 const int16_t * input, uint32_t numSamples,
										 uint32_t frameSize, uint32_t maxError,
										 uint32_t beamWidth, uint32_t * outBytes)
{
	if (outBuffer == NULL || outBytes == NULL || input == NULL)
		return kALAC_ParamError;
	if (frameSize < kMinSamples || frameSize > kMaxSamples)
		return kALAC_ParamError;
	if (numSamples < kMinSamples || numSamples > frameSize)
		return kALAC_ParamError;
	if (maxError < 1 || maxError > kMaxErrorCap)
		return kALAC_ParamError;
	if (beamWidth < 1 || beamWidth > kMaxBeam)
		return kALAC_ParamError;
	if (outCapacity == 0)
		return kALAC_ParamError;

	int16_t initCoefs[kNumCoefs];
	init_coefs(initCoefs, DENSHIFT_DEFAULT, (int32_t)kNumCoefs);

	Path first;
	memset(&first, 0, sizeof(first));
	for (uint32_t k = 0; k < kNumCoefs; k++)
		first.coefs[k] = initCoefs[k];
	entropyInit(&first.ent);
	first.sqErr = 0;
	first.rank = 0;

	std::vector<Path> current;
	current.push_back(first);

	std::vector<int16_t> layerV((size_t)numSamples * beamWidth);
	std::vector<int16_t> layerR((size_t)numSamples * beamWidth);
	std::vector<uint16_t> layerParent((size_t)numSamples * beamWidth);

	std::vector<Candidate> candidates;
	candidates.reserve(beamWidth * (2 * maxError + 1) * 2);

	for (uint32_t i = 0; i < numSamples; i++)
	{
		int32_t x = (int32_t)input[i];
		int32_t lo = x - (int32_t)maxError;
		int32_t hi = x + (int32_t)maxError;
		if (lo < -32768) lo = -32768;
		if (hi > 32767) hi = 32767;
		if (lo > hi)
			return kALAC_ParamError;

		candidates.clear();
		for (uint32_t p = 0; p < current.size(); p++)
		{
			const Path & parent = current[p];
			for (int32_t v = lo; v <= hi; v++)
			{
				int32_t b[kNumCoefs];
				int32_t resid = 0;
				if (!residualFor(parent, i, v, &resid, b))
					continue;

				Candidate c;
				c.path = parent;
				c.parent = p;
				c.v = v;
				c.resid = resid;
				c.parentRank = parent.rank;

				entropyAppend(&c.path.ent, resid);
				if (i >= kNumActive + 1)
					updateCoefs4(c.path.coefs, b, resid, signOf(resid));
				shiftHist(&c.path, v);

				int64_t delta = (int64_t)v - (int64_t)x;
				c.path.sqErr += (uint64_t)(delta * delta);
				c.keyBits = entropyPrefixBits(&c.path.ent);
				candidates.push_back(c);
			}
		}

		if (candidates.empty())
			return kALAC_ParamError;

		std::sort(candidates.begin(), candidates.end(), candidateLess);
		if (candidates.size() > beamWidth)
			candidates.resize(beamWidth);

		uint32_t kept = (uint32_t)candidates.size();

		/* Assign lexicographic ranks among the survivors by
		   (parent rank, reconstruction value). */
		std::vector<uint32_t> order(kept);
		for (uint32_t q = 0; q < kept; q++)
			order[q] = q;
		for (uint32_t a = 1; a < kept; a++)
		{
			uint32_t key = order[a];
			uint32_t jj = a;
			while (jj > 0)
			{
				uint32_t prev = order[jj - 1];
				const Candidate & kp = candidates[prev];
				const Candidate & kc = candidates[key];
				bool less = (kp.parentRank < kc.parentRank) ||
							(kp.parentRank == kc.parentRank && kp.v < kc.v);
				if (less)
					break;
				order[jj] = prev;
				jj--;
			}
			order[jj] = key;
		}
		for (uint32_t r = 0; r < kept; r++)
			candidates[order[r]].path.rank = (int32_t)r;

		current.assign(candidates.size(), Path());
		for (uint32_t q = 0; q < kept; q++)
		{
			current[q] = candidates[q].path;
			size_t slot = (size_t)i * beamWidth + q;
			layerV[slot] = candidates[q].v;
			layerR[slot] = (int16_t)candidates[q].resid;
			layerParent[slot] = (uint16_t)candidates[q].parent;
		}
	}

	uint32_t finalCount = (uint32_t)current.size();
	if (finalCount == 0)
		return kALAC_ParamError;

	/* Scratch space comfortably above any possible packet size. */
	uint32_t scratchBytes = numSamples * 5 + 64;
	if (scratchBytes < outCapacity)
		scratchBytes = outCapacity;
	scratchBytes += 64;

	std::vector<uint8_t> work(scratchBytes, 0);
	std::vector<int32_t> residual(numSamples, 0);

	/* First pass: measure each surviving path as a real complete packet. */
	uint32_t bestIndex = 0;
	uint32_t bestBytes = 0xffffffffu;
	uint64_t bestErr = 0;
	int32_t bestRank = 0;
	bool haveBest = false;

	for (uint32_t q = 0; q < finalCount; q++)
	{
		uint32_t idx = q;
		for (uint32_t i = numSamples; i-- > 0; )
		{
			size_t slot = (size_t)i * beamWidth + idx;
			residual[i] = (int32_t)layerR[slot];
			idx = (uint32_t)layerParent[slot];
		}

		uint32_t bytes = 0;
		if (writeCompressedPacket(residual.data(), numSamples, frameSize, initCoefs,
								  work.data(), scratchBytes, &bytes) != ALAC_noErr)
			continue;

		const Path & fp = current[q];
		bool better = false;
		if (!haveBest)
			better = true;
		else if (bytes < bestBytes)
			better = true;
		else if (bytes == bestBytes && fp.sqErr < bestErr)
			better = true;
		else if (bytes == bestBytes && fp.sqErr == bestErr && fp.rank < bestRank)
			better = true;

		if (better)
		{
			haveBest = true;
			bestBytes = bytes;
			bestErr = fp.sqErr;
			bestRank = fp.rank;
			bestIndex = q;
		}
	}

	if (!haveBest)
		return kALAC_ParamError;

	uint32_t escapeBytes = escapeByteCount(numSamples, frameSize);
	if (escapeBytes <= bestBytes)
	{
		if (escapeBytes > outCapacity)
			return kALAC_ParamError;
		std::vector<uint8_t> escape(scratchBytes, 0);
		writeEscapePacket(input, numSamples, frameSize, escape.data(), scratchBytes);
		memcpy(outBuffer, escape.data(), escapeBytes);
		*outBytes = escapeBytes;
		return ALAC_noErr;
	}

	if (bestBytes > outCapacity)
		return kALAC_ParamError;

	/* Backtrack the winner and write the real packet into the output. */
	uint32_t idx = bestIndex;
	for (uint32_t i = numSamples; i-- > 0; )
	{
		size_t slot = (size_t)i * beamWidth + idx;
		residual[i] = (int32_t)layerR[slot];
		idx = (uint32_t)layerParent[slot];
	}

	uint32_t written = 0;
	work.assign(scratchBytes, 0);
	if (writeCompressedPacket(residual.data(), numSamples, frameSize, initCoefs,
							  work.data(), scratchBytes, &written) != ALAC_noErr)
		return kALAC_ParamError;
	if (written != bestBytes)
		return kALAC_ParamError;

	memcpy(outBuffer, work.data(), written);
	*outBytes = written;
	return ALAC_noErr;
}
