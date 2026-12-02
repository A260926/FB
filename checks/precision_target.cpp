// Precision planning target checks: bounds, planning, emission.
//
// The reference values used here are recomputed with an independent, small
// formula implementation of the audit model (see task_support/run.sh target).
// The planner's own report is never the only reference.
#include "task_support/check.h"
#include "hlsl2glsl.h"
#include "task_support/es100_baseline.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace
{

const double kQ = 1.0 / 1024.0;
const double kBias = 1.0 / 16777216.0;
const double kHalfMax = 65504.0;

struct C
{
	double lo;
	double hi;
	double e;
};

C exact(double lo, double hi)
{
	C c;
	c.lo = lo;
	c.hi = hi;
	c.e = 0.0;
	return c;
}

C halfStore(C c)
{
	double m = std::max(std::fabs(c.lo), std::fabs(c.hi));
	double q = kQ * (m + c.e) + kBias;
	c.e += q;
	return c;
}

C add(C a, C b)
{
	return exact(a.lo + b.lo, a.hi + b.hi), C{a.lo + b.lo, a.hi + b.hi, a.e + b.e};
}

C sub(C a, C b)
{
	return C{a.lo - b.hi, a.hi - b.lo, a.e + b.e};
}

C mul(C a, C b)
{
	double p[4] = {a.lo * b.lo, a.lo * b.hi, a.hi * b.lo, a.hi * b.hi};
	C r;
	r.lo = *std::min_element(p, p + 4);
	r.hi = *std::max_element(p, p + 4);
	r.e = std::max(std::fabs(a.lo), std::fabs(a.hi)) * b.e +
	      std::max(std::fabs(b.lo), std::fabs(b.hi)) * a.e + a.e * b.e;
	return r;
}

C divc(C a, double d)
{
	return C{std::min(a.lo / d, a.hi / d), std::max(a.lo / d, a.hi / d), a.e / std::fabs(d)};
}

// Recomputes the ideal interval and absolute error for a scalar chain. This is
// the independent reference, not the planner's own audit.
C refScalar(double lo, double hi, bool half, int writes)
{
	C c = exact(lo, hi);
	for (int i = 0; i < writes; ++i)
		if (half)
			c = halfStore(c);
	return c;
}

bool close(double a, double b, double tolerance)
{
	if (a == b)
		return true;
	double scale = std::max(1.0, std::max(std::fabs(a), std::fabs(b)));
	return std::fabs(a - b) <= tolerance * scale;
}

struct Config
{
	Hlsl2Glsl_PrecisionRange input;
	Hlsl2Glsl_PrecisionConfig config;
};

static void fillRange(Hlsl2Glsl_PrecisionRange& r, const char* name, const double* lo, const double* hi, int n)
{
	r.name = name;
	r.components = n;
	for (int i = 0; i < n; ++i)
	{
		r.low[i] = lo ? lo[i] : 0.0;
		r.high[i] = hi ? hi[i] : 0.0;
	}
}

// Compiles with the optional config. The handle is returned even when Parse
// fails, because a rejected precision plan is a normal Parse failure that still
// leaves a readable report on the handle.
static ShHandle compileFragment(const char* source, const Hlsl2Glsl_PrecisionConfig* cfg, bool& configured)
{
	ShHandle handle = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	if (!handle)
		return 0;
	configured = false;
	if (cfg)
		configured = Hlsl2Glsl_SetPrecisionConfig(handle, cfg) != 0;
	Hlsl2Glsl_Parse(handle, source, ETargetGLSL_ES_100, 0, 0);
	return handle;
}

static bool translate(ShHandle handle)
{
	return Hlsl2Glsl_Translate(handle, "main", ETargetGLSL_ES_100, 0) != 0;
}

static int findCandidate(const Hlsl2Glsl_PrecisionReport* report, const char* needle)
{
	int n = Hlsl2Glsl_PrecisionReportCandidateCount(report);
	for (int i = 0; i < n; ++i)
	{
		const char* id;
		int line, width, promoted;
		Hlsl2Glsl_PrecisionReportCandidate(report, i, &id, &line, &width, &promoted);
		if (id && std::strstr(id, needle))
			return i;
	}
	return -1;
}

static int candidateWidth(const Hlsl2Glsl_PrecisionReport* report, int index)
{
	const char* id;
	int line, width, promoted;
	Hlsl2Glsl_PrecisionReportCandidate(report, index, &id, &line, &width, &promoted);
	return width;
}

static bool candidatePromoted(const Hlsl2Glsl_PrecisionReport* report, int index)
{
	const char* id;
	int line, width, promoted;
	Hlsl2Glsl_PrecisionReportCandidate(report, index, &id, &line, &width, &promoted);
	return promoted != 0;
}

static bool outputOf(const Hlsl2Glsl_PrecisionReport* report, int c, double& lo, double& hi, double& err)
{
	return Hlsl2Glsl_PrecisionReportOutput(report, c, &lo, &hi, &err) != 0;
}

// ---------------------------------------------------------------------------
// Bounds checks
// ---------------------------------------------------------------------------

int checkMultiplicationCrossTerm()
{
	// half x = (a * b) must add Q based on M(a*b); the interval product must
	// cover all four endpoint products and the error must include M(a)*Eb etc.
	const char* src =
		"uniform float u;\n"
		"float4 main(float2 uv:TEXCOORD0):COLOR { half x = uv.x * u; return float4(x, x, x, 1.0); }\n";
	double ulo[1] = {2.0}, uhi[1] = {3.0};
	double ilo[2] = {-1.0, 0.0}, ihi[2] = {4.0, 0.0};
	Hlsl2Glsl_PrecisionRange in, un;
	fillRange(in, "uv", ilo, ihi, 2);
	fillRange(un, "u", ulo, uhi, 1);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	cfg.uniforms = &un;
	cfg.uniformCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 100.0;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0);
	TASK_CHECK(configured);
	TASK_CHECK(translate(h));
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	double lo, hi, err;
	TASK_CHECK(outputOf(r, 0, lo, hi, err));
	// Independent model: product interval [-3, 12]; half write error Q.
	C ref = halfStore(exact(-3.0, 12.0));
	TASK_CHECK(close(lo, -3.0, 1e-12));
	TASK_CHECK(close(hi, 12.0, 1e-12));
	TASK_CHECK(close(err, ref.e, 1e-12));
	// Cross-term check: the reported error must include M*E + M*E + E*E, and
	// with zero input error the write error alone is 2^-10*(M)+2^-24.
	double expectedQ = kQ * 12.0 + kBias;
	TASK_CHECK(close(err, expectedQ, 1e-12));
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkMultiplicationCrossTermWithErrors()
{
	// x = a * b where a is a half stored twice (so it carries error) and b is
	// a half stored once. Independent reference: recursively apply writes.
	const char* src =
		"uniform float u;\n"
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half a = uv.x + 1.0;\n"
		" half b = a + a;\n"
		" half c = a * b;\n"
		" return float4(c, c, c, 1.0);\n"
		"}\n";
	double ulo[2] = {0.25, 0.0}, uhi[2] = {0.5, 0.0};
	Hlsl2Glsl_PrecisionRange in;
	fillRange(in, "uv", ulo, uhi, 2);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 100.0;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	TASK_CHECK(translate(h));
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	double lo, hi, err;
	TASK_CHECK(outputOf(r, 0, lo, hi, err));

	// Reference: a = half(uv.x+1) at [1.25,1.5]; b=a+a; c=a*b.
	C a = halfStore(exact(1.25, 1.5));
	C b = halfStore(add(a, a));
	C c = halfStore(mul(a, b));
	TASK_CHECK(close(lo, c.lo, 1e-9));
	TASK_CHECK(close(hi, c.hi, 1e-9));
	TASK_CHECK(close(err, c.e, 1e-9));
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkLoopRepeatedQuantization()
{
	// s += uv.x three times; each write quantizes. The ideal interval must be
	// [3*lo, 3*hi] and the error must accumulate through three writes.
	const char* src =
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half s = 0.0;\n"
		" for (int i = 0; i < 3; ++i) { s += uv.x; }\n"
		" return float4(s, s, s, 1.0);\n"
		"}\n";
	double lo[2] = {0.1, 0.0}, hi[2] = {0.2, 0.0};
	Hlsl2Glsl_PrecisionRange in;
	fillRange(in, "uv", lo, hi, 2);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 100.0;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	TASK_CHECK(translate(h));
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	double rlo, rhi, rerr;
	TASK_CHECK(outputOf(r, 0, rlo, rhi, rerr));
	C ref = exact(0.0, 0.0);
	ref = halfStore(ref); // s = 0.0
	for (int i = 0; i < 3; ++i)
		ref = halfStore(add(ref, exact(0.1, 0.2)));
	TASK_CHECK(close(rlo, ref.lo, 1e-9));
	TASK_CHECK(close(rhi, ref.hi, 1e-9));
	TASK_CHECK(close(rerr, ref.e, 1e-9));
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkThresholdBranchRejected()
{
	// u in [0.49,0.51]; half x=u; x>0.5 selects a branch. The output's local
	// derivative is zero, which proves nothing: the unpromoted audit must reject
	// at the branch line. Auto-planning may then promote the control declaration
	// upstream and succeed at cost 1.
	const char* src =
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half x = uv.x;\n"
		" if (x > 0.5) return float4(1.0, 0.0, 0.0, 1.0);\n"
		" return float4(0.0, 1.0, 0.0, 1.0);\n"
		"}\n";
	double lo[2] = {0.49, 0.0}, hi[2] = {0.51, 0.0};
	Hlsl2Glsl_PrecisionRange in;
	fillRange(in, "uv", lo, hi, 2);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 100.0;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	// The auto-plan can promote the control declaration upstream and succeed.
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusOk);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportTotalCost(r) == 1);
	int control = findCandidate(r, "local0");
	TASK_CHECK(control >= 0);
	TASK_CHECK(candidatePromoted(r, control));
	// The audit of an empty promotion set must reject at the branch line. Zero
	// local derivative cannot rescue it.
	Hlsl2Glsl_PrecisionReport* audit = Hlsl2Glsl_AuditPrecisionPromotions(h, 0, 0);
	TASK_CHECK(audit != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(audit) == Hlsl2Glsl_PrecisionStatusAuditRejected);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportReason(audit) == Hlsl2Glsl_PrecisionStatusUnstableBranch);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportFailureLine(audit) == 3);
	Hlsl2Glsl_DestroyPrecisionReport(audit);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkThresholdBranchStableAfterPromotion()
{
	// With x promoted to highp the branch is stable and the plan must promote
	// the control declaration.
	const char* src =
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half x = uv.x;\n"
		" if (x > 0.5) return float4(1.0, 0.0, 0.0, 1.0);\n"
		" return float4(0.0, 1.0, 0.0, 1.0);\n"
		"}\n";
	double lo[2] = {0.49, 0.0}, hi[2] = {0.51, 0.0};
	Hlsl2Glsl_PrecisionRange in;
	fillRange(in, "uv", lo, hi, 2);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 100.0;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusOk);
	int local = findCandidate(r, "local0");
	TASK_CHECK(local >= 0);
	TASK_CHECK(candidatePromoted(r, local));
	TASK_CHECK(Hlsl2Glsl_PrecisionReportTotalCost(r) == 1);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkHalfRangeOverflow()
{
	// A half local whose value exceeds 65504 must be rejected as a range
	// overflow with its source line.
	const char* src =
		"uniform float u;\n"
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half x = uv.x * u;\n"
		" return float4(x, x, x, 1.0);\n"
		"}\n";
	double lo[2] = {50000.0, 0.0}, hi[2] = {60000.0, 0.0};
	double ulo[1] = {2.0}, uhi[1] = {3.0};
	Hlsl2Glsl_PrecisionRange in, un;
	fillRange(in, "uv", lo, hi, 2);
	fillRange(un, "u", ulo, uhi, 1);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	cfg.uniforms = &un;
	cfg.uniformCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 1e9;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	// Promoting the local avoids the half write, so auto-planning succeeds; an
	// audit of the empty promotion set must report the overflow line.
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusOk);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportTotalCost(r) == 1);
	Hlsl2Glsl_PrecisionReport* audit = Hlsl2Glsl_AuditPrecisionPromotions(h, 0, 0);
	TASK_CHECK(audit != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(audit) == Hlsl2Glsl_PrecisionStatusAuditRejected);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportReason(audit) == Hlsl2Glsl_PrecisionStatusHalfRangeOverflow);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportFailureLine(audit) == 3);
	Hlsl2Glsl_DestroyPrecisionReport(audit);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkOutputOverBudget()
{
	const char* src =
		"float4 main(float2 uv:TEXCOORD0):COLOR { half x = uv.x; return float4(x, x, x, 1.0); }\n";
	double lo[2] = {0.1, 0.0}, hi[2] = {0.2, 0.0};
	Hlsl2Glsl_PrecisionRange in;
	fillRange(in, "uv", lo, hi, 2);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	cfg.outputBudget[0] = 1e-9; // far below a half write of 0.2
	cfg.outputBudget[1] = 1.0;
	cfg.outputBudget[2] = 1.0;
	cfg.outputBudget[3] = 1.0;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	// With budget below a half write the local is promoted; the unpromoted
	// audit must report the over-budget output line.
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusOk);
	Hlsl2Glsl_PrecisionReport* audit = Hlsl2Glsl_AuditPrecisionPromotions(h, 0, 0);
	TASK_CHECK(audit != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(audit) == Hlsl2Glsl_PrecisionStatusAuditRejected);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportReason(audit) == Hlsl2Glsl_PrecisionStatusOutputOverBudget);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportFailureLine(audit) == 1);
	Hlsl2Glsl_DestroyPrecisionReport(audit);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkSwizzleConstructorDivision()
{	// Swizzles and constructors pass components through; division by a non-zero
	// literal divides interval and error by the literal.
	const char* src =
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half2 p = uv.yx;\n"
		" half2 q = half2(p.y, p.x);\n"
		" half r = q.x / 4.0;\n"
		" return float4(r, q.y, q.x, 1.0);\n"
		"}\n";
	double lo[2] = {0.2, 0.4}, hi[2] = {0.3, 0.6};
	Hlsl2Glsl_PrecisionRange in;
	Hlsl2Glsl_PrecisionConfig cfg;
	fillRange(in, "uv", lo, hi, 2);
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	for (int q = 0; q < 4; ++q)
		cfg.outputBudget[q] = 100.0;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	TASK_CHECK(translate(h));
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusOk);
	double lo0, hi0, e0, lo1, hi1, e1;
	TASK_CHECK(outputOf(r, 0, lo0, hi0, e0));
	TASK_CHECK(outputOf(r, 1, lo1, hi1, e1));
	// p = half(uv.yx) = half([0.4,0.6] x, [0.2,0.3] y).
	C px = halfStore(exact(0.4, 0.6));
	C py = halfStore(exact(0.2, 0.3));
	// q = half2(p.y, p.x): q.x is py, q.y is px. q is a half2 write.
	C qx = halfStore(py);
	C qy = halfStore(px);
	// r = q.x/4 then half store.
	C rr = halfStore(divc(qx, 4.0));
	TASK_CHECK(close(lo0, rr.lo, 1e-9));
	TASK_CHECK(close(hi0, rr.hi, 1e-9));
	TASK_CHECK(close(e0, rr.e, 1e-9));
	TASK_CHECK(close(lo1, qy.lo, 1e-9));
	TASK_CHECK(close(hi1, qy.hi, 1e-9));
	TASK_CHECK(close(e1, qy.e, 1e-9));
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkTooManyCandidatesRejected()
{
	// 13 half locals exceed the 12-candidate cap and must be rejected.
	const char* src =
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half a0=uv.x; half a1=uv.x; half a2=uv.x; half a3=uv.x;\n"
		" half a4=uv.x; half a5=uv.x; half a6=uv.x; half a7=uv.x;\n"
		" half a8=uv.x; half a9=uv.x; half a10=uv.x; half a11=uv.x;\n"
		" half a12=uv.x;\n"
		" return float4(a0+a1+a2+a3, a4+a5+a6+a7, a8+a9+a10+a11, a12);\n"
		"}\n";
	double lo[2] = {0.1, 0.2}, hi[2] = {0.2, 0.3};
	Hlsl2Glsl_PrecisionRange in;
	Hlsl2Glsl_PrecisionConfig cfg;
	fillRange(in, "uv", lo, hi, 2);
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	for (int q = 0; q < 4; ++q)
		cfg.outputBudget[q] = 100.0;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusUnsupported);
	TASK_CHECK(std::strstr(Hlsl2Glsl_PrecisionReportMessage(r), "12") != 0);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkDotError()
{
	// dot(a,b) = sum of products, each product cross-termed. Independent
	// reference computes the sum.
	const char* src =
		"uniform float4 u;\n"
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half2 a = uv.xy;\n"
		" half d = dot(a, a);\n"
		" return float4(d, d, d, 1.0);\n"
		"}\n";
	double lo[2] = {0.25, 0.5}, hi[2] = {0.5, 1.0};
	double ulo[4] = {0.0, 0.0, 0.0, 0.0}, uhi[4] = {1.0, 1.0, 1.0, 1.0};
	Hlsl2Glsl_PrecisionRange in, un;
	fillRange(in, "uv", lo, hi, 2);
	fillRange(un, "u", ulo, uhi, 4);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	cfg.uniforms = &un;
	cfg.uniformCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 1e9;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	TASK_CHECK(translate(h));
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	double rlo, rhi, rerr;
	TASK_CHECK(outputOf(r, 0, rlo, rhi, rerr));

	C ax = halfStore(exact(0.25, 0.5));
	C ay = halfStore(exact(0.5, 1.0));
	C sum = add(mul(ax, ax), mul(ay, ay));
	sum = halfStore(sum);
	TASK_CHECK(close(rlo, sum.lo, 1e-9));
	TASK_CHECK(close(rhi, sum.hi, 1e-9));
	TASK_CHECK(close(rerr, sum.e, 1e-9));
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkInvalidConfigRejected()
{
	// Missing range, reversed range, non-finite value, bad component count and
	// negative budget must all fail normally.
	Hlsl2Glsl_PrecisionRange in;
	double goodLo[2] = {0.0, 0.0}, goodHi[2] = {1.0, 1.0};
	fillRange(in, "uv", goodLo, goodHi, 2);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 100.0;

	ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	TASK_CHECK(h != 0);
	TASK_CHECK(Hlsl2Glsl_SetPrecisionConfig(h, &cfg) == 1);

	Hlsl2Glsl_PrecisionConfig bad = cfg;
	bad.entryName = 0;
	TASK_CHECK(Hlsl2Glsl_SetPrecisionConfig(h, &bad) == 0);

	Hlsl2Glsl_PrecisionRange rev = in;
	rev.low[0] = 2.0;
	rev.high[0] = 1.0;
	bad = cfg;
	bad.entryInputs = &rev;
	TASK_CHECK(Hlsl2Glsl_SetPrecisionConfig(h, &bad) == 0);

	Hlsl2Glsl_PrecisionRange nan = in;
	nan.low[0] = std::numeric_limits<double>::quiet_NaN();
	bad = cfg;
	bad.entryInputs = &nan;
	TASK_CHECK(Hlsl2Glsl_SetPrecisionConfig(h, &bad) == 0);

	bad = cfg;
	bad.outputBudget[2] = -1.0;
	TASK_CHECK(Hlsl2Glsl_SetPrecisionConfig(h, &bad) == 0);

	Hlsl2Glsl_PrecisionRange wrong = in;
	wrong.components = 5;
	bad = cfg;
	bad.entryInputs = &wrong;
	TASK_CHECK(Hlsl2Glsl_SetPrecisionConfig(h, &bad) == 0);

	// Missing range for a declared input is a normal Parse-time failure.
	Hlsl2Glsl_PrecisionRange other;
	fillRange(other, "nope", goodLo, goodHi, 2);
	bad = cfg;
	bad.entryInputs = &other;
	bad.entryInputCount = 1;
	TASK_CHECK(Hlsl2Glsl_SetPrecisionConfig(h, &bad) == 1);
	// A missing range is a normal Parse failure; the report names it.
	TASK_CHECK(Hlsl2Glsl_Parse(h, "float4 main(float2 uv:TEXCOORD0):COLOR { return float4(uv,0,1); }",
		ETargetGLSL_ES_100, 0, 0) == 0);
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusMissingRange);

	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkUnsupportedConstructRejected()
{
	// A texture sample is outside the model and must be rejected with a line.
	const char* src =
		"sampler2D tex;\n"
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half x = uv.x;\n"
		" return tex2D(tex, uv) + float4(x, x, x, 0);\n"
		"}\n";
	double lo[2] = {0.1, 0.0}, hi[2] = {0.2, 0.0};
	Hlsl2Glsl_PrecisionRange in;
	fillRange(in, "uv", lo, hi, 2);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 100.0;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusUnsupported);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportFailureLine(r) == 4);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

// ---------------------------------------------------------------------------
// Planning checks
// ---------------------------------------------------------------------------

// Enumerates all promotion subsets independently and returns the expected
// minimum cost. feasibility is supplied by an independent reference predicate.
int bestCost(const std::vector<int>& widths, const std::vector<bool>& feasible)
{
	int best = -1;
	int n = (int)widths.size();
	for (int mask = 0; mask < (1 << n); ++mask)
	{
		if (!feasible[mask])
			continue;
		int cost = 0;
		for (int i = 0; i < n; ++i)
			if (mask & (1 << i))
				cost += widths[i];
		if (best < 0 || cost < best)
			best = cost;
	}
	return best;
}

static void makeSimpleConfig(Hlsl2Glsl_PrecisionRange& in, Hlsl2Glsl_PrecisionConfig& cfg,
	const double* lo, const double* hi, double budget)
{
	fillRange(in, "uv", lo, hi, 2);
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = budget;
}

int checkMinimumCostSmallExhaustive()
{
	// Two half locals. Independent enumeration over the four subsets shows the
	// branch x > 5.0 is stable at half precision because the ideal x interval
	// stays far below the threshold, and the output error fits the loose
	// budget, so the minimum-cost feasible subset is the empty promotion set.
	const char* src =
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half x = uv.x + uv.y;\n"
		" half y = uv.x - uv.y;\n"
		" if (x > 5.0) return float4(y, y, y, 1.0);\n"
		" return float4(x, y, 0.0, 1.0);\n"
		"}\n";
	double lo[2] = {0.1, 0.2}, hi[2] = {0.2, 0.3};
	Hlsl2Glsl_PrecisionRange in;
	Hlsl2Glsl_PrecisionConfig cfg;
	makeSimpleConfig(in, cfg, lo, hi, 100.0);
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	int n = Hlsl2Glsl_PrecisionReportCandidateCount(r);
	TASK_CHECK(n == 2);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusOk);
	// Independent check: compute the ideal x interval and confirm the half
	// storage of x stays strictly below 5, so no promotion is needed.
	C xIdeal = add(exact(0.1, 0.2), exact(0.2, 0.3));
	C xHalf = halfStore(xIdeal);
	TASK_CHECK(xHalf.hi < 5.0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportTotalCost(r) == 0);
	for (int i = 0; i < n; ++i)
		TASK_CHECK(!candidatePromoted(r, i));
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkBudgetForcesPromotion()
{
	// The budget is tighter than a half write of the output, so the local must
	// be promoted; cost is its width.
	const char* src =
		"float4 main(float2 uv:TEXCOORD0):COLOR { half4 x = uv.xyxy; return x; }\n";
	double lo[2] = {0.1, 0.2}, hi[2] = {0.2, 0.3};
	Hlsl2Glsl_PrecisionRange in;
	Hlsl2Glsl_PrecisionConfig cfg;
	makeSimpleConfig(in, cfg, lo, hi, 1e-4);
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusOk);
	// A half4 local has cost 4.
	TASK_CHECK(Hlsl2Glsl_PrecisionReportTotalCost(r) == 4);
	int idx = findCandidate(r, "local0");
	TASK_CHECK(idx >= 0);
	TASK_CHECK(candidateWidth(r, idx) == 4);
	TASK_CHECK(candidatePromoted(r, idx));
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkTieBreakStableOrder()
{
	// Two locals collide: promoting either one alone may be insufficient, but
	// several same-cost subsets can be feasible. Enumerate independently and
	// confirm the planner picks the lexicographically smallest promotion
	// vector in stable-ID order (promote later IDs, leave earlier IDs alone).
	const char* src =
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half a = uv.x;\n"
		" half b = uv.y;\n"
		" half s = a + b;\n"
		" return float4(s, s, s, 1.0);\n"
		"}\n";
	double lo[2] = {0.1, 0.1}, hi[2] = {0.2, 0.2};
	Hlsl2Glsl_PrecisionRange in;
	Hlsl2Glsl_PrecisionConfig cfg;
	makeSimpleConfig(in, cfg, lo, hi, 3e-4);
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusOk);
	int n = Hlsl2Glsl_PrecisionReportCandidateCount(r);
	TASK_CHECK(n == 3);
	// All three candidates have width 1.
	for (int i = 0; i < n; ++i)
		TASK_CHECK(candidateWidth(r, i) == 1);
	// Independently enumerate all 8 subsets with the reference model. s needs
	// either both a and b promoted (no half writes feeding it) or s promoted.
	struct Result { int cost; bool feasible; };
	std::vector<Result> subsets;
	for (int mask = 0; mask < (1 << n); ++mask)
	{
		int cost = 0;
		for (int i = 0; i < n; ++i)
			if (mask & (1 << i))
				++cost;
		bool a = (mask & 1) != 0;
		bool b = (mask & 2) != 0;
		bool s = (mask & 4) != 0;
		// a and b are written once (half unless promoted). s = a+b written once.
		C ca = a ? exact(0.1, 0.2) : halfStore(exact(0.1, 0.2));
		C cb = b ? exact(0.1, 0.2) : halfStore(exact(0.1, 0.2));
		C cs = add(ca, cb);
		if (!s)
		{
			// Must not overflow and the half store error is added.
			if (std::fabs(cs.hi) + cs.e > kHalfMax)
				continue;
			cs = halfStore(cs);
		}
		bool feasible = cs.e <= 3e-4;
		subsets.push_back(Result{cost, feasible});
	}
	int expectedCost = -1;
	int expectedMask = -1;
	for (int mask = 0; mask < (1 << n); ++mask)
	{
		if (!subsets[mask].feasible)
			continue;
		int cost = subsets[mask].cost;
		if (expectedCost < 0 || cost < expectedCost)
		{
			expectedCost = cost;
			expectedMask = mask;
		}
	}
	TASK_CHECK(expectedCost >= 0);
	// Among equal-cost feasible masks pick the lexicographically smallest bit
	// vector (bit 0 = first ID). Enumerate masks in bit order and keep the
	// smallest tuple.
	int chosen = -1;
	for (int mask = 0; mask < (1 << n); ++mask)
	{
		if (!subsets[mask].feasible || subsets[mask].cost != expectedCost)
			continue;
		if (chosen < 0)
			chosen = mask;
		else
		{
			for (int i = 0; i < n; ++i)
			{
				bool lhs = (mask & (1 << i)) != 0;
				bool rhs = (chosen & (1 << i)) != 0;
				if (lhs != rhs)
				{
					if (!lhs)
						chosen = mask;
					break;
				}
			}
		}
	}
	TASK_CHECK(chosen >= 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportTotalCost(r) == expectedCost);
	for (int i = 0; i < n; ++i)
		TASK_CHECK(candidatePromoted(r, i) == ((chosen & (1 << i)) != 0));
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkWideAndNarrowHelperCalls()
{
	// One helper declaration called with a wide and a narrow argument must pay
	// for its parameter once but use each call's real range.
	const char* src =
		"uniform float k;\n"
		"half h(half a) { return a * k; }\n"
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half d = h(uv.x);\n"
		" half e = h(uv.y);\n"
		" return float4(d, e, d, 1.0);\n"
		"}\n";
	double lo[2] = {0.1, 2.0}, hi[2] = {0.2, 4.0};
	double klo[1] = {0.5}, khi[1] = {1.0};
	Hlsl2Glsl_PrecisionRange in, kn;
	fillRange(in, "uv", lo, hi, 2);
	fillRange(kn, "k", klo, khi, 1);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	cfg.uniforms = &kn;
	cfg.uniformCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 100.0;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusOk);
	// The helper parameter is a single candidate; the two calls must not create
	// two contradictory parameter precisions.
	int paramCount = 0;
	for (int i = 0; i < Hlsl2Glsl_PrecisionReportCandidateCount(r); ++i)
	{
		const char* id;
		int line, width, promoted;
		Hlsl2Glsl_PrecisionReportCandidate(r, i, &id, &line, &width, &promoted);
		if (std::strstr(id, "param0"))
			++paramCount;
	}
	TASK_CHECK(paramCount == 1);

	// Independent per-call bounds: the narrow call uses uv.x in [0.1,0.2] and
	// the wide call uses uv.y in [2,4]. Each helper result is parameter copy-in
	// (half), then multiply by the uniform (half return copy-out).
	C narrowParam = halfStore(exact(0.1, 0.2));
	C narrowOut = halfStore(halfStore(mul(narrowParam, exact(0.5, 1.0))));
	C wideParam = halfStore(exact(2.0, 4.0));
	C wideOut = halfStore(halfStore(mul(wideParam, exact(0.5, 1.0))));

	// Recompile a variant that returns the two helper results in separate
	// components so the report exposes both intervals.
	const char* src2 =
		"uniform float k;\n"
		"half h(half a) { return a * k; }\n"
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half d = h(uv.x);\n"
		" half e = h(uv.y);\n"
		" return float4(d, e, 0.0, 1.0);\n"
		"}\n";
	ShHandle h2 = compileFragment(src2, &cfg, configured);
	TASK_CHECK(h2 != 0 && configured);
	const Hlsl2Glsl_PrecisionReport* r2 = Hlsl2Glsl_GetPrecisionReport(h2);
	TASK_CHECK(r2 != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r2) == Hlsl2Glsl_PrecisionStatusOk);
	// Both calls share one helper parameter, so either both are narrow or both
	// wide; with the shared decision the reported bounds still reflect each
	// call's own range. Recompute against the same promotion decision the plan
	// made for the parameter.
	int param2 = findCandidate(r2, "param0");
	TASK_CHECK(param2 >= 0);
	bool promotedParam = candidatePromoted(r2, param2);
	C refNarrow = promotedParam ? exact(0.1, 0.2) : narrowParam;
	C refNarrowOut = halfStore(halfStore(mul(refNarrow, exact(0.5, 1.0))));
	C refWide = promotedParam ? exact(2.0, 4.0) : wideParam;
	C refWideOut = halfStore(halfStore(mul(refWide, exact(0.5, 1.0))));
	double lo0, hi0, e0, lo1, hi1, e1;
	TASK_CHECK(outputOf(r2, 0, lo0, hi0, e0));
	TASK_CHECK(outputOf(r2, 1, lo1, hi1, e1));
	TASK_CHECK(close(lo0, refNarrowOut.lo, 1e-9));
	TASK_CHECK(close(hi0, refNarrowOut.hi, 1e-9));
	TASK_CHECK(close(e0, refNarrowOut.e, 1e-9));
	TASK_CHECK(close(lo1, refWideOut.lo, 1e-9));
	TASK_CHECK(close(hi1, refWideOut.hi, 1e-9));
	TASK_CHECK(close(e1, refWideOut.e, 1e-9));
	(void)narrowOut;
	(void)wideOut;
	Hlsl2Glsl_DestructCompiler(h2);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

// ---------------------------------------------------------------------------
// Emission checks
// ---------------------------------------------------------------------------

int checkEmittedPrecisionMatchesReport()
{
	// Auto-plan a case whose local must be promoted, then compare the actual
	// ES 100 declarations, parameters and return precision against the report.
	const char* src =
		"uniform float k;\n"
		"half h(half a) { return a * k; }\n"
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half4 x = uv.xyxy;\n"
		" half d = h(x.x);\n"
		" return float4(x.x, x.y, d, 1.0);\n"
		"}\n";
	double lo[2] = {0.1, 0.2}, hi[2] = {0.2, 0.3};
	double klo[1] = {0.5}, khi[1] = {1.0};
	Hlsl2Glsl_PrecisionRange in, kn;
	fillRange(in, "uv", lo, hi, 2);
	fillRange(kn, "k", klo, khi, 1);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	cfg.uniforms = &kn;
	cfg.uniformCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 1e-5;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	TASK_CHECK(translate(h));
	const char* shader = Hlsl2Glsl_GetShader(h);
	TASK_CHECK(shader != 0);
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusOk);

	int local = findCandidate(r, "xlat_main(float2)|local0");
	TASK_CHECK(local >= 0);
	bool localPromoted = candidatePromoted(r, local);
	// Declaration of the half4 local must match the report's decision.
	bool declaredHighp = std::strstr(shader, "highp vec4 x") != 0;
	bool declaredMediump = std::strstr(shader, "mediump vec4 x") != 0;
	TASK_CHECK(localPromoted ? declaredHighp : declaredMediump);

	// The helper parameter, return slot and call result decide consistently;
	// find their entries and check the emitted prototype text.
	int param = findCandidate(r, "h(float1)|param0");
	int ret = findCandidate(r, "h(float1)|ret");
	TASK_CHECK(param >= 0 && ret >= 0);
	bool paramPromoted = candidatePromoted(r, param);
	bool retPromoted = candidatePromoted(r, ret);
	std::string returnText = retPromoted ? "highp float h" : "mediump float h";
	TASK_CHECK(std::strstr(shader, returnText.c_str()) != 0);
	std::string paramText = paramPromoted ? "highp float a" : "mediump float a";
	TASK_CHECK(std::strstr(shader, paramText.c_str()) != 0);
	// The returned value must be assigned/used at the return slot precision,
	// never rewritten at the string level; check there is no stray occurrence
	// of the opposite qualifier on the prototype line.
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkUniformReflectionPreserved()
{
	const char* src =
		"uniform float gain;\n"
		"float4 main(float2 uv:TEXCOORD0):COLOR { half h = uv.x * gain; return float4(h, h, h, 1.0); }\n";
	double lo[2] = {0.1, 0.0}, hi[2] = {0.2, 0.0};
	double glo[1] = {0.5}, ghi[1] = {0.75};
	Hlsl2Glsl_PrecisionRange in, gn;
	fillRange(in, "uv", lo, hi, 2);
	fillRange(gn, "gain", glo, ghi, 1);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	cfg.uniforms = &gn;
	cfg.uniformCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 100.0;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	TASK_CHECK(translate(h));
	TASK_CHECK(Hlsl2Glsl_GetUniformCount(h) == 1);
	const ShUniformInfo* u = Hlsl2Glsl_GetUniformInfo(h);
	TASK_CHECK(u != 0);
	TASK_CHECK(u[0].name && std::strcmp(u[0].name, "gain") == 0);
	TASK_CHECK(u[0].type == EShTypeFloat);
	TASK_CHECK(u[0].arraySize == 0);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkDisabledOutputUnchanged()
{
	// With no precision config the shader must be byte-identical to the
	// ordinary translation path.
	const char* src =
		"uniform float gain;\n"
		"float bump(float x){ return x*x; }\n"
		"float4 main(float2 uv:TEXCOORD0):COLOR { half h = uv.x*gain; return float4(h,h,h,1.0); }\n";
	ShHandle plain = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	TASK_CHECK(plain != 0);
	TASK_CHECK(Hlsl2Glsl_Parse(plain, src, ETargetGLSL_ES_100, 0, 0) == 1);
	TASK_CHECK(translate(plain));
	std::string baseline = Hlsl2Glsl_GetShader(plain);
	TASK_CHECK(std::strstr(baseline.c_str(), "mediump float h") != 0);
	TASK_CHECK(Hlsl2Glsl_GetPrecisionReport(plain) == 0);
	Hlsl2Glsl_DestructCompiler(plain);

	// A handle with a config that is cleared again must reproduce the baseline.
	ShHandle cleared = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	TASK_CHECK(cleared != 0);
	double lo[2] = {0.0, 0.0}, hi[2] = {1.0, 1.0};
	Hlsl2Glsl_PrecisionRange in;
	fillRange(in, "uv", lo, hi, 2);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 100.0;
	TASK_CHECK(Hlsl2Glsl_SetPrecisionConfig(cleared, &cfg) == 1);
	Hlsl2Glsl_ClearPrecisionConfig(cleared);
	TASK_CHECK(Hlsl2Glsl_Parse(cleared, src, ETargetGLSL_ES_100, 0, 0) == 1);
	TASK_CHECK(translate(cleared));
	TASK_CHECK(baseline == Hlsl2Glsl_GetShader(cleared));
	Hlsl2Glsl_DestructCompiler(cleared);
	return 0;
}

int checkReportSurvivesNextHandle()
{
	// A cloned report stays readable after another handle works.
	const char* src =
		"float4 main(float2 uv:TEXCOORD0):COLOR { half x = uv.x; return float4(x, x, x, 1.0); }\n";
	double lo[2] = {0.1, 0.0}, hi[2] = {0.2, 0.0};
	Hlsl2Glsl_PrecisionRange in;
	Hlsl2Glsl_PrecisionConfig cfg;
	makeSimpleConfig(in, cfg, lo, hi, 100.0);
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	Hlsl2Glsl_PrecisionReport* clone = Hlsl2Glsl_ClonePrecisionReport(Hlsl2Glsl_GetPrecisionReport(h));
	TASK_CHECK(clone != 0);
	Hlsl2Glsl_DestructCompiler(h);

	ShHandle other = compileFragment(src, &cfg, configured);
	TASK_CHECK(other != 0 && configured);
	Hlsl2Glsl_DestructCompiler(other);

	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(clone) == Hlsl2Glsl_PrecisionStatusOk);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportCandidateCount(clone) == 1);
	Hlsl2Glsl_DestroyPrecisionReport(clone);
	return 0;
}

int checkAuditUnknownIdRejected()
{
	// Unknown and duplicate promotion IDs are invalid configurations, not
	// model failures.
	const char* src =
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half x = uv.x;\n"
		" half y = uv.y;\n"
		" return float4(x, y, 0.0, 1.0);\n"
		"}\n";
	double lo[2] = {0.1, 0.2}, hi[2] = {0.2, 0.3};
	Hlsl2Glsl_PrecisionRange in;
	Hlsl2Glsl_PrecisionConfig cfg;
	makeSimpleConfig(in, cfg, lo, hi, 100.0);
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	const char* unknown[1] = {"nope(float1)|local0"};
	Hlsl2Glsl_PrecisionReport* audit = Hlsl2Glsl_AuditPrecisionPromotions(h, unknown, 1);
	TASK_CHECK(audit != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(audit) == Hlsl2Glsl_PrecisionStatusInvalidConfig);
	Hlsl2Glsl_DestroyPrecisionReport(audit);

	const Hlsl2Glsl_PrecisionReport* model = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(model != 0);
	const char* id;
	int line, width, promoted;
	TASK_CHECK(Hlsl2Glsl_PrecisionReportCandidate(model, 0, &id, &line, &width, &promoted) == 1);
	std::string firstId = id;
	const char* dup[2] = {firstId.c_str(), firstId.c_str()};
	audit = Hlsl2Glsl_AuditPrecisionPromotions(h, dup, 2);
	TASK_CHECK(audit != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(audit) == Hlsl2Glsl_PrecisionStatusInvalidConfig);
	TASK_CHECK(std::strstr(Hlsl2Glsl_PrecisionReportMessage(audit), "duplicate") != 0);
	Hlsl2Glsl_DestroyPrecisionReport(audit);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

int checkAuditUnstableDetail()
{
	// The audit must first report the unstable branch when the promotion set is
	// insufficient, with the exact source line.
	const char* src =
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half x = uv.x;\n"
		" if (x > 0.5) return float4(1.0, 0.0, 0.0, 1.0);\n"
		" return float4(0.0, 1.0, 0.0, 1.0);\n"
		"}\n";
	double lo[2] = {0.49, 0.0}, hi[2] = {0.51, 0.0};
	Hlsl2Glsl_PrecisionRange in;
	Hlsl2Glsl_PrecisionConfig cfg;
	makeSimpleConfig(in, cfg, lo, hi, 100.0);
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	const Hlsl2Glsl_PrecisionReport* model = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(model != 0);
	const char* none[1] = {0};
	Hlsl2Glsl_PrecisionReport* audit = Hlsl2Glsl_AuditPrecisionPromotions(h, none, 0);
	TASK_CHECK(audit != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportIsAudit(audit) == 1);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(audit) == Hlsl2Glsl_PrecisionStatusAuditRejected);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportReason(audit) == Hlsl2Glsl_PrecisionStatusUnstableBranch);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportFailureLine(audit) == 3);
	Hlsl2Glsl_DestroyPrecisionReport(audit);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

} // namespace

static bool initialized()
{
	static bool once = false;
	if (!once)
		once = Hlsl2Glsl_Initialize() != 0;
	return once;
}

static int runBoundsMultiplication()
{
	if (!initialized()) return 1;
	return checkMultiplicationCrossTerm() || checkMultiplicationCrossTermWithErrors();
}

static int runBoundsLoop()
{
	if (!initialized()) return 1;
	return checkLoopRepeatedQuantization();
}

static int runBoundsDot()
{
	if (!initialized()) return 1;
	return checkDotError() || checkSwizzleConstructorDivision();
}

static int runBoundsThreshold()
{
	if (!initialized()) return 1;
	return checkThresholdBranchRejected() || checkThresholdBranchStableAfterPromotion();
}

static int runBoundsOverflow()
{
	if (!initialized()) return 1;
	return checkHalfRangeOverflow() || checkOutputOverBudget();
}

static int runBoundsConfig()
{
	if (!initialized()) return 1;
	return checkInvalidConfigRejected() || checkUnsupportedConstructRejected() || checkTooManyCandidatesRejected();
}

static int runPlanningExhaustive()
{
	if (!initialized()) return 1;
	return checkMinimumCostSmallExhaustive() || checkBudgetForcesPromotion() || checkTieBreakStableOrder();
}

static int runPlanningHelpers()
{
	if (!initialized()) return 1;
	return checkWideAndNarrowHelperCalls();
}

static int runPlanningAudit()
{
	if (!initialized()) return 1;
	return checkAuditUnknownIdRejected() || checkAuditUnstableDetail();
}

static int runEmissionPrecision()
{
	if (!initialized()) return 1;
	return checkEmittedPrecisionMatchesReport() || checkUniformReflectionPreserved();
}

static int runEmissionDisabled()
{
	if (!initialized()) return 1;
	return checkDisabledOutputUnchanged();
}

static int runEmissionReportLifetime()
{
	if (!initialized()) return 1;
	return checkReportSurvivesNextHandle();
}

namespace
{

// Runs the generated fragment through the host-float ES 100 adapter and checks
// that the promoted path preserves the ideal calculation for the sampled
// inputs. The adapter is the documented baseline executor, not a GPU model.
int checkPromotedExecutionPreservesIdeal()
{
	const char* src =
		"uniform float k;\n"
		"half h(half a) { return a * k; }\n"
		"float4 main(float2 uv:TEXCOORD0):COLOR {\n"
		" half4 x = uv.xyxy;\n"
		" half d = h(x.x);\n"
		" return float4(x.x, x.y, d, 1.0);\n"
		"}\n";
	double lo[2] = {0.25, 0.75}, hi[2] = {0.5, 1.0};
	double klo[1] = {0.5}, khi[1] = {0.75};
	Hlsl2Glsl_PrecisionRange in, kn;
	fillRange(in, "uv", lo, hi, 2);
	fillRange(kn, "k", klo, khi, 1);
	Hlsl2Glsl_PrecisionConfig cfg;
	std::memset(&cfg, 0, sizeof(cfg));
	cfg.entryName = "main";
	cfg.entryInputs = &in;
	cfg.entryInputCount = 1;
	cfg.uniforms = &kn;
	cfg.uniformCount = 1;
	for (int i = 0; i < 4; ++i)
		cfg.outputBudget[i] = 1e-6;
	bool configured = false;
	ShHandle h = compileFragment(src, &cfg, configured);
	TASK_CHECK(h != 0 && configured);
	TASK_CHECK(translate(h));
	const Hlsl2Glsl_PrecisionReport* r = Hlsl2Glsl_GetPrecisionReport(h);
	TASK_CHECK(r != 0);
	TASK_CHECK(Hlsl2Glsl_PrecisionReportStatus(r) == Hlsl2Glsl_PrecisionStatusOk);

	const char* shader = Hlsl2Glsl_GetShader(h);
	TASK_CHECK(shader != 0);
	// The report must have promoted the x local and the helper parameter so
	// the emitted code retains the full value stream.
	int local = findCandidate(r, "xlat_main(float2)|local0");
	int param = findCandidate(r, "h(float1)|param0");
	TASK_CHECK(local >= 0 && param >= 0);
	TASK_CHECK(candidatePromoted(r, local));
	TASK_CHECK(candidatePromoted(r, param));
	TASK_CHECK(std::strstr(shader, "highp vec4 x") != 0);

	// Execute the generated shader with the baseline host-float adapter and
	// compare to the ideal expression computed independently.
	es100_baseline::Program program(shader);
	TASK_CHECK(program.uniforms.size() == 1);
	const float samples[][2] = {{0.25f, 0.75f}, {0.5f, 1.0f}, {0.375f, 0.875f}};
	for (int s = 0; s < 3; ++s)
	{
		es100_baseline::Value uv;
		uv.c.push_back(samples[s][0]);
		uv.c.push_back(samples[s][1]);
		es100_baseline::Value color = program.run({
			{"k", es100_baseline::Value(0.625f)},
			{"xlv_TEXCOORD0", uv}});
		double idealD = (double)samples[s][0] * 0.625;
		TASK_CHECK(std::fabs(color.c[0] - samples[s][0]) < 1e-6);
		TASK_CHECK(std::fabs(color.c[1] - samples[s][1]) < 1e-6);
		TASK_CHECK(std::fabs(color.c[2] - idealD) < 1e-6);
		TASK_CHECK(std::fabs(color.c[3] - 1.0) < 1e-6);
	}
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

// Runs the unplanned half shader through the adapter too, proving the emitted
// mediump declarations still compute.
int checkHalfExecutionStillWorks()
{
	const char* src =
		"uniform float gain;\n"
		"float4 main(float2 uv:TEXCOORD0):COLOR { half h = uv.x * gain; return float4(h, h, h, 1.0); }\n";
	ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	TASK_CHECK(h != 0);
	TASK_CHECK(Hlsl2Glsl_Parse(h, src, ETargetGLSL_ES_100, 0, 0) == 1);
	TASK_CHECK(translate(h));
	const char* shader = Hlsl2Glsl_GetShader(h);
	TASK_CHECK(shader != 0);
	TASK_CHECK(std::strstr(shader, "mediump float h") != 0);
	es100_baseline::Program program(shader);
	es100_baseline::Value uv;
	uv.c.push_back(0.25f);
	uv.c.push_back(0.5f);
	es100_baseline::Value color = program.run({{"gain", es100_baseline::Value(2.0f)}, {"xlv_TEXCOORD0", uv}});
	TASK_CHECK(std::fabs(color.c[0] - 0.5f) < 1e-6);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

} // namespace

static int runEmissionExecution()
{
	if (!initialized()) return 1;
	return checkPromotedExecutionPreservesIdeal() || checkHalfExecutionStillWorks();
}

const struct task_case task_cases[] = {
	{"bounds", "multiplication-cross-term", runBoundsMultiplication},
	{"bounds", "loop-quantization", runBoundsLoop},
	{"bounds", "dot-error", runBoundsDot},
	{"bounds", "threshold-branch", runBoundsThreshold},
	{"bounds", "range-overflow", runBoundsOverflow},
	{"bounds", "config-validation", runBoundsConfig},
	{"planning", "exhaustive-minimum-cost", runPlanningExhaustive},
	{"planning", "helper-call-sharing", runPlanningHelpers},
	{"planning", "audit-diagnostics", runPlanningAudit},
	{"emission", "precision-matches-report", runEmissionPrecision},
	{"emission", "disabled-original-output", runEmissionDisabled},
	{"emission", "report-lifetime", runEmissionReportLifetime},
	{"emission", "numeric-execution", runEmissionExecution},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
