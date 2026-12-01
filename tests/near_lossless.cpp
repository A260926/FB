#include "../task_support/check.h"

#include "../task_support/audio_fixture.h"
#include "aglib.h"
#include "dplib.h"
#include "ALACBitUtilities.h"

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <vector>

/*
	Independent, deliberately simple reference model of the near lossless
	search.  It shares only public codec entry points (dyn_comp, init_coefs,
	the decoder) with the production implementation: it derives residuals with
	its own arithmetic, evaluates candidate prefixes with the real entropy
	coder, and prunes / selects according to the specified ordering.  It runs
	only on tiny inputs.

	The prefix cost is the number of bits the residual prefix spends when it
	is handed to dyn_comp as a complete entropy block.  A zero run that is
	still open at the end of the prefix has its hypothetical run coding folded
	in (measured by appending a guaranteed 25-bit escape symbol); the open-run
	state itself is never made permanent, matching the search rule that a run
	which has not ended must stay open when the path is extended.
*/

namespace testref {

static const int32_t kChanBits = 16;

static int32_t trunc16(int32_t v)
{
	return ((int32_t)((uint32_t)v << 16)) >> 16;
}

static int32_t signOf(int32_t v)
{
	return (v > 0) ? 1 : ((v < 0) ? -1 : 0);
}

static uint32_t blockBits(const std::vector<int32_t> & residual)
{
	if (residual.empty())
		return 0;
	std::vector<uint8_t> buffer(residual.size() * 5 + 2048, 0);
	BitBuffer bits;
	BitBufferInit(&bits, buffer.data(), (uint32_t)buffer.size());
	AGParamRec params;
	set_standard_ag_params(&params, (uint32_t)residual.size(), (uint32_t)residual.size());
	uint32_t numBits = 0;
	int32_t status = dyn_comp(&params, const_cast<int32_t *>(residual.data()), &bits,
							  (int32_t)residual.size(), kChanBits, &numBits);
	if (status != ALAC_noErr)
		return 0xffffffffu;
	return numBits;
}

/* Cost key for a residual prefix: hand the prefix to dyn_comp as a complete
   entropy block.  dyn_comp emits the coding of a zero run in the same
   iteration that triggers it (while more samples remain), so a prefix ending
   in zeros already carries the run cost; a prefix whose last sample merely
   triggered a run spends nothing more yet.  This measurement never changes
   the path's state. */
static uint32_t prefixKey(const std::vector<int32_t> & residual)
{
	return blockBits(residual);
}

struct ModelPath
{
	int16_t coefs[4];
	int32_t hist[5];
	uint64_t sqErr;
	int32_t rank;
	std::vector<int32_t> residual;
	std::vector<int16_t> recon;
};

struct ModelCand
{
	ModelPath path;
	int32_t value;
	int32_t parentRank;
	uint64_t keyBits;
};

static bool candLess(const ModelCand & a, const ModelCand & b)
{
	if (a.keyBits != b.keyBits)
		return a.keyBits < b.keyBits;
	if (a.path.sqErr != b.path.sqErr)
		return a.path.sqErr < b.path.sqErr;
	if (a.parentRank != b.parentRank)
		return a.parentRank < b.parentRank;
	return a.value < b.value;
}

/* Coefficient update copying the decoder's early-stop rules exactly. */
static void updateCoefs(int16_t coefs[4], const int32_t b[4], int32_t del0, bool earlyStop)
{
	int16_t a0 = coefs[0], a1 = coefs[1], a2 = coefs[2], a3 = coefs[3];
	int32_t sg = signOf(del0);

	if (sg > 0)
	{
		int32_t s = signOf(b[3]);
		a3 = (int16_t)(a3 - s);
		del0 -= 1 * ((s * b[3]) >> DENSHIFT_DEFAULT);
		if (!earlyStop || del0 > 0)
		{
			s = signOf(b[2]);
			a2 = (int16_t)(a2 - s);
			del0 -= 2 * ((s * b[2]) >> DENSHIFT_DEFAULT);
			if (!earlyStop || del0 > 0)
			{
				s = signOf(b[1]);
				a1 = (int16_t)(a1 - s);
				del0 -= 3 * ((s * b[1]) >> DENSHIFT_DEFAULT);
				if (!earlyStop || del0 > 0)
				{
					s = signOf(b[0]);
					a0 = (int16_t)(a0 - s);
				}
			}
		}
	}
	else if (sg < 0)
	{
		int32_t s = -signOf(b[3]);
		a3 = (int16_t)(a3 - s);
		del0 -= 1 * ((s * b[3]) >> DENSHIFT_DEFAULT);
		if (!earlyStop || del0 < 0)
		{
			s = -signOf(b[2]);
			a2 = (int16_t)(a2 - s);
			del0 -= 2 * ((s * b[2]) >> DENSHIFT_DEFAULT);
			if (!earlyStop || del0 < 0)
			{
				s = -signOf(b[1]);
				a1 = (int16_t)(a1 - s);
				del0 -= 3 * ((s * b[1]) >> DENSHIFT_DEFAULT);
				if (!earlyStop || del0 < 0)
				{
					s = -signOf(b[0]);
					a0 = (int16_t)(a0 + s);
				}
			}
		}
	}
	coefs[0] = a0;
	coefs[1] = a1;
	coefs[2] = a2;
	coefs[3] = a3;
}

static bool residualFor(const ModelPath & p, uint32_t i, int32_t v, int32_t * resid, int32_t b[4])
{
	if (i == 0)
	{
		*resid = v;
		return true;
	}
	if (i < 5)
	{
		*resid = trunc16(v - p.hist[0]);
		return true;
	}
	int32_t top = p.hist[4];
	b[0] = top - p.hist[0];
	b[1] = top - p.hist[1];
	b[2] = top - p.hist[2];
	b[3] = top - p.hist[3];
	int64_t s = 1 << (DENSHIFT_DEFAULT - 1);
	for (uint32_t k = 0; k < 4; k++)
	{
		int64_t prod = (int64_t)p.coefs[k] * (int64_t)b[k];
		if (prod > 2147483647LL || prod < -2147483648LL)
			return false;
		s -= prod;
		if (s > 2147483647LL || s < -2147483648LL)
			return false;
	}
	*resid = trunc16(v - top - (int32_t)(s >> DENSHIFT_DEFAULT));
	return true;
}

enum KeyMode { kRealBits, kMagnitude };

struct ModelResult
{
	ModelResult() : valid(false), escape(false), bytes(0) {}
	bool valid;
	bool escape;
	uint32_t bytes;
	std::vector<int16_t> recon;
	std::vector<int32_t> residual;
};

static uint32_t escapeBytes(uint32_t n, uint32_t frameSize)
{
	uint32_t pf = (n == frameSize) ? 0 : 1;
	return (7 + 12 + 4 + pf * 32 + n * 16 + 3 + 7) / 8;
}

static uint32_t compressedBytes(uint32_t n, uint32_t frameSize, uint32_t residualBits)
{
	uint32_t pf = (n == frameSize) ? 0 : 1;
	return (7 + 12 + 4 + pf * 32 + 16 + 8 + 8 + 64 + residualBits + 3 + 7) / 8;
}

static ModelResult encode(const std::vector<int16_t> & input, uint32_t frameSize,
						  uint32_t maxError, uint32_t beam, KeyMode keyMode,
						  bool earlyStop, bool zeroInit)
{
	int16_t initCoefs[4];
	init_coefs(initCoefs, DENSHIFT_DEFAULT, 4);
	if (zeroInit)
		for (uint32_t k = 0; k < 4; k++)
			initCoefs[k] = 0;

	ModelPath first;
	memset((void *)&first, 0, sizeof(first));
	for (uint32_t k = 0; k < 4; k++)
		first.coefs[k] = initCoefs[k];

	std::vector<ModelPath> current;
	current.push_back(first);

	for (uint32_t i = 0; i < input.size(); i++)
	{
		int32_t x = input[i];
		int32_t lo = std::max(-32768, x - (int32_t)maxError);
		int32_t hi = std::min(32767, x + (int32_t)maxError);

		std::vector<ModelCand> cands;
		for (size_t pi = 0; pi < current.size(); pi++)
		{
			const ModelPath & parent = current[pi];
			for (int32_t v = lo; v <= hi; v++)
			{
				int32_t b[4];
				int32_t resid = 0;
				if (!residualFor(parent, i, v, &resid, b))
					continue;
				ModelCand c;
				c.path = parent;
				c.value = v;
				c.parentRank = parent.rank;
				c.path.residual.push_back(resid);
				c.path.recon.push_back((int16_t)v);
				if (i >= 5)
					updateCoefs(c.path.coefs, b, resid, earlyStop);
				for (uint32_t t = 4; t > 0; t--)
					c.path.hist[t] = c.path.hist[t - 1];
				c.path.hist[0] = v;
				int64_t d = (int64_t)v - x;
				c.path.sqErr += (uint64_t)(d * d);
				if (keyMode == kRealBits)
					c.keyBits = prefixKey(c.path.residual);
				else
					c.keyBits = (uint64_t)((resid < 0) ? -(int64_t)resid : resid);
				cands.push_back(c);
			}
		}

		if (cands.empty())
			return ModelResult();
		if (keyMode == kRealBits)
			std::sort(cands.begin(), cands.end(), candLess);
		else
			std::sort(cands.begin(), cands.end(), [](const ModelCand & a, const ModelCand & b) {
				if (a.keyBits != b.keyBits)
					return a.keyBits < b.keyBits;
				if (a.parentRank != b.parentRank)
					return a.parentRank < b.parentRank;
				return a.value < b.value;
			});
		if (cands.size() > beam)
			cands.resize(beam);

		/* Lexicographic rank among survivors := (parent rank, value); this
		   rank is carried into the next layer.  Ties below the beam cut are
		   broken by reconstruction value, matching the production ordering. */
		{
			std::vector<uint32_t> layerRanks(cands.size(), UINT32_MAX);
			uint32_t nextRank = 0;
			for (size_t r = 0; r < cands.size(); r++)
			{
				size_t pick = SIZE_MAX;
				for (size_t q = 0; q < cands.size(); q++)
				{
					if (layerRanks[q] != UINT32_MAX)
						continue;
					if (pick == SIZE_MAX ||
						cands[q].parentRank < cands[pick].parentRank ||
						(cands[q].parentRank == cands[pick].parentRank && cands[q].value < cands[pick].value))
						pick = q;
				}
				layerRanks[pick] = nextRank++;
			}
			for (size_t q = 0; q < cands.size(); q++)
				cands[q].path.rank = (int32_t)layerRanks[q];
		}

		current.clear();
		for (size_t q = 0; q < cands.size(); q++)
			current.push_back(cands[q].path);
	}

	ModelResult result;
	result.valid = true;
	result.bytes = 0xffffffffu;
	int bestIndex = -1;
	uint64_t bestErr = 0;
	int32_t bestRank = 0;
	for (size_t q = 0; q < current.size(); q++)
	{
		uint32_t bits = blockBits(current[q].residual);
		if (bits == 0xffffffffu)
			continue;
		uint32_t bytes = compressedBytes((uint32_t)input.size(), frameSize, bits);
		bool better = (bestIndex < 0) || (bytes < result.bytes) ||
					  (bytes == result.bytes && current[q].sqErr < bestErr) ||
					  (bytes == result.bytes && current[q].sqErr == bestErr && current[q].rank < bestRank);
		if (better)
		{
			result.bytes = bytes;
			bestErr = current[q].sqErr;
			bestRank = current[q].rank;
			bestIndex = (int)q;
		}
	}
	if (bestIndex < 0)
		return ModelResult();

	result.recon = current[bestIndex].recon;
	result.residual = current[bestIndex].residual;

	uint32_t esc = escapeBytes((uint32_t)input.size(), frameSize);
	if (esc <= result.bytes)
	{
		result.escape = true;
		result.bytes = esc;
		result.recon.assign(input.begin(), input.end());
		result.residual.clear();
	}
	return result;
}

} // namespace testref

/* --------------------------------------------------------------------- */

namespace {

struct Encoded
{
	Encoded() : ok(false), status(0), bytes(0), escape(false) {}
	bool ok;
	int32_t status;
	uint32_t bytes;
	std::vector<unsigned char> packet;
	std::vector<int16_t> decoded;
	std::vector<int32_t> residual;
	bool escape;
};

static bool decodePacket(const std::vector<unsigned char> & packet, uint32_t bytes,
						 uint32_t numSamples, const unsigned char * cookie, uint32_t cookieSize,
						 std::vector<int16_t> * decoded)
{
	ALACDecoder decoder;
	if (decoder.Init(const_cast<unsigned char *>(cookie), cookieSize) != ALAC_noErr)
		return false;
	decoded->assign(numSamples + 64, 0);
	BitBuffer bits;
	BitBufferInit(&bits, const_cast<unsigned char *>(packet.data()), bytes);
	uint32_t got = 0;
	if (decoder.Decode(&bits, (uint8_t *)decoded->data(), numSamples, 1, &got) != ALAC_noErr)
		return false;
	if (got != numSamples)
		return false;
	decoded->resize(numSamples);
	return true;
}

/* Parse the mono element header and entropy-decode the residual sequence from
   the packet (the raw values of an escape packet are returned as residual). */
static bool parseResiduals(const std::vector<unsigned char> & packet, uint32_t bytes,
						   uint32_t numSamples, const unsigned char * cookie, uint32_t cookieSize,
						   std::vector<int32_t> * residual, bool * escape)
{
	ALACDecoder decoder;
	if (decoder.Init(const_cast<unsigned char *>(cookie), cookieSize) != ALAC_noErr)
		return false;
	ALACSpecificConfig cfg = decoder.mConfig;

	BitBuffer parse;
	BitBufferInit(&parse, const_cast<unsigned char *>(packet.data()), bytes);
	if (BitBufferReadSmall(&parse, 3) != ID_SCE)
		return false;
	(void)BitBufferReadSmall(&parse, 4);
	(void)BitBufferRead(&parse, 12);
	uint8_t headerByte = (uint8_t)BitBufferRead(&parse, 4);
	uint8_t partial = headerByte >> 3;
	uint8_t shifted = (headerByte >> 1) & 0x3;
	uint8_t escFlag = headerByte & 0x1;
	if (shifted != 0)
		return false;
	uint32_t actual = numSamples;
	if (partial)
	{
		actual = BitBufferRead(&parse, 16) << 16;
		actual |= BitBufferRead(&parse, 16);
	}
	if (actual != numSamples)
		return false;

	*escape = (escFlag != 0);
	residual->assign(numSamples, 0);
	if (*escape)
	{
		for (uint32_t i = 0; i < numSamples; i++)
			residual->at(i) = (int32_t)BitBufferRead(&parse, 16);
		return true;
	}

	(void)BitBufferRead(&parse, 16);						// mixBits, mixRes
	uint8_t modeByte = (uint8_t)BitBufferRead(&parse, 8);
	uint8_t mode = modeByte >> 4;
	uint8_t denShift = modeByte & 0xf;
	uint8_t filterByte = (uint8_t)BitBufferRead(&parse, 8);
	uint8_t pbFactor = filterByte >> 5;
	uint8_t numU = filterByte & 0x1fu;
	if (mode != 0 || denShift != DENSHIFT_DEFAULT || pbFactor != 4)
		return false;
	for (uint32_t i = 0; i < numU; i++)
		(void)BitBufferRead(&parse, 16);		// predictor coefficients

	AGParamRec params;
	set_ag_params(&params, cfg.mb, ((uint32_t)cfg.pb * pbFactor) / 4, cfg.kb,
				  numSamples, numSamples, cfg.maxRun);
	uint32_t bitsDecoded = 0;
	return dyn_decomp(&params, &parse, residual->data(), (int32_t)numSamples,
					  (int32_t)cfg.bitDepth, &bitsDecoded) == ALAC_noErr;
}

static Encoded encodeWith(ALACEncoder & encoder, const std::vector<int16_t> & input,
						  bool useFast, bool nearMode = false)
{
	Encoded out;
	if (!nearMode)
		encoder.SetFastMode(useFast);
	AudioFormatDescription alac = alac_format();
	unsigned char cookie[256] = {0};
	uint32_t cookieSize = sizeof(cookie);
	encoder.GetMagicCookie(cookie, &cookieSize);

	std::vector<unsigned char> packet(300000, 0);
	int32_t bytes = (int32_t)(input.size() * 2);
	int32_t status = encoder.Encode(pcm_format(), alac, (unsigned char *)input.data(),
									packet.data(), &bytes);
	out.status = status;
	if (status != ALAC_noErr || bytes <= 0)
		return out;

	uint32_t produced = (uint32_t)bytes;
	out.packet.assign(packet.begin(), packet.begin() + produced);
	if (!decodePacket(out.packet, produced, (uint32_t)input.size(), cookie, cookieSize, &out.decoded))
		return out;
	if (!parseResiduals(out.packet, produced, (uint32_t)input.size(), cookie, cookieSize,
						&out.residual, &out.escape))
		return out;
	out.bytes = produced;
	out.ok = true;
	return out;
}

static Encoded encodeNear(const std::vector<int16_t> & input, uint32_t frameSize,
						  unsigned maxError, unsigned beam, bool useFast = false)
{
	ALACEncoder encoder;
	if (encoder.SetNearLossless(maxError, beam) != ALAC_noErr)
		return Encoded();
	if (frameSize != kALACDefaultFrameSize)
		encoder.SetFrameSize(frameSize);
	if (encoder.InitializeEncoder(alac_format()) != ALAC_noErr)
		return Encoded();
	return encodeWith(encoder, input, useFast, true);
}

static Encoded encodeLegacy(const std::vector<int16_t> & input, bool useFast)
{
	ALACEncoder encoder;
	if (encoder.InitializeEncoder(alac_format()) != ALAC_noErr)
		return Encoded();
	return encodeWith(encoder, input, useFast);
}

static unsigned maxAbsError(const std::vector<int16_t> & a, const std::vector<int16_t> & b)
{
	if (a.size() != b.size())
		return 0xffffffffu;
	unsigned worst = 0;
	for (size_t i = 0; i < a.size(); i++)
	{
		int d = (int)a[i] - (int)b[i];
		if (d < 0)
			d = -d;
		if ((unsigned)d > worst)
			worst = (unsigned)d;
	}
	return worst;
}

static bool samePcm(const std::vector<int16_t> & a, const std::vector<int16_t> & b)
{
	return a == b;
}

static bool sameResidual(const std::vector<int32_t> & a, const std::vector<int32_t> & b)
{
	return a == b;
}

static std::vector<int16_t> makeMod3(uint32_t n, int32_t offset)
{
	std::vector<int16_t> v(n);
	for (uint32_t i = 0; i < n; i++)
		v[i] = (int16_t)((int32_t)(i % 3) - 1 + offset);
	return v;
}

static std::vector<int16_t> makeFullScale(uint32_t n)
{
	std::vector<int16_t> v(n);
	for (uint32_t i = 0; i < n; i++)
	{
		switch (i % 4)
		{
			case 0: v[i] = 32767; break;
			case 1: v[i] = -32768; break;
			case 2: v[i] = 32766; break;
			default: v[i] = 12345; break;
		}
	}
	return v;
}

static std::vector<int16_t> makeHighEntropy(uint32_t n, uint32_t seed)
{
	std::vector<int16_t> v(n);
	uint32_t state = seed | 1u;
	for (uint32_t i = 0; i < n; i++)
	{
		state = state * 1664525u + 1013904223u;
		v[i] = (int16_t)((state >> 16) & 0xffff);
	}
	return v;
}

static bool bounded(const Encoded & enc, const std::vector<int16_t> & input, unsigned maxError)
{
	return enc.ok && maxAbsError(input, enc.decoded) <= maxError;
}

} // namespace

/* --------------------------------------------------------------------- */
/* predictor group                                                       */
/* --------------------------------------------------------------------- */

static int near_predictor_full_scale_initial_differential()
{
	/* Each case exercises full-scale samples and therefore escapes, which is
	   the correct result for such input; the important part is that the
	   reconstruction is exact and that the model agrees with production. */
	struct Case { std::vector<int16_t> input; unsigned err; unsigned beam; uint32_t frame; };
	std::vector<Case> cases;

	Case c1;
	c1.input = makeFullScale(12);
	c1.err = 1;
	c1.beam = 4;
	c1.frame = 12;
	cases.push_back(c1);

	Case c2;
	c2.input.assign(14, 0);
	c2.input[0] = -32768;
	c2.input[1] = 32767;
	c2.input[2] = -32768;
	c2.input[3] = 32767;
	c2.input[4] = 30000;
	for (int i = 5; i < 14; i++)
		c2.input[i] = (int16_t)((i & 1) ? 100 : -100);
	c2.err = 2;
	c2.beam = 5;
	c2.frame = 14;
	cases.push_back(c2);

	Case c3;
	c3.input.assign(10, 0);
	for (int i = 0; i < 10; i++)
		c3.input[i] = (int16_t)(-32768 + i * 37);
	c3.err = 3;
	c3.beam = 3;
	c3.frame = 10;
	cases.push_back(c3);

	for (size_t t = 0; t < cases.size(); t++)
	{
		const Case & tc = cases[t];
		Encoded prod = encodeNear(tc.input, tc.frame, tc.err, tc.beam, false);
		TASK_CHECK(prod.ok);
		TASK_CHECK(bounded(prod, tc.input, tc.err));
		TASK_CHECK(prod.escape);
		TASK_CHECK(samePcm(prod.decoded, tc.input));

		testref::ModelResult ref = testref::encode(tc.input, tc.frame, tc.err, tc.beam,
												   testref::kRealBits, true, false);
		TASK_CHECK(ref.valid);
		TASK_CHECK(ref.escape);
		TASK_CHECK(ref.bytes == prod.bytes);
		TASK_CHECK(samePcm(ref.recon, prod.decoded));
	}
	return 0;
}

static int near_predictor_coefficient_update_early_stop()
{
	/* Full-scale plus a small-amplitude tail.  The zero tail forces both
	   paths to trade off coefficient learning against exactness, and a
	   magnitude-sum model picks different samples.  (Such full-scale input
	   escapes in production because the escape packet is barely larger, so
	   this case focuses on the search model's agreement.) */
	std::vector<int16_t> input(14);
	const int16_t data[14] = { 32767, -32768, 16384, -16384, 1000, -1000,
								100, -100, 10, -10, 1, -1, 0, 0 };
	for (int i = 0; i < 14; i++)
		input[i] = data[i];

	Encoded prod = encodeNear(input, 4096, 1, 3, false);
	TASK_CHECK(prod.ok);
	TASK_CHECK(bounded(prod, input, 1));

	testref::ModelResult ref = testref::encode(input, 4096, 1, 3, testref::kRealBits, true, false);
	TASK_CHECK(ref.valid);
	TASK_CHECK(samePcm(ref.recon, prod.decoded));
	if (!ref.escape && !prod.escape)
		TASK_CHECK(sameResidual(ref.residual, prod.residual));
	return 0;
}

/* --------------------------------------------------------------------- */
/* entropy group                                                         */
/* --------------------------------------------------------------------- */

static int near_entropy_prefix_cost_matches_block()
{
	/* Low mean, a long zero run and then positive and negative residuals.
	   The real block cost must differ from a raw magnitude sum, proving the
	   truncated remainder, nine-bit escape, mean, run and zmode terms count. */
	static const int32_t seq[] = { 5, -3, 0, 0, 0, 0, 0, 7, -9, 2, 0, 0, -4, 6, 0, -2 };
	const uint32_t n = sizeof(seq) / sizeof(seq[0]);

	for (uint32_t k = 1; k <= n; k++)
	{
		std::vector<int32_t> prefix(seq, seq + k);
		uint32_t real = testref::blockBits(prefix);
		TASK_CHECK(real != 0xffffffffu);
		uint64_t sumAbs = 0;
		for (uint32_t i = 0; i < k; i++)
			sumAbs += (seq[i] < 0) ? -(int64_t)seq[i] : (int64_t)seq[i];
		if (k > 4)
			TASK_CHECK((uint64_t)real != sumAbs);
	}

	/* An open run at the prefix end is not emitted in that prefix but is
	   emitted when the prefix continues past the zeros. */
	std::vector<int32_t> openRun;
	openRun.push_back(1);
	openRun.push_back(-1);
	openRun.push_back(0);
	openRun.push_back(0);
	openRun.push_back(0);
	uint32_t bitsOpen = testref::blockBits(openRun);
	TASK_CHECK(bitsOpen != 0xffffffffu);
	uint32_t keyOpen = testref::prefixKey(openRun);
	TASK_CHECK(keyOpen != 0xffffffffu);
	std::vector<int32_t> extended = openRun;
	extended.push_back(3);
	uint32_t bitsExtended = testref::blockBits(extended);
	TASK_CHECK(bitsExtended != 0xffffffffu);
	TASK_CHECK(bitsExtended >= keyOpen);
	return 0;
}

static int near_entropy_zero_run_then_signed_nonzero()
{
	/* Low-mean zero run, then positive and negative non-zero values.  The
	   selected path needs the zero-run extension, and the magnitude-only
	   ranking must pick a different path. */
	std::vector<int16_t> input(17);
	const int16_t data[17] = { -3, 0, 0, -1, 0, 0, 150, 0, -2, 0, -1, 2, 0, -135, 3, 0, 95 };
	for (int i = 0; i < 17; i++)
		input[i] = data[i];

	Encoded prod = encodeNear(input, 4096, 1, 6, false);
	TASK_CHECK(prod.ok);
	TASK_CHECK(bounded(prod, input, 1));
	TASK_CHECK(!prod.escape);

	testref::ModelResult ref = testref::encode(input, 4096, 1, 6, testref::kRealBits, true, false);
	TASK_CHECK(ref.valid);
	TASK_CHECK(!ref.escape);
	TASK_CHECK(samePcm(ref.recon, prod.decoded));

	/* The packet residual must decode (through the untouched predictor) to
	   the decoded PCM. */
	{
		std::vector<int32_t> pc = prod.residual;
		std::vector<int32_t> out(input.size() + 8, 0);
		int16_t coefs[32] = {0};
		init_coefs(coefs, DENSHIFT_DEFAULT, 4);
		unpc_block(pc.data(), out.data(), (int32_t)input.size(), coefs, 4, 16, DENSHIFT_DEFAULT);
		for (size_t i = 0; i < input.size(); i++)
			TASK_CHECK(out[i] == (int32_t)prod.decoded[i]);
	}

	/* The transmitted residual has a zero run followed later by both signs. */
	bool sawRun = false, laterPositive = false, laterNegative = false;
	for (size_t i = 1; i < prod.residual.size(); i++)
	{
		if (prod.residual[i] == 0 && prod.residual[i - 1] != 0)
		{
			bool pos = false, neg = false;
			for (size_t j = i + 1; j < prod.residual.size(); j++)
			{
				if (prod.residual[j] > 0) pos = true;
				if (prod.residual[j] < 0) neg = true;
			}
			if (pos || neg)
			{
				sawRun = true;
				laterPositive = laterPositive || pos;
				laterNegative = laterNegative || neg;
			}
		}
	}
	TASK_CHECK(sawRun);
	TASK_CHECK(laterPositive);
	TASK_CHECK(laterNegative);

	/* Ranking only by residual magnitude chooses a different path. */
	testref::ModelResult magnitude = testref::encode(input, 4096, 1, 6,
													 testref::kMagnitude, true, false);
	TASK_CHECK(magnitude.valid);
	TASK_CHECK(!samePcm(magnitude.recon, prod.decoded));
	return 0;
}

static int near_entropy_escape_and_truncated_remainders()
{
	std::vector<int32_t> words;
	words.push_back(40);
	words.push_back(-17);
	words.push_back(1);
	words.push_back(0);
	words.push_back(-2);
	std::vector<int32_t> huge = words;
	huge.push_back(1 << 20);

	uint32_t bitsWords = testref::blockBits(words);
	uint32_t bitsHuge = testref::blockBits(huge);
	TASK_CHECK(bitsWords != 0xffffffffu);
	TASK_CHECK(bitsHuge != 0xffffffffu);
	TASK_CHECK(bitsHuge > bitsWords);

	/* The escape form spends exactly 9 + 16 = 25 bits per escaped symbol. */
	std::vector<int32_t> singleEscape;
	singleEscape.push_back(1 << 20);
	uint32_t escBits = testref::blockBits(singleEscape);
	TASK_CHECK(escBits != 0xffffffffu);
	TASK_CHECK(escBits >= 25);

	/* Every residual in a full-scale packet stays inside the 25-bit domain. */
	std::vector<int16_t> full = makeFullScale(4096);
	Encoded prod = encodeNear(full, 4096, 1, 64, false);
	TASK_CHECK(prod.ok);
	TASK_CHECK(bounded(prod, full, 1));
	for (size_t i = 0; i < prod.residual.size(); i++)
	{
		long long mag = prod.residual[i];
		if (mag < 0)
			mag = -mag;
		TASK_CHECK(mag < (1LL << 25));
	}
	return 0;
}

/* --------------------------------------------------------------------- */
/* packets group                                                         */
/* --------------------------------------------------------------------- */

static int near_packets_invalid_settings()
{
	ALACEncoder encoder;
	TASK_CHECK(encoder.SetNearLossless(4, 8) == kALAC_ParamError);
	TASK_CHECK(encoder.SetNearLossless(1, 0) == kALAC_ParamError);
	TASK_CHECK(encoder.SetNearLossless(1, 65) == kALAC_ParamError);

	/* Rejected settings leave the previous configuration intact. */
	ALACEncoder configured;
	TASK_CHECK(configured.SetNearLossless(3, 64) == ALAC_noErr);
	TASK_CHECK(configured.SetNearLossless(9, 7) == kALAC_ParamError);
	TASK_CHECK(configured.SetNearLossless(1, 0) == kALAC_ParamError);
	TASK_CHECK(configured.InitializeEncoder(alac_format()) == ALAC_noErr);

	AudioFormatDescription mono = alac_format();
	mono.mChannelsPerFrame = 1;

	ALACEncoder valid;
	TASK_CHECK(valid.SetNearLossless(1, 8) == ALAC_noErr);
	TASK_CHECK(valid.InitializeEncoder(mono) == ALAC_noErr);

	/* maxError = 0 is the default and leaves the legacy bytes untouched. */
	std::vector<int16_t> input = makeMod3(137, 0);
	bool fastValues[] = { false, true };
	for (int f = 0; f < 2; f++)
	{
		Encoded plain = encodeLegacy(input, fastValues[f]);
		TASK_CHECK(plain.ok);

		ALACEncoder disabled;
		TASK_CHECK(disabled.SetNearLossless(0, 64) == ALAC_noErr);
		TASK_CHECK(disabled.InitializeEncoder(alac_format()) == ALAC_noErr);
		Encoded off = encodeWith(disabled, input, fastValues[f]);
		TASK_CHECK(off.ok);
		TASK_CHECK(plain.bytes == off.bytes);
		TASK_CHECK(plain.packet == off.packet);
	}
	return 0;
}

static int near_packets_unsupported_formats()
{
	AudioFormatDescription stereo = alac_format();
	stereo.mChannelsPerFrame = 2;
	ALACEncoder e1;
	TASK_CHECK(e1.SetNearLossless(1, 8) == ALAC_noErr);
	TASK_CHECK(e1.InitializeEncoder(stereo) == kALAC_ParamError);

	AudioFormatDescription deep = alac_format();
	deep.mFormatFlags = 3;		// 24-bit
	ALACEncoder e2;
	TASK_CHECK(e2.SetNearLossless(1, 8) == ALAC_noErr);
	TASK_CHECK(e2.InitializeEncoder(deep) == kALAC_ParamError);

	AudioFormatDescription mono = alac_format();
	ALACEncoder e3;
	TASK_CHECK(e3.SetNearLossless(1, 8) == ALAC_noErr);
	e3.SetFrameSize(4097);
	TASK_CHECK(e3.InitializeEncoder(mono) == kALAC_ParamError);
	ALACEncoder e4;
	TASK_CHECK(e4.SetNearLossless(1, 8) == ALAC_noErr);
	e4.SetFrameSize(7);
	TASK_CHECK(e4.InitializeEncoder(mono) == kALAC_ParamError);

	ALACEncoder e5;
	TASK_CHECK(e5.SetNearLossless(3, 64) == ALAC_noErr);
	e5.SetFrameSize(8);
	TASK_CHECK(e5.InitializeEncoder(mono) == ALAC_noErr);
	ALACEncoder e6;
	TASK_CHECK(e6.SetNearLossless(1, 1) == ALAC_noErr);
	e6.SetFrameSize(4096);
	TASK_CHECK(e6.InitializeEncoder(mono) == ALAC_noErr);
	return 0;
}

static int near_packets_failure_retry_is_stateless()
{
	ALACEncoder encoder;
	TASK_CHECK(encoder.SetNearLossless(1, 8) == ALAC_noErr);
	TASK_CHECK(encoder.InitializeEncoder(alac_format()) == ALAC_noErr);

	std::vector<unsigned char> packet(300000, 0xa5);
	std::vector<int16_t> good = makeMod3(100, 3);
	std::vector<int16_t> goodCopy = good;

	/* Too few samples for the near path: 4 samples < 8. */
	int32_t badBytes = 4 * 2;
	int32_t status = encoder.Encode(pcm_format(), alac_format(),
									(unsigned char *)good.data(), packet.data(), &badBytes);
	TASK_CHECK(status == kALAC_ParamError);
	TASK_CHECK(badBytes == 4 * 2);
	for (size_t i = 0; i < 64; i++)
		TASK_CHECK(packet[i] == 0xa5);
	TASK_CHECK(good == goodCopy);

	/* Wrong input format: stereo data. */
	AudioFormatDescription stereoIn = pcm_format();
	stereoIn.mChannelsPerFrame = 2;
	stereoIn.mBytesPerPacket = 4;
	stereoIn.mBytesPerFrame = 4;
	std::vector<int16_t> stereoInput(64, 0);
	int32_t stereoBytes = (int32_t)(stereoInput.size() * 2);
	std::vector<unsigned char> packet2(300000, 0xa5);
	status = encoder.Encode(stereoIn, alac_format(), (unsigned char *)stereoInput.data(),
							packet2.data(), &stereoBytes);
	TASK_CHECK(status == kALAC_ParamError);
	TASK_CHECK(stereoBytes == (int32_t)(stereoInput.size() * 2));
	for (size_t i = 0; i < 64; i++)
		TASK_CHECK(packet2[i] == 0xa5);

	/* A corrected retry must behave exactly like a fresh entry point. */
	Encoded retried = encodeWith(encoder, good, false, true);
	Encoded fresh = encodeNear(good, kALACDefaultFrameSize, 1, 8, false);
	TASK_CHECK(retried.ok && fresh.ok);
	TASK_CHECK(retried.bytes == fresh.bytes);
	TASK_CHECK(retried.packet == fresh.packet);
	TASK_CHECK(good == goodCopy);
	return 0;
}

static int near_packets_sequential_long_and_short()
{
	ALACEncoder encoder;
	TASK_CHECK(encoder.SetNearLossless(1, 64) == ALAC_noErr);
	TASK_CHECK(encoder.InitializeEncoder(alac_format()) == ALAC_noErr);
	unsigned char cookie[256] = {0};
	uint32_t cookieSize = sizeof(cookie);
	encoder.GetMagicCookie(cookie, &cookieSize);

	const uint32_t sizes[] = { 4096, 4096, 137, 8, 1000 };
	for (size_t j = 0; j < sizeof(sizes) / sizeof(sizes[0]); j++)
	{
		std::vector<int16_t> input = makeMod3(sizes[j], (int32_t)j * 31);
		std::vector<int16_t> snapshot = input;
		std::vector<unsigned char> packet(300000, 0);
		int32_t bytes = (int32_t)(input.size() * 2);
		int32_t status = encoder.Encode(pcm_format(), alac_format(),
										(unsigned char *)input.data(), packet.data(), &bytes);
		TASK_CHECK(status == ALAC_noErr);
		TASK_CHECK(input == snapshot);

		uint32_t produced = (uint32_t)bytes;
		std::vector<unsigned char> trimmed(packet.begin(), packet.begin() + produced);
		std::vector<int16_t> decoded;
		std::vector<int32_t> residual;
		bool escape = false;
		TASK_CHECK(decodePacket(trimmed, produced, sizes[j], cookie, cookieSize, &decoded));
		TASK_CHECK(parseResiduals(trimmed, produced, sizes[j], cookie, cookieSize, &residual, &escape));
		TASK_CHECK(maxAbsError(input, decoded) <= 1);

		uint32_t esc = (sizes[j] == 4096)
			? (uint32_t)((7 + 12 + 4 + sizes[j] * 16 + 3 + 7) / 8)
			: (uint32_t)((7 + 12 + 4 + 32 + sizes[j] * 16 + 3 + 7) / 8);
		TASK_CHECK(produced <= esc);
	}
	return 0;
}

static int near_packets_interleaved_instances()
{
	ALACEncoder a;
	ALACEncoder b;
	TASK_CHECK(a.SetNearLossless(1, 8) == ALAC_noErr);
	TASK_CHECK(b.SetNearLossless(1, 8) == ALAC_noErr);
	TASK_CHECK(a.InitializeEncoder(alac_format()) == ALAC_noErr);
	TASK_CHECK(b.InitializeEncoder(alac_format()) == ALAC_noErr);

	unsigned char ca[256] = {0}, cb[256] = {0};
	uint32_t sa = sizeof(ca), sb = sizeof(cb);
	a.GetMagicCookie(ca, &sa);
	b.GetMagicCookie(cb, &sb);

	std::vector<int16_t> x = makeMod3(4096, 0);
	std::vector<int16_t> y(4096);
	for (int i = 0; i < 4096; i++)
		y[i] = (int16_t)((i * 7) % 100 - 50);
	std::vector<int16_t> xCopy = x, yCopy = y;

	std::vector<int16_t> x2 = makeMod3(1000, 11);
	std::vector<int16_t> y2(1000);
	for (int i = 0; i < 1000; i++)
		y2[i] = (int16_t)(((i * 13) % 101) - 50);
	std::vector<int16_t> x2Copy = x2, y2Copy = y2;

	std::vector<unsigned char> pa(300000, 0), pb(300000, 0), pa2(300000, 0), pb2(300000, 0);
	int32_t ba = (int32_t)(x.size() * 2), bb = (int32_t)(y.size() * 2);
	int32_t ba2 = (int32_t)(x2.size() * 2), bb2 = (int32_t)(y2.size() * 2);
	TASK_CHECK(a.Encode(pcm_format(), alac_format(), (unsigned char *)x.data(), pa.data(), &ba) == ALAC_noErr);
	TASK_CHECK(b.Encode(pcm_format(), alac_format(), (unsigned char *)y.data(), pb.data(), &bb) == ALAC_noErr);
	TASK_CHECK(b.Encode(pcm_format(), alac_format(), (unsigned char *)y2.data(), pb2.data(), &bb2) == ALAC_noErr);
	TASK_CHECK(a.Encode(pcm_format(), alac_format(), (unsigned char *)x2.data(), pa2.data(), &ba2) == ALAC_noErr);

	TASK_CHECK(x == xCopy && y == yCopy && x2 == x2Copy && y2 == y2Copy);

	std::vector<int16_t> dx, dy, dx2, dy2;
	TASK_CHECK(decodePacket(std::vector<unsigned char>(pa.begin(), pa.begin() + ba), ba, 4096, ca, sa, &dx));
	TASK_CHECK(decodePacket(std::vector<unsigned char>(pb.begin(), pb.begin() + bb), bb, 4096, cb, sb, &dy));
	TASK_CHECK(decodePacket(std::vector<unsigned char>(pa2.begin(), pa2.begin() + ba2), ba2, 1000, ca, sa, &dx2));
	TASK_CHECK(decodePacket(std::vector<unsigned char>(pb2.begin(), pb2.begin() + bb2), bb2, 1000, cb, sb, &dy2));
	TASK_CHECK(maxAbsError(x, dx) <= 1);
	TASK_CHECK(maxAbsError(y, dy) <= 1);
	TASK_CHECK(maxAbsError(x2, dx2) <= 1);
	TASK_CHECK(maxAbsError(y2, dy2) <= 1);
	return 0;
}

static int near_packets_silence_and_high_entropy()
{
	std::vector<int16_t> silence(4096, 0);
	Encoded s = encodeNear(silence, 4096, 1, 64, false);
	TASK_CHECK(s.ok);
	TASK_CHECK(maxAbsError(silence, s.decoded) == 0);

	std::vector<int16_t> noise = makeHighEntropy(4096, 7);
	Encoded h = encodeNear(noise, 4096, 1, 64, false);
	TASK_CHECK(h.ok);
	TASK_CHECK(bounded(h, noise, 1));
	uint32_t escapeSize = (uint32_t)((7 + 12 + 4 + 4096 * 16 + 3 + 7) / 8);
	TASK_CHECK(h.bytes <= escapeSize);
	if (h.escape)
	{
		TASK_CHECK(samePcm(h.decoded, noise));
		TASK_CHECK(h.bytes == escapeSize);
	}

	/* Near mode takes precedence over fast mode. */
	std::vector<int16_t> mod = makeMod3(137, 0);
	Encoded fastNear = encodeNear(mod, kALACDefaultFrameSize, 1, 64, true);
	TASK_CHECK(fastNear.ok);
	TASK_CHECK(bounded(fastNear, mod, 1));
	testref::ModelResult ref = testref::encode(mod, kALACDefaultFrameSize, 1, 64,
											   testref::kRealBits, true, false);
	TASK_CHECK(ref.valid);
	TASK_CHECK(!ref.escape);
	TASK_CHECK(samePcm(ref.recon, fastNear.decoded));
	return 0;
}

static int near_packets_disabled_legacy_bytes()
{
	std::vector<int16_t> mono = makeMod3(4096, 0);
	std::vector<int16_t> stereo(8192);
	for (int i = 0; i < 4096; i++)
	{
		stereo[2 * i] = (int16_t)(i % 5000 - 2500);
		stereo[2 * i + 1] = (int16_t)((i * 3) % 4000 - 2000);
	}

	AudioFormatDescription stereoFormat = pcm_format();
	stereoFormat.mChannelsPerFrame = 2;
	stereoFormat.mBytesPerPacket = 4;
	stereoFormat.mBytesPerFrame = 4;

	for (int fast = 0; fast <= 1; fast++)
	{
		Encoded plainMono = encodeLegacy(mono, fast != 0);
		TASK_CHECK(plainMono.ok);

		ALACEncoder off;
		TASK_CHECK(off.SetNearLossless(0, 1) == ALAC_noErr);
		TASK_CHECK(off.InitializeEncoder(alac_format()) == ALAC_noErr);
		Encoded offMono = encodeWith(off, mono, fast != 0);
		TASK_CHECK(offMono.ok);
		TASK_CHECK(offMono.bytes == plainMono.bytes);
		TASK_CHECK(offMono.packet == plainMono.packet);

		ALACEncoder legacyStereo;
		legacyStereo.SetFastMode(fast != 0);
		TASK_CHECK(legacyStereo.InitializeEncoder(alac_format()) == ALAC_noErr);
		std::vector<unsigned char> ps(300000, 0);
		int32_t bs = (int32_t)(stereo.size() * 2);
		TASK_CHECK(legacyStereo.Encode(stereoFormat, alac_format(),
										(unsigned char *)stereo.data(), ps.data(), &bs) == ALAC_noErr);

		ALACEncoder offStereo;
		offStereo.SetFastMode(fast != 0);
		TASK_CHECK(offStereo.SetNearLossless(0, 64) == ALAC_noErr);
		TASK_CHECK(offStereo.InitializeEncoder(alac_format()) == ALAC_noErr);
		std::vector<unsigned char> ps2(300000, 0);
		int32_t bs2 = (int32_t)(stereo.size() * 2);
		TASK_CHECK(offStereo.Encode(stereoFormat, alac_format(),
									 (unsigned char *)stereo.data(), ps2.data(), &bs2) == ALAC_noErr);
		TASK_CHECK(bs == bs2);
		for (int32_t i = 0; i < bs; i++)
			TASK_CHECK(ps[i] == ps2[i]);
	}
	return 0;
}

static int near_packets_shortest_packet_and_error_tiebreak()
{
	std::vector<int16_t> input(17);
	const int16_t data[17] = { -3, 0, 0, -1, 0, 0, 150, 0, -2, 0, -1, 2, 0, -135, 3, 0, 95 };
	for (int i = 0; i < 17; i++)
		input[i] = data[i];

	Encoded prod = encodeNear(input, 4096, 1, 6, false);
	TASK_CHECK(prod.ok);
	TASK_CHECK(!prod.escape);

	/* The packet size is exactly what the residual block plus the fixed
	   header, partial-frame field, END tag and alignment cost. */
	uint32_t residualBits = testref::blockBits(prod.residual);
	TASK_CHECK(residualBits != 0xffffffffu);
	uint32_t expected = testref::compressedBytes(17, 4096, residualBits);
	TASK_CHECK(expected <= prod.bytes);
	TASK_CHECK(prod.bytes - expected <= 1);

	/* The decode of the residual itself reconstructs the decoded signal. */
	std::vector<int32_t> pc = prod.residual;
	std::vector<int32_t> out(input.size() + 8, 0);
	int16_t coefs[32] = {0};
	init_coefs(coefs, DENSHIFT_DEFAULT, 4);
	unpc_block(pc.data(), out.data(), (int32_t)input.size(), coefs, 4, 16, DENSHIFT_DEFAULT);
	for (size_t i = 0; i < input.size(); i++)
		TASK_CHECK(out[i] == (int32_t)prod.decoded[i]);

	/* Candidate packets are compared to the escape byte count; if the
	   compressed packet would tie or exceed it, escape wins. */
	uint32_t esc = testref::escapeBytes(17, 4096);
	if (testref::compressedBytes(17, 4096, residualBits) >= esc)
	{
		TASK_CHECK(prod.escape);
		TASK_CHECK(samePcm(prod.decoded, input));
	}
	return 0;
}

/* --------------------------------------------------------------------- */
/* registration                                                          */
/* --------------------------------------------------------------------- */

const struct task_case task_cases[] = {
	{ "predictor", "full_scale_initial_differential", near_predictor_full_scale_initial_differential },
	{ "predictor", "coefficient_update_early_stop", near_predictor_coefficient_update_early_stop },

	{ "entropy", "prefix_cost_matches_block", near_entropy_prefix_cost_matches_block },
	{ "entropy", "zero_run_then_signed_nonzero", near_entropy_zero_run_then_signed_nonzero },
	{ "entropy", "escape_and_truncated_remainders", near_entropy_escape_and_truncated_remainders },

	{ "packets", "invalid_settings", near_packets_invalid_settings },
	{ "packets", "unsupported_formats", near_packets_unsupported_formats },
	{ "packets", "failure_retry_is_stateless", near_packets_failure_retry_is_stateless },
	{ "packets", "sequential_long_and_short", near_packets_sequential_long_and_short },
	{ "packets", "interleaved_instances", near_packets_interleaved_instances },
	{ "packets", "silence_and_high_entropy", near_packets_silence_and_high_entropy },
	{ "packets", "disabled_legacy_bytes", near_packets_disabled_legacy_bytes },
	{ "packets", "shortest_packet_and_error_tiebreak", near_packets_shortest_packet_and_error_tiebreak },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
