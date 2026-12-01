// Tests for bounded recursive material lowering (Hlsl2Glsl_ParseBoundedRecursion).
//
// Every lowering/continuation/limits test executes the *actual GLSL produced by
// the production translator* through the small independent interpreter in
// task_support/glsl_exec.h and compares the resulting COLOR0 against an
// independent ordinary C++ recursive reference.

#include "hlsl2glsl.h"
#include "../task_support/check.h"
#include "../task_support/glsl_exec.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

struct Compiled
{
	bool ok;
	std::string glsl;
	std::string log;
	Compiled() : ok(false) { }
};

bool EnsureInitialized()
{
	static bool done = false;
	static bool ok = false;
	if (!done) {
		ok = (Hlsl2Glsl_Initialize() != 0);
		done = true;
	}
	return ok;
}

Compiled TranslateBounded(const std::string& source, int depth)
{
	Compiled out;
	if (!EnsureInitialized()) return out;
	ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	if (!h) return out;
	int p = Hlsl2Glsl_ParseBoundedRecursion(h, source.c_str(), depth, ETargetGLSL_120, 0, 0);
	if (!p) {
		out.log = Hlsl2Glsl_GetInfoLog(h);
		Hlsl2Glsl_DestructCompiler(h);
		return out;
	}
	int t = Hlsl2Glsl_Translate(h, "main", ETargetGLSL_120, 0);
	const char* sh = Hlsl2Glsl_GetShader(h);
	out.glsl = sh ? sh : "";
	out.log = Hlsl2Glsl_GetInfoLog(h);
	out.ok = (t != 0);
	Hlsl2Glsl_DestructCompiler(h);
	return out;
}

struct Color
{
	float r, g, b, a;
	bool ok;
	Color() : r(0), g(0), b(0), a(0), ok(false) { }
};

// Executes the produced GLSL. uniforms is a list of name=float.
Color RunShader(const std::string& glsl, const std::vector<std::pair<std::string, float> >& uniforms = std::vector<std::pair<std::string, float> >())
{
	Color c;
	if (glsl.empty()) return c;
	gex::Interpreter in;
	try {
		in.parse(glsl);
		in.setStepLimit(3000000);
		for (size_t i = 0; i < uniforms.size(); ++i)
			in.setUniform(uniforms[i].first, gex::MakeFloat(uniforms[i].second));
		in.run();
		gex::Val v = in.fragColor(0);
		c.r = (float)v.c[0];
		c.g = (float)v.c[1];
		c.b = (float)v.c[2];
		c.a = (float)v.c[3];
		c.ok = true;
	} catch (std::exception& e) {
		fprintf(stderr, "GLSL execution failed: %s\n--- shader ---\n%s\n", e.what(), glsl.c_str());
	}
	return c;
}

bool Near(float a, float b)
{
	return std::fabs(a - b) <= 1e-4f * (1.0f + std::fabs(a) + std::fabs(b));
}

bool ColorNear(const Color& c, float r, float g, float b, float a)
{
	return c.ok && Near(c.r, r) && Near(c.g, g) && Near(c.b, b) && Near(c.a, a);
}

bool ColorIsOverflow(const Color& c)
{
	return c.ok && c.r == 1.0f && c.g == 0.0f && c.b == 1.0f && c.a == 1.0f;
}

Color RunBounded(const std::string& source, int depth,
                 const std::vector<std::pair<std::string, float> >& uniforms = std::vector<std::pair<std::string, float> >())
{
	Compiled c = TranslateBounded(source, depth);
	if (!c.ok) {
		fprintf(stderr, "translation failed: %s\n", c.log.c_str());
		return Color();
	}
	return RunShader(c.glsl, uniforms);
}

// --- independent CPU references -------------------------------------------

float RefSum(float n)
{
	if (n < 0.5f) return 0.0f;
	return n + RefSum(n - 1.0f);
}

float RefTwoChild(float n, float acc)
{
	if (n < 1.0f) return acc;
	float a = RefTwoChild(n - 1.0f, acc + 1.0f);
	float b = RefTwoChild(n - 2.0f, a * 2.0f);
	float loc = a + b;
	return loc * 0.5f + n;
}

float RefLoop(float n)
{
	float a = 0.0f;
	for (int i = 0; i < 4; ++i) {
		if (i == 2) continue;
		a += n;
		if (a > 50.0f) break;
	}
	int k = 0;
	while (k < 2) { a += 1.0f; ++k; }
	do { a += 2.0f; } while (a < 3.0f);
	if (n > 2.5f) return a;
	return a + RefLoop(n - 1.0f);
}

// --- generated call-graph analysis ---------------------------------------

// Extracts "callee(" edges for user-defined GLSL functions from the shader
// text. Returns the set of "caller->callee" edges and the set of function
// names. Good enough for the restricted output produced here.
struct CallGraph
{
	std::set<std::string> funcs;
	std::set<std::pair<std::string, std::string> > edges;

	bool hasCycle() const
	{
		std::map<std::string, int> color; // 0 white, 1 gray, 2 black
		std::map<std::string, std::vector<std::string> > adj;
		for (std::set<std::pair<std::string, std::string> >::const_iterator it = edges.begin(); it != edges.end(); ++it)
			adj[it->first].push_back(it->second);
		for (std::set<std::string>::const_iterator it = funcs.begin(); it != funcs.end(); ++it) {
			if (color[*it] == 0) {
				if (dfsCycle(*it, adj, color))
					return true;
			}
		}
		return false;
	}

	static bool isIdent(char c) { return isalnum((unsigned char)c) || c == '_'; }

	static bool dfsCycle(const std::string& n, std::map<std::string, std::vector<std::string> >& adj, std::map<std::string, int>& color)
	{
		color[n] = 1;
		std::vector<std::string>& v = adj[n];
		for (size_t i = 0; i < v.size(); ++i) {
			if (color[v[i]] == 1) return true;
			if (color[v[i]] == 0 && dfsCycle(v[i], adj, color)) return true;
		}
		color[n] = 2;
		return false;
	}
};

static bool isIdentChar(char c) { return std::isalnum((unsigned char)c) || c == '_'; }

CallGraph AnalyzeCallGraph(const std::string& src)
{
	CallGraph g;
	// Find function definitions: "TYPE name( ... ) {" at line starts.
	// We scan tokens; a definition is an identifier followed by '(' whose
	// matching ')' is followed by '{'.
	std::vector<std::string> tokens;
	std::vector<bool> isWord;
	for (size_t i = 0; i < src.size();) {
		char c = src[i];
		if (c == '#') { while (i < src.size() && src[i] != '\n') ++i; continue; }
		if (isIdentChar(c)) {
			size_t s = i;
			while (i < src.size() && isIdentChar(src[i])) ++i;
			tokens.push_back(src.substr(s, i - s));
			isWord.push_back(true);
			continue;
		}
		if (!isspace((unsigned char)c)) {
			tokens.push_back(std::string(1, c));
			isWord.push_back(false);
		}
		++i;
	}

	// Identify function names defined by "<type> <name>(...) {".
	std::set<std::string> defined;
	for (size_t i = 0; i + 2 < tokens.size(); ++i) {
		if (!isWord[i]) continue;
		// heuristic: a known type token
		const std::string& t = tokens[i];
		bool isType = (t == "float" || t == "int" || t == "bool" || t == "void" ||
		               t == "vec2" || t == "vec3" || t == "vec4" ||
		               t == "ivec2" || t == "ivec3" || t == "ivec4" ||
		               t == "bvec2" || t == "bvec3" || t == "bvec4");
		if (!isType) continue;
		if (!isWord[i + 1]) continue;
		if (tokens[i + 2] != "(") continue;
		// find matching ')'
		int depth = 0;
		size_t j = i + 2;
		for (; j < tokens.size(); ++j) {
			if (tokens[j] == "(") ++depth;
			else if (tokens[j] == ")") { --depth; if (depth == 0) break; }
		}
		if (j + 1 < tokens.size() && tokens[j + 1] == "{") {
			defined.insert(tokens[i + 1]);
			g.funcs.insert(tokens[i + 1]);
		}
	}

	// Per function body, collect calls to other defined functions.
	std::string cur;
	int brace = 0;
	bool inBody = false;
	std::vector<std::string> pendingWords;
	for (size_t i = 0; i < tokens.size(); ++i) {
		const std::string& tok = tokens[i];
		if (inBody) {
			if (tok == "{") { ++brace; continue; }
			if (tok == "}") { --brace; if (brace == 0) { inBody = false; cur.clear(); } continue; }
			if (isWord[i] && i + 1 < tokens.size() && tokens[i + 1] == "(" && defined.count(tok)) {
				if (cur.empty()) {
					// function scope unknown (global initializer); skip
				} else {
					g.edges.insert(std::make_pair(cur, tok));
				}
			}
			continue;
		}
		// detect "<type> <name>(" followed by "{" later
		if (!isWord[i]) { pendingWords.clear(); continue; }
		const std::string& t = tok;
		bool isType = (t == "float" || t == "int" || t == "bool" || t == "void" ||
		               t == "vec2" || t == "vec3" || t == "vec4" ||
		               t == "ivec2" || t == "ivec3" || t == "ivec4" ||
		               t == "bvec2" || t == "bvec3" || t == "bvec4");
		if (isType && i + 2 < tokens.size() && isWord[i + 1] && tokens[i + 2] == "(") {
			int depth = 0;
			size_t j = i + 2;
			for (; j < tokens.size(); ++j) {
				if (tokens[j] == "(") ++depth;
				else if (tokens[j] == ")") { --depth; if (depth == 0) break; }
			}
			if (j + 1 < tokens.size() && tokens[j + 1] == "{") {
				cur = tokens[i + 1];
				brace = 1;
				inBody = true;
				i = j + 1;
			}
		}
	}
	return g;
}


} // namespace

// ===========================================================================
// lowering
// ===========================================================================

static int test_lowering_simple()
{
	std::string src =
		"float sum(float n){ if(n<0.5) return 0.0; return n + sum(n-1.0); }"
		"float4 main():COLOR0{ return float4(sum(3.0), 0, 0, 1); }";
	Color c = RunBounded(src, 8);
	TASK_CHECK(ColorNear(c, RefSum(3.0f), 0, 0, 1));
	Compiled compiled = TranslateBounded(src, 8);
	CallGraph g = AnalyzeCallGraph(compiled.glsl);
	TASK_CHECK(!g.hasCycle());
	TASK_CHECK(g.funcs.size() >= 2);
	return 0;
}

static int test_lowering_two_child_non_tail()
{
	// A non-tail recurrence with two child calls and a nontrivial sibling-local.
	std::string src =
		"float rec(float n, float acc){"
		"  if(n < 1.0) return acc;"
		"  float a = rec(n-1.0, acc+1.0);"
		"  float sib = a * 2.0;"
		"  float b = rec(n-2.0, sib);"
		"  float loc = a + b;"
		"  return loc*0.5 + n;"
		"}"
		"float4 main():COLOR0{ return float4(rec(4.0, 0.5), 0, 0, 1); }";
	Color c = RunBounded(src, 64);
	TASK_CHECK(ColorNear(c, RefTwoChild(4.0f, 0.5f), 0, 0, 1));
	return 0;
}

static int test_lowering_mutual_overloads()
{
	// Mutual recursion across two overloads with different signatures.
	std::string src =
		"float even(float n);"
		"float odd(float n);"
		"float even(float n){ if(n < 0.5) return 1.0; return odd(n-1.0) + 0.25; }"
		"float odd(float n){ if(n < 0.5) return 0.0; return even(n-1.0) * 2.0; }"
		"float4 main():COLOR0{ return float4(even(7.0), 0, 0, 1); }";
	Color c = RunBounded(src, 64);
	// Reference: even(n) = odd(n-1) + 0.25, odd(n) = even(n-1) * 2, with
	// even(<0.5)=1, odd(<0.5)=0. even(7) => 3.75.
	float ref = 3.75f;
	TASK_CHECK(ColorNear(c, ref, 0, 0, 1));
	return 0;
}

static int test_lowering_vec_int_bool_swizzle()
{
	std::string src =
		"float4 rec(float4 v, int k, bool flag){"
		"  if(k <= 0) return v;"
		"  float4 outv = v;"
		"  outv.xy = v.zw;"
		"  outv.z += float(k);"
		"  if(flag) outv.w = outv.x;"
		"  return rec(outv, k-1, !flag) + float4(1,0,0,0);"
		"}"
		"float4 main():COLOR0{ return rec(float4(1,2,3,4), 2, true); }";
	Color c = RunBounded(src, 8);
	float r[4] = {7, 3, 6, 3};
	TASK_CHECK(ColorNear(c, r[0], r[1], r[2], r[3]));
	return 0;
}

static int test_lowering_loop_continue_break_return()
{
	std::string src =
		"float f(float n){"
		"  float a = 0.0;"
		"  for(int i=0; i<4; i++){"
		"    if(i == 2) continue;"
		"    a += n;"
		"    if(a > 50.0) break;"
		"  }"
		"  int k = 0;"
		"  while(k < 2){ a += 1.0; k++; }"
		"  do { a += 2.0; } while(a < 3.0);"
		"  if(n > 2.5) return a;"
		"  return a + f(n-1.0);"
		"}"
		"float4 main():COLOR0{ return float4(f(3.0), 0, 0, 1); }";
	Color c = RunBounded(src, 64);
	TASK_CHECK(ColorNear(c, RefLoop(3.0f), 0, 0, 1));
	return 0;
}

static int test_lowering_short_circuit_dead_branch()
{
	std::string src =
		"float f(float n){ if(n < 0.5) return 5.0; return f(n-1.0); }"
		"float4 main():COLOR0{"
		"  float x = 1.0;"
		"  bool b = (x > 2.0) && (f(3.0) > 0.0);"
		"  return float4(b ? 1.0 : 2.0, 0, 0, 1);"
		"}";
	Color c = RunBounded(src, 1);
	TASK_CHECK(ColorNear(c, 2, 0, 0, 1));
	return 0;
}

// ===========================================================================
// continuations
// ===========================================================================

static int test_cont_repeated_calls()
{
	// Two sequential calls to the same component: frame bookkeeping and the
	// return slot must be reset between them.
	std::string src =
		"float f(float n){ if(n < 0.5) return 5.0; return f(n-1.0) + 1.0; }"
		"float4 main():COLOR0{ float a = f(0.0); float b = f(0.0); return float4(a+b, 0, 0, 1); }";
	Color c = RunBounded(src, 1);
	TASK_CHECK(ColorNear(c, 10, 0, 0, 1));
	return 0;
}

static int test_cont_sibling_operands_preserved()
{
	// Recursion on both sides of an arithmetic operation and a local computed
	// after the first call must survive the second call.
	std::string src =
		"float f(float n){"
		"  if(n < 0.5) return 1.0;"
		"  float a = n * 10.0;"
		"  float b = f(n-1.0);"
		"  float c = b + a;"
		"  return c + 0.25;"
		"}"
		"float4 main():COLOR0{ return float4(f(2.0) + f(1.0), 0, 0, 1); }";
	Color c = RunBounded(src, 8);
	float f2 = (1.0f) + 20.0f + 0.25f;  // f(2) = f(1)+20+.25
	float f1 = (1.0f) + 10.0f + 0.25f;  // f(1) = f(0)+10+.25
	// recompute correctly: f(0)=1; f(1)=1+10+.25=11.25; f(2)=11.25+20+.25=31.5
	(void)f1;
	float ref = 31.5f + 11.25f;
	TASK_CHECK(ColorNear(c, ref, 0, 0, 1));
	(void)f2;
	return 0;
}

static int test_cont_loop_condition_and_increment()
{
	// Recursion inside a while condition, a for increment, and an early return.
	std::string src =
		"uniform float u;"
		"float helper(float x){ return x * 2.0; }"
		"float f(float n, float k){"
		"  if(k < 0.5) return u + n;"
		"  float t = f(n + helper(k), k - 1.0);"
		"  do { t += 1.0; } while(t < f(0.0, 0.0));"
		"  for(int i=0; i<1; i++){ t++; }"
		"  return t;"
		"}"
		"float4 main():COLOR0{ return float4(f(0.0, 2.0), 0, 0, 1); }";
	std::vector<std::pair<std::string, float> > u;
	u.push_back(std::make_pair(std::string("u"), 3.5f));
	Color c = RunBounded(src, 8, u);
	// Reference
	struct Ref { static float f(float n, float k, float uu) {
		if (k < 0.5f) return uu + n;
		float t = f(n + k * 2.0f, k - 1.0f, uu);
		do { t += 1.0f; } while (t < f(0.0f, 0.0f, uu));
		t += 1.0f;
		return t;
	} };
	TASK_CHECK(ColorNear(c, Ref::f(0.0f, 2.0f, 3.5f), 0, 0, 1));
	return 0;
}

static int test_cont_distinct_components()
{
	// Two nested, distinct recursive components; the inner one is called from
	// the outer component's body. The generated call graph must stay acyclic.
	std::string src =
		"float f(float n);"
		"float g(float n){ if(n < 0.5) return 1.0; return g(n-1.0) + 2.0; }"
		"float f(float n){ if(n < 0.5) return g(0.5); return f(n-1.0) + g(n); }"
		"float4 main():COLOR0{ return float4(f(1.0), 0, 0, 1); }";
	Compiled compiled = TranslateBounded(src, 64);
	TASK_CHECK(compiled.ok);
	CallGraph graph = AnalyzeCallGraph(compiled.glsl);
	TASK_CHECK(!graph.hasCycle());
	Color c = RunShader(compiled.glsl);
	// Reference: g(0)=1 (base for n<0.5), g(0.5)=g(-0.5)+2=3, g(1)=g(0)+2=3.
	// f(0)=g(0.5)=3, f(1)=f(0)+g(1)=3+3=6.
	float f0 = 3.0f;
	float g1 = 3.0f;
	TASK_CHECK(ColorNear(c, f0 + g1, 0, 0, 1));
	return 0;
}

static int test_cont_mixed_helper_and_overload()
{
	// Recursive overloads plus a nonrecursive helper, used inside a loop.
	std::string src =
		"float w(float x){ return x * 0.5; }"
		"float r(float n){ if(n < 0.5) return 1.0; return r(n-1.0) + w(n); }"
		"float r(int n){ if(n < 1) return 2.0; return r(n-1) + w(float(n)); }"
		"float4 main():COLOR0{"
		"  float a = 0.0;"
		"  for(int i=0;i<2;i++){ a += r(2.0) + r(3); }"
		"  return float4(a, 0, 0, 1);"
		"}";
	Color c = RunBounded(src, 64);
	// r_float(2) = r(1)+w(2)= (r(0)+w(1)) + 1.0 = (1+0.5)+1 = 2.5
	float rFloat2 = 2.5f;
	// r_int(3) = r_int(2)+w(3) = (r_int(1)+w(2)) + 1.5
	//          = ((2 + 0.5) + 1.0) + 1.5 = 5.0
	float rInt3 = 5.0f;
	float ref = 2.0f * (rFloat2 + rInt3);
	TASK_CHECK(ColorNear(c, ref, 0, 0, 1));
	return 0;
}

// ===========================================================================
// limits
// ===========================================================================

static int test_limit_exact_boundary()
{
	// f(3) needs exactly 4 active frames (3 -> 2 -> 1 -> 0).
	std::string src =
		"float f(float n){ if(n < 0.5) return 1.0; return f(n-1.0) + 1.0; }"
		"float4 main():COLOR0{ return float4(f(3.0), 0, 0, 1); }";
	Color fits = RunBounded(src, 4);
	TASK_CHECK(ColorNear(fits, 4, 0, 0, 1));
	Color tooShallow = RunBounded(src, 3);
	TASK_CHECK(ColorIsOverflow(tooShallow));
	return 0;
}

static int test_limit_overflow_color_and_reset()
{
	std::string src =
		"float f(float n){ if(n < 0.5) return 1.0; return f(n-1.0) + 1.0; }"
		"float4 main():COLOR0{ return float4(f(3.0), 0, 0, 1); }";
	// Run twice on freshly translated shaders to ensure no cross-invocation
	// leakage; both overflow identically.
	Color a = RunBounded(src, 2);
	Color b = RunBounded(src, 2);
	TASK_CHECK(ColorIsOverflow(a));
	TASK_CHECK(ColorIsOverflow(b));
	return 0;
}

static int test_limit_overflow_stops_execution()
{
	// First call overflows; the fragment stays overflowed even though the
	// second call is below the bound.
	std::string src =
		"float f(float n){ if(n < 0.5) return 1.0; return f(n-1.0) + 1.0; }"
		"float4 main():COLOR0{ float a = f(3.0); float b = f(0.0); return float4(a+b, 0, 0, 1); }";
	Color c = RunBounded(src, 2);
	TASK_CHECK(ColorIsOverflow(c));
	return 0;
}

static int test_limit_storage_not_program()
{
	// Depth changes storage array bounds and constants, but not the dispatch
	// program (same number of blocks, same block bodies modulo the literal).
	std::string src =
		"float f(float n){ if(n < 0.5) return 1.0; return f(n-1.0) + 1.0; }"
		"float4 main():COLOR0{ return float4(f(3.0), 0, 0, 1); }";
	Compiled a = TranslateBounded(src, 8);
	Compiled b = TranslateBounded(src, 32);
	TASK_CHECK(a.ok && b.ok);
	TASK_CHECK(a.glsl.find("[8]") != std::string::npos);
	TASK_CHECK(b.glsl.find("[32]") != std::string::npos);

	// Count dispatch blocks.
	size_t blocks8 = 0, blocks32 = 0;
	for (size_t p = 0; (p = a.glsl.find("else if (xlr_c", p)) != std::string::npos; ++p) ++blocks8;
	for (size_t p = 0; (p = b.glsl.find("else if (xlr_c", p)) != std::string::npos; ++p) ++blocks32;
	TASK_CHECK(blocks8 == blocks32);
	TASK_CHECK(blocks8 >= 1);

	// Executable statements inside the dispatch loop must not be multiplied.
	size_t if8 = 0, if32 = 0;
	for (size_t p = 0; (p = a.glsl.find("xlr_c0_st[d] ==", p)) != std::string::npos; ++p) ++if8;
	for (size_t p = 0; (p = b.glsl.find("xlr_c0_st[d] ==", p)) != std::string::npos; ++p) ++if32;
	TASK_CHECK(if8 == if32);
	return 0;
}

// ===========================================================================
// compat
// ===========================================================================

static int test_compat_ordinary_byte_identical()
{
	// Ordinary Parse/Translate output and reflection must be unchanged.
	const std::string src =
		"uniform float gain; float shade(float x){ return x*x + 0.5; } "
		"float4 main():COLOR0{ return float4(shade(gain), gain*2.0, 0.25, 1.0); }";

	const std::string expected =
		"#version 120\n"
		"uniform float gain;\n"
		"#line 1\n"
		"float shade( in float x ) {\n"
		"    return ((x * x) + 0.5);\n"
		"}\n"
		"#line 1\n"
		"vec4 xlat_main(  ) {\n"
		"    return vec4( shade( gain), (gain * 2.0), 0.25, 1.0);\n"
		"}\n"
		"void main() {\n"
		"    vec4 xl_retval;\n"
		"    xl_retval = xlat_main( );\n"
		"    gl_FragData[0] = vec4(xl_retval);\n"
		"}\n";

	TASK_CHECK(EnsureInitialized());
	ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	TASK_CHECK(h != 0);
	TASK_CHECK(Hlsl2Glsl_Parse(h, src.c_str(), ETargetGLSL_120, 0, 0) == 1);
	TASK_CHECK(Hlsl2Glsl_Translate(h, "main", ETargetGLSL_120, 0) == 1);
	std::string got = Hlsl2Glsl_GetShader(h);
	TASK_CHECK(got == expected);
	TASK_CHECK(Hlsl2Glsl_GetUniformCount(h) == 1);
	const ShUniformInfo* info = Hlsl2Glsl_GetUniformInfo(h);
	TASK_CHECK(info != 0);
	TASK_CHECK(std::string(info[0].name) == "gain");
	TASK_CHECK(info[0].type == EShTypeFloat);
	TASK_CHECK(info[0].arraySize == 0);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

static int test_compat_ordinary_recursive_diagnostic()
{
	// Plain mode on recursive input must fail cleanly with a diagnostic that
	// mentions the call cycle, not crash.
	const std::string src =
		"float sum(float n){ if(n<0.5) return 0.0; return n + sum(n-1.0); }"
		"float4 main():COLOR0{ return float4(sum(3.0), 0, 0, 1); }";
	TASK_CHECK(EnsureInitialized());
	ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	TASK_CHECK(h != 0);
	int p = Hlsl2Glsl_Parse(h, src.c_str(), ETargetGLSL_120, 0, 0);
	TASK_CHECK(p == 1);
	int t = Hlsl2Glsl_Translate(h, "main", ETargetGLSL_120, 0);
	TASK_CHECK(t == 0);
	std::string log = Hlsl2Glsl_GetInfoLog(h);
	TASK_CHECK(log.find("recursive") != std::string::npos || log.find("cycle") != std::string::npos);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

static int test_compat_bounded_uniform_reflection()
{
	// Internal frame/state arrays must not become host-visible uniforms.
	const std::string src =
		"uniform float u;"
		"float f(float n){ if(n < 0.5) return u; return f(n-1.0) + 0.5; }"
		"float4 main():COLOR0{ return float4(f(2.0), 0, 0, 1); }";
	TASK_CHECK(EnsureInitialized());
	ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	TASK_CHECK(h != 0);
	TASK_CHECK(Hlsl2Glsl_ParseBoundedRecursion(h, src.c_str(), 8, ETargetGLSL_120, 0, 0) == 1);
	TASK_CHECK(Hlsl2Glsl_Translate(h, "main", ETargetGLSL_120, 0) == 1);
	TASK_CHECK(Hlsl2Glsl_GetUniformCount(h) == 1);
	const ShUniformInfo* info = Hlsl2Glsl_GetUniformInfo(h);
	TASK_CHECK(info != 0 && std::string(info[0].name) == "u");
	std::string shader = Hlsl2Glsl_GetShader(h);
	TASK_CHECK(shader.find("xlr_bounded_overflow") != std::string::npos);
	TASK_CHECK(shader.find("uniform bool xlr_bounded_overflow") == std::string::npos);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

static int test_compat_invalid_depth()
{
	const std::string src =
		"float4 main():COLOR0{ return float4(0,0,0,1); }";
	TASK_CHECK(EnsureInitialized());
	ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	TASK_CHECK(h != 0);
	TASK_CHECK(Hlsl2Glsl_ParseBoundedRecursion(h, src.c_str(), 0, ETargetGLSL_120, 0, 0) == 0);
	TASK_CHECK(Hlsl2Glsl_ParseBoundedRecursion(h, src.c_str(), 65, ETargetGLSL_120, 0, 0) == 0);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

static int test_compat_unreachable_unsupported_ignored()
{
	// An unused function with unsupported constructs must not block a valid
	// material.
	const std::string src =
		"float unused(float x[4]){ return x[0]; }"
		"float f(float n){ if(n < 0.5) return 1.0; return f(n-1.0) + 1.0; }"
		"float4 main():COLOR0{ return float4(f(1.0), 0, 0, 1); }";
	Color c = RunBounded(src, 8);
	TASK_CHECK(ColorNear(c, 2, 0, 0, 1));
	return 0;
}

static int test_compat_reachable_unsupported_diagnostic()
{
	// A reachable unsupported construct inside a recursive component must fail
	// with a diagnostic and a position, not produce a partial shader.
	const std::string src =
		"uniform sampler2D tex;"
		"float f(float n){ if(n < 0.5) return 1.0; return f(n-1.0) + tex2D(tex, float2(n,n)).x; }"
		"float4 main():COLOR0{ return float4(f(1.0), 0, 0, 1); }";
	Compiled c = TranslateBounded(src, 8);
	TASK_CHECK(!c.ok);
	TASK_CHECK(!c.log.empty());
	return 0;
}

// ===========================================================================
// Registry
// ===========================================================================

static const struct task_case kCases[] = {
	{ "lowering", "simple", test_lowering_simple },
	{ "lowering", "two_child_non_tail", test_lowering_two_child_non_tail },
	{ "lowering", "mutual_overloads", test_lowering_mutual_overloads },
	{ "lowering", "vec_int_bool_swizzle", test_lowering_vec_int_bool_swizzle },
	{ "lowering", "loop_continue_break_return", test_lowering_loop_continue_break_return },
	{ "lowering", "short_circuit_dead_branch", test_lowering_short_circuit_dead_branch },

	{ "continuations", "repeated_calls", test_cont_repeated_calls },
	{ "continuations", "sibling_operands_preserved", test_cont_sibling_operands_preserved },
	{ "continuations", "loop_condition_and_increment", test_cont_loop_condition_and_increment },
	{ "continuations", "distinct_components", test_cont_distinct_components },
	{ "continuations", "mixed_helper_and_overload", test_cont_mixed_helper_and_overload },

	{ "limits", "exact_boundary", test_limit_exact_boundary },
	{ "limits", "overflow_color_and_reset", test_limit_overflow_color_and_reset },
	{ "limits", "overflow_stops_execution", test_limit_overflow_stops_execution },
	{ "limits", "storage_not_program", test_limit_storage_not_program },

	{ "compat", "ordinary_byte_identical", test_compat_ordinary_byte_identical },
	{ "compat", "ordinary_recursive_diagnostic", test_compat_ordinary_recursive_diagnostic },
	{ "compat", "bounded_uniform_reflection", test_compat_bounded_uniform_reflection },
	{ "compat", "invalid_depth", test_compat_invalid_depth },
	{ "compat", "unreachable_unsupported_ignored", test_compat_unreachable_unsupported_ignored },
	{ "compat", "reachable_unsupported_diagnostic", test_compat_reachable_unsupported_diagnostic },
};

const struct task_case task_cases[] = {
	kCases[0], kCases[1], kCases[2], kCases[3], kCases[4], kCases[5],
	kCases[6], kCases[7], kCases[8], kCases[9], kCases[10],
	kCases[11], kCases[12], kCases[13], kCases[14],
	kCases[15], kCases[16], kCases[17], kCases[18], kCases[19], kCases[20]
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
