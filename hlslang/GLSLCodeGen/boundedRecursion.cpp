// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.

//
// Bounded-recursion lowering (implemented for Hlsl2Glsl_ParseBoundedRecursion).
//
// Recursive material helpers cannot be emitted as recursive GLSL functions: GLSL 1.20
// forbids recursion and the linker sorts the call graph topologically. This pass runs on
// the typed AST while it is still alive and converts every reachable strongly connected
// call component into an iterative, bounded frame machine.
//
// Each function of a component is compiled into a linear instruction program. The program
// counters of a component are joined into one dispatch; a fixed-size frame array stores the
// program counter, parameters and every local of each function of the component (the
// component's functions share one frame layout). A global active-frame counter, shared by
// every lowered component, enforces the maxDepth budget. The driver loop executes one state
// machine transition per iteration:
//
//   * a call checks the budget, saves the caller pc, pushes a child frame, copies arguments
//     and sets the child's starting pc
//   * a return either unwinds a completed function (popping its frame; the caller resumes at
//     the pc saved at the call site and reads a shared per-type return register) or, for the
//     outermost invocation, finishes the driver
//
// All invocation state therefore lives in the frame and evaluation resumes at exactly the
// suspended point: a call inside any expression leaves earlier operands in caller frame
// registers, so later recursive calls cannot overwrite them. Operands are evaluated left to
// right.
//
// Dispatch is an if/else-if program inside one GLSL function (GLSL 1.20 has no `switch`).
// Calls between different components invoke the callee component's generated entry wrapper;
// the component graph is the condensation of the call graph and is acyclic, and a lowered
// component otherwise only calls shared leaf helpers, so the GLSL function-call graph has no
// cycle. maxDepth only changes frame-array bounds and budget comparisons; it never
// duplicates statements or dispatch states.
//

#include "boundedRecursion.h"

#include "hlslCrossCompiler.h"
#include "glslCommon.h"
#include "glslSymbol.h"

#include "../Include/intermediate.h"
#include "../Include/Types.h"
#include "../Include/InfoSink.h"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include <cstdio>
#include <cstring>

namespace {

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------

std::string IntToStr(int v)
{
	char b[32];
	sprintf(b, "%d", v);
	return std::string(b);
}

std::string FloatToStr(float v)
{
	char b[64];
	sprintf(b, "%.7g", v);
	std::string s(b);
	if (!strchr(b, '.') && !strchr(b, 'e') && !strchr(b, 'E'))
		s += ".0";
	return s;
}

std::string SafeName(const std::string& n)
{
	return GlslSymbol::getSafeIdentifier(n);
}

// ---------------------------------------------------------------------------------------------
// Value types
// ---------------------------------------------------------------------------------------------

enum VKind
{
	VKVoid, VKFloat, VKInt, VKBool, VKVec2, VKVec3, VKVec4, VKBVec2, VKBVec3, VKBVec4, VKInvalid
};

struct VType
{
	VKind kind;
	VType() : kind(VKInvalid) {}
	explicit VType(VKind k) : kind(k) {}

	bool valid() const { return kind != VKInvalid; }
	bool isVoid() const { return kind == VKVoid; }
	bool isVector() const { return kind == VKVec2 || kind == VKVec3 || kind == VKVec4; }
	bool isBoolVector() const { return kind == VKBVec2 || kind == VKBVec3 || kind == VKBVec4; }
	bool isScalar() const { return kind == VKFloat || kind == VKInt || kind == VKBool; }

	int comps() const
	{
		switch (kind)
		{
		case VKFloat: case VKInt: case VKBool: return 1;
		case VKVec2: case VKBVec2: return 2;
		case VKVec3: case VKBVec3: return 3;
		case VKVec4: case VKBVec4: return 4;
		default: return 0;
		}
	}
	bool same(const VType& o) const { return kind == o.kind; }
};

VKind ElemKind(VKind k)
{
	switch (k)
	{
	case VKVec2: case VKVec3: case VKVec4: return VKFloat;
	case VKBVec2: case VKBVec3: case VKBVec4: return VKBool;
	default: return k;
	}
}

VType MakeVectorType(int comps, bool bvec)
{
	if (comps < 2 || comps > 4) return VType(VKInvalid);
	if (bvec) return VType(comps == 2 ? VKBVec2 : comps == 3 ? VKBVec3 : VKBVec4);
	return VType(comps == 2 ? VKVec2 : comps == 3 ? VKVec3 : VKVec4);
}

const char* VTypeName(const VType& t)
{
	switch (t.kind)
	{
	case VKVoid: return "void";
	case VKFloat: return "float";
	case VKInt: return "int";
	case VKBool: return "bool";
	case VKVec2: return "vec2";
	case VKVec3: return "vec3";
	case VKVec4: return "vec4";
	case VKBVec2: return "bvec2";
	case VKBVec3: return "bvec3";
	case VKBVec4: return "bvec4";
	default: return "invalid";
	}
}

std::string VDefault(const VType& t)
{
	switch (t.kind)
	{
	case VKFloat: return "0.0";
	case VKInt: return "0";
	case VKBool: return "false";
	case VKVec2: return "vec2(0.0, 0.0)";
	case VKVec3: return "vec3(0.0, 0.0, 0.0)";
	case VKVec4: return "vec4(0.0, 0.0, 0.0, 0.0)";
	case VKBVec2: return "bvec2(false, false)";
	case VKBVec3: return "bvec3(false, false, false)";
	case VKBVec4: return "bvec4(false, false, false, false)";
	default: return "";
	}
}

std::string RvName(const VType& t)
{
	switch (t.kind)
	{
	case VKFloat: return "xlat_br_rvf";
	case VKInt: return "xlat_br_rvi";
	case VKBool: return "xlat_br_rvb";
	case VKVec2: return "xlat_br_rvv2";
	case VKVec3: return "xlat_br_rvv3";
	case VKVec4: return "xlat_br_rvv4";
	case VKBVec2: return "xlat_br_rvbv2";
	case VKBVec3: return "xlat_br_rvbv3";
	case VKBVec4: return "xlat_br_rvbv4";
	default: return "";
	}
}

// Suffix matching TType::buildMangledName for the supported value types.
const char* TypeSuffix(const VType& t)
{
	switch (t.kind)
	{
	case VKFloat: return "f";
	case VKInt: return "i";
	case VKBool: return "b";
	case VKVec2: return "vf2";
	case VKVec3: return "vf3";
	case VKVec4: return "vf4";
	default: return "";
	}
}

// ---------------------------------------------------------------------------------------------
// Function model
// ---------------------------------------------------------------------------------------------

struct FunctionInfo
{
	int index;
	TIntermAggregate* node;
	std::string mangled;
	std::string plain;
	VType returnType;
	std::vector<TIntermSymbol*> params;
	std::vector<TIntermNode*> body;
	std::vector<int> calls;
	int sccId;
	bool recursive;
	bool reachable;

	FunctionInfo() : index(-1), node(0), returnType(VKInvalid), sccId(-1), recursive(false), reachable(false) {}
};

// ---------------------------------------------------------------------------------------------
// Instruction IR
// ---------------------------------------------------------------------------------------------

enum IKind
{
	IK_Const, IK_Move, IK_Bin, IK_Un, IK_Ctor, IK_Swizzle, IK_Index,
	IK_Store, IK_StoreComp, IK_StoreSwz, IK_Builtin, IK_CallSameComp,
	IK_ExtCall, IK_Receive, IK_Jump, IK_JumpIfFalse, IK_Return, IK_Nop
};

struct Instr
{
	IKind kind;
	int dst;
	int a;
	int b;
	std::vector<int> args;
	std::vector<int> idx;
	int target;
	TOperator toper;
	std::string name;
	VType type;
	std::vector<float> fvals;
	std::vector<int> ivals;
	std::vector<bool> bvals;
	bool dynamic;
	int indexReg;
	int indexConst;
	int callee;
	TSourceLoc line;

	Instr() : kind(IK_Nop), dst(-1), a(-1), b(-1), target(-1), toper(EOpNull), type(VKInvalid),
	          dynamic(false), indexReg(-1), indexConst(0), callee(-1) {}
};

struct RegInfo
{
	VType type;
	bool isUniform;
	std::string uniformName;
	TIntermSymbol* uniformSym;
	RegInfo() : type(VKInvalid), isUniform(false), uniformSym(0) {}
};

class Lowering;
class FunctionCompiler;

} // namespace

// ---------------------------------------------------------------------------------------------
// Per-function front end: typed AST -> instruction IR.
// ---------------------------------------------------------------------------------------------

namespace {

class FunctionCompiler
{
public:
	FunctionCompiler(Lowering& lowering, FunctionInfo& fn);

	bool compile();

	const std::vector<Instr>& getCode() const { return m_Code; }
	const std::vector<RegInfo>& getRegs() const { return m_Regs; }
	const std::vector<int>& getParamRegs() const { return m_ParamRegs; }
	const std::set<std::string>& getUsedHelpers() const { return m_UsedHelpers; }
	bool failed() const { return m_Failed; }

private:
	int NewReg(const VType& t);
	int NewUniformReg(const TIntermSymbol* sym);
	VType RegType(int r) const { return m_Regs[r].type; }
	int Emit(const Instr& in) { m_Code.push_back(in); return (int)m_Code.size() - 1; }
	void Patch(int instr, int target) { m_Code[instr].target = target; }
	void AddJump(std::vector<int>& patchList);
	void PatchJumps(const std::vector<int>& patchList);

	bool MapType(const TType& t, VType& out, const TSourceLoc& loc, const char* usage);
	bool MapNodeType(TIntermTyped* node, VType& out, const char* usage);
	void Error(const TSourceLoc& loc, const std::string& msg);

	void CompileStmt(TIntermNode* node);
	void CompileSequence(TIntermAggregate* agg);
	void CompileDeclaration(TIntermDeclaration* decl);
	void CompileSelection(TIntermSelection* sel);
	void CompileLoop(TIntermLoop* loop);
	void CompileBranch(TIntermBranch* br);
	int CoerceToBool(int valueReg);
	void Broadcast(int& valueReg, const VType& target);

	int CompileExpr(TIntermNode* node);
	int CompileConstant(TIntermConstant* c);
	int CompileUnary(TIntermUnary* u);
	int CompileBinary(TIntermBinary* b);
	int CompileSelectionExpr(TIntermSelection* sel);
	int CompileAggregate(TIntermAggregate* agg);
	int CompileUserCall(TIntermAggregate* call);
	int CompileBuiltin(TOperator op, TIntermAggregate* agg);
	int CompileConstructor(TOperator op, TIntermAggregate* agg);
	int CompileLogical(TIntermBinary* b, bool isAnd);

	struct LValue
	{
		enum LKind { LV_Var, LV_Comp, LV_Swz } kind;
		int base;
		bool dynamic;
		int indexReg;
		int indexConst;
		std::vector<int> swz;
		VType type;
		LValue() : kind(LV_Var), base(-1), dynamic(false), indexReg(-1), indexConst(0), type(VKInvalid) {}
	};
	bool CompileLValue(TIntermTyped* node, LValue& lv);
	int ReadLValue(const LValue& lv);
	void StoreLValue(const LValue& lv, int valueReg);

	int CallFunction(int calleeIndex, const std::vector<int>& args, const TSourceLoc& loc);
	int InlineFunction(int calleeIndex, const std::vector<int>& args, const TSourceLoc& loc);
	int MapSymbol(TIntermSymbol* sym);

private:
	struct InlineCtx { int retReg; VType retType; std::vector<int> returnJumps; };
	struct LoopCtx
	{
		std::vector<int> breakJumps;
		std::vector<int> continueJumps;
		bool continueKnown;
		int continueTarget;
		LoopCtx() : continueKnown(false), continueTarget(-1) {}
	};

	Lowering& m_L;
	FunctionInfo& m_Fn;

	std::vector<Instr> m_Code;
	std::vector<RegInfo> m_Regs;
	std::vector<int> m_ParamRegs;
	std::map<int, int> m_SymbolRegs;
	std::vector<InlineCtx> m_InlineStack;
	std::vector<LoopCtx> m_LoopStack;
	std::set<std::string> m_UsedHelpers;
	bool m_Failed;
};

} // namespace

// ---------------------------------------------------------------------------------------------
// Lowering driver
// ---------------------------------------------------------------------------------------------

namespace {

class Lowering
{
public:
	struct Member
	{
		int fn;
		int localId;
		int baseReg;
		int basePc;
		FunctionCompiler* compiler;
	};

	struct Component
	{
		int id;
		int scc;
		std::vector<Member> members;
		std::map<int, int> memberIndex;  // function index -> index into members
		int regCount;
		int instrCount;
	};

	Lowering(HlslCrossCompiler* compiler, TInfoSink& sink, int maxDepth)
			: m_Sink(sink), m_MaxDepth(maxDepth), m_EntryIndex(-1),
		  m_TarjanCounter(0), m_SccCounter(0), m_Failed(false), m_Changed(false),
	  m_NeedsRetHelper(false)
	{
	}

	bool run(TIntermNode*& root);

	// API used by FunctionCompiler.
	FunctionInfo* FindFunction(const std::string& mangled)
	{
		std::map<std::string, int>::iterator it = m_FunctionByName.find(mangled);
		if (it == m_FunctionByName.end()) return 0;
		return &m_Functions[it->second];
	}
	FunctionInfo& GetFunction(int idx) { return m_Functions[idx]; }
	bool IsComponent(int idx) const { return m_IsComponent[idx]; }
	bool SameComponent(int a, int b) const
	{
		return m_IsComponent[a] && m_IsComponent[b] && m_Functions[a].sccId == m_Functions[b].sccId;
	}
	int ComponentOf(int fn) const { return m_ComponentOfFunction[fn]; }
	void NoteUniform(TIntermSymbol* sym)
	{
		for (size_t i = 0; i < m_Uniforms.size(); ++i)
			if (m_Uniforms[i]->getId() == sym->getId()) return;
		m_Uniforms.push_back(sym);
	}
	std::string WrapperName(int fn) const;
	int LocalIdOf(int fn) const
	{
		std::map<int, int>::const_iterator it = m_LocalOfFunction.find(fn);
		return it == m_LocalOfFunction.end() ? -1 : it->second;
	}
	TInfoSink& Sink() { return m_Sink; }
	bool Changed() const { return m_Changed; }
	const std::vector<TIntermSymbol*>& Uniforms() const { return m_Uniforms; }
	int FunctionCount() const { return (int)m_Functions.size(); }
	bool Reachable(int fn) const { return m_Functions[fn].reachable; }

private:
	void CollectFunctions(TIntermNode* node);
	void CollectCalls(TIntermNode* node, FunctionInfo& fn);
	void ComputeSCCs();
	void Tarjan(int v);
	void ComputeReachable();
	int FindEntry();

	std::string ComponentPrefix(int compId) const { return "c" + IntToStr(compId); }
	std::string FrameType(int compId) const { return "xlat_br_fr_" + ComponentPrefix(compId); }
	std::string StackName(int compId) const { return "xlat_br_stack_" + ComponentPrefix(compId); }
	std::string SpName(int compId) const { return "xlat_br_sp_" + ComponentPrefix(compId); }
	std::string StepName(int compId) const { return "xlat_br_step_" + ComponentPrefix(compId); }
	std::string MemberName(int fn) const { return WrapperName(fn); }
	std::string MakeFn(int compId) const { return "xlat_br_make_" + ComponentPrefix(compId); }

	std::string Access(const Member& m, int localReg) const;
	std::string InstrText(const Component& comp, const Member& m, const Instr& in, int localIndex,
	                      int compId) const;
	std::string BroadcastText(const std::string& expr, const VType& from, int targetComps,
	                          bool boolVector) const;


	void BuildComponents();
	void BuildPrelude(std::string& out);
	void BuildFrameAndData(int compId, std::string& out);
	void BuildFactory(int compId, std::string& out);
	void BuildWrapper(int compId, const Member& m, std::string& out);
	void BuildPrototypes(int compId, std::string& out);
	void BuildStepFunction(int compId, std::string& out);
	void EmitCallSame(std::stringstream& ss, const Component& comp, const Member& caller,
	                  const Instr& in, int compId, int resumePc) const;
	void EmitCallExt(std::stringstream& ss, const Component& comp, const Member& caller,
	                 const Instr& in, int compId, int resumePc) const;

	void RewriteCallSites(TIntermNode* node);
	void RewriteEntry(TIntermAggregate* root);
	void WrapEntry(TIntermAggregate* root);

	void Fail(const TSourceLoc& loc, const std::string& msg);

private:
	TInfoSink& m_Sink;
	int m_MaxDepth;

	std::vector<FunctionInfo> m_Functions;
	std::map<std::string, int> m_FunctionByName;
	std::vector<bool> m_IsComponent;
	std::vector<int> m_ComponentOfFunction;
	int m_EntryIndex;

	std::vector<FunctionCompiler*> m_Compilers;
	std::vector<int> m_TarjanIndex;
	std::vector<int> m_TarjanLow;
	std::vector<bool> m_TarjanOnStack;
	std::vector<int> m_TarjanStack;
	int m_TarjanCounter;
	int m_SccCounter;

	std::vector<Component> m_Components;
	std::map<int, std::vector<int> > m_SccMembers;
	std::map<int, int> m_ComponentOfScc;
	std::map<int, int> m_LocalOfFunction;

	std::vector<TIntermSymbol*> m_Uniforms;
	bool m_Failed;
	bool m_Changed;
	bool m_NeedsRetHelper;
};

} // namespace

// ---------------------------------------------------------------------------------------------
// FunctionCompiler implementation
// ---------------------------------------------------------------------------------------------

namespace {

FunctionCompiler::FunctionCompiler(Lowering& lowering, FunctionInfo& fn)
	: m_L(lowering), m_Fn(fn), m_Failed(false)
{
}

void FunctionCompiler::Error(const TSourceLoc& loc, const std::string& msg)
{
	std::stringstream ss;
	if (loc.file) ss << loc.file;
	ss << "(" << (loc.line > 0 ? loc.line : 0) << "): ERROR: " << msg << "\n";
	m_L.Sink().info << ss.str();
	m_Failed = true;
}

int FunctionCompiler::NewReg(const VType& t)
{
	RegInfo ri;
	ri.type = t;
	m_Regs.push_back(ri);
	return (int)m_Regs.size() - 1;
}

int FunctionCompiler::NewUniformReg(const TIntermSymbol* sym)
{
	RegInfo ri;
	ri.isUniform = true;
	ri.uniformName = SafeName(sym->getSymbol().c_str());
	ri.uniformSym = const_cast<TIntermSymbol*>(sym);
	m_Regs.push_back(ri);
	m_L.NoteUniform(const_cast<TIntermSymbol*>(sym));
	return (int)m_Regs.size() - 1;
}

void FunctionCompiler::AddJump(std::vector<int>& patchList)
{
	Instr in;
	in.kind = IK_Jump;
	in.target = -1;
	patchList.push_back(Emit(in));
}

void FunctionCompiler::PatchJumps(const std::vector<int>& patchList)
{
	int here = (int)m_Code.size();
	for (size_t i = 0; i < patchList.size(); ++i) Patch(patchList[i], here);
}

bool FunctionCompiler::MapType(const TType& t, VType& out, const TSourceLoc& loc, const char* usage)
{
	if (t.isArray())
	{
		Error(loc, std::string("arrays are not supported in a recursive component (") + usage + ")");
		return false;
	}
	if (t.isMatrix())
	{
		Error(loc, std::string("matrices are not supported in a recursive component (") + usage + ")");
		return false;
	}
	switch (t.getBasicType())
	{
	case EbtFloat:
		switch (t.getRowsCount())
		{
		case 1: out = VType(VKFloat); return true;
		case 2: out = VType(VKVec2); return true;
		case 3: out = VType(VKVec3); return true;
		case 4: out = VType(VKVec4); return true;
		}
		break;
	case EbtInt:
		if (t.getRowsCount() == 1) { out = VType(VKInt); return true; }
		Error(loc, std::string("integer vectors are not supported in a recursive component (") + usage + ")");
		return false;
	case EbtBool:
		switch (t.getRowsCount())
		{
		case 1: out = VType(VKBool); return true;
		case 2: out = VType(VKBVec2); return true;
		case 3: out = VType(VKBVec3); return true;
		case 4: out = VType(VKBVec4); return true;
		}
		break;
	default:
		Error(loc, std::string("unsupported type in a recursive component (") +
		      TType::getBasicString(t.getBasicType()) + "), " + usage);
		return false;
	}
	Error(loc, "unsupported value type in a recursive component");
	return false;
}

bool FunctionCompiler::MapNodeType(TIntermTyped* node, VType& out, const char* usage)
{
	return MapType(node->getType(), out, node->getLine(), usage);
}

int FunctionCompiler::MapSymbol(TIntermSymbol* sym)
{
	std::map<int, int>::iterator it = m_SymbolRegs.find(sym->getId());
	if (it != m_SymbolRegs.end()) return it->second;

	TQualifier q = sym->getQualifier();
	if (q == EvqUniform)
	{
		VType t;
		if (!MapType(sym->getType(), t, sym->getLine(), "uniform")) return -1;
		int r = NewUniformReg(sym);
		m_Regs[r].type = t;
		m_SymbolRegs[sym->getId()] = r;
		return r;
	}
	if (q == EvqConst)
	{
		Error(sym->getLine(), std::string("const global '") + sym->getSymbol().c_str() +
		      "' is not supported in a recursive component");
		return -1;
	}
	Error(sym->getLine(), std::string("mutable or non-uniform global variable '") +
	      sym->getSymbol().c_str() + "' is not supported in a recursive component");
	return -1;
}

int FunctionCompiler::CompileConstant(TIntermConstant* c)
{
	VType t;
	if (!MapNodeType(c, t, "constant")) return -1;
	int r = NewReg(t);
	Instr in;
	in.kind = IK_Const;
	in.dst = r; in.type = t; in.line = c->getLine();
	unsigned count = c->getCount();
	int needed = t.comps();
	for (int i = 0; i < needed; ++i)
	{
		unsigned src = (count == 0) ? 0u : (unsigned)Min((int)i, (int)count - 1);
		TBasicType bt = c->getBasicType();
		if (bt == EbtBool) in.bvals.push_back(c->toBool(src));
		else if (bt == EbtInt) in.ivals.push_back(c->toInt(src));
		else in.fvals.push_back(c->toFloat(src));
	}
	Emit(in);
	return r;
}

int FunctionCompiler::CoerceToBool(int valueReg)
{
	VType t = RegType(valueReg);
	if (t.kind == VKBool && t.comps() == 1) return valueReg;
	if (t.comps() != 1)
	{
		Error(gNullSourceLoc, "vector condition is not supported in a recursive component");
		return -1;
	}
	int zero = NewReg(t);
	Instr z;
	z.kind = IK_Const;
	z.dst = zero; z.type = t;
	if (t.kind == VKInt) z.ivals.push_back(0);
	else z.fvals.push_back(0.0f);
	Emit(z);
	int r = NewReg(VType(VKBool));
	Instr cmp;
	cmp.kind = IK_Bin;
	cmp.dst = r; cmp.a = valueReg; cmp.b = zero; cmp.toper = EOpNotEqual;
	cmp.type = VType(VKBool);
	Emit(cmp);
	return r;
}

int FunctionCompiler::CompileSelectionExpr(TIntermSelection* sel)
{
	VType t;
	if (!MapNodeType(sel, t, "conditional expression")) return -1;
	int cond = CompileExpr(sel->getCondition());
	if (cond < 0) return -1;
	cond = CoerceToBool(cond);
	if (cond < 0) return -1;
	int result = NewReg(t);

	Instr jf;
	jf.kind = IK_JumpIfFalse;
	jf.a = cond; jf.target = -1; jf.line = sel->getLine();
	int jfIndex = Emit(jf);

	int trueReg = sel->getTrueBlock() ? CompileExpr(sel->getTrueBlock()) : -1;
	if (trueReg < 0 && sel->getTrueBlock()) return -1;
	if (trueReg >= 0)
	{
		Instr mv;
		mv.kind = IK_Move;
		mv.dst = result; mv.a = trueReg; mv.type = t; mv.line = sel->getLine();
		Emit(mv);
	}
	std::vector<int> endJumps;
	AddJump(endJumps);
	Patch(jfIndex, (int)m_Code.size());

	int falseReg = sel->getFalseBlock() ? CompileExpr(sel->getFalseBlock()) : -1;
	if (falseReg < 0 && sel->getFalseBlock()) return -1;
	if (falseReg >= 0)
	{
		Instr mv;
		mv.kind = IK_Move;
		mv.dst = result; mv.a = falseReg; mv.type = t; mv.line = sel->getLine();
		Emit(mv);
	}
	PatchJumps(endJumps);
	return result;
}

int FunctionCompiler::CompileLogical(TIntermBinary* b, bool isAnd)
{
	int left = CompileExpr(b->getLeft());
	if (left < 0) return -1;
	left = CoerceToBool(left);
	if (left < 0) return -1;
	int result = NewReg(VType(VKBool));

	Instr jf;
	jf.kind = IK_JumpIfFalse;
	jf.a = left; jf.target = -1; jf.line = b->getLine();
	int jfIndex = Emit(jf);

	int right = CompileExpr(b->getRight());
	if (right < 0) return -1;
	right = CoerceToBool(right);
	if (right < 0) return -1;

	Instr mv;
	mv.kind = IK_Move;
	mv.dst = result; mv.a = right; mv.type = VType(VKBool); mv.line = b->getLine();
	Emit(mv);
	std::vector<int> endJumps;
	AddJump(endJumps);

	Patch(jfIndex, (int)m_Code.size());
	Instr c;
	c.kind = IK_Const;
	c.dst = result; c.type = VType(VKBool);
	c.bvals.push_back(!isAnd);
	c.line = b->getLine();
	Emit(c);
	PatchJumps(endJumps);
	return result;
}

int FunctionCompiler::CompileUnary(TIntermUnary* u)
{
	TOperator op = u->getOp();
	if (op == EOpPostIncrement || op == EOpPostDecrement ||
	    op == EOpPreIncrement || op == EOpPreDecrement)
	{
		LValue lv;
		if (!CompileLValue(u->getOperand(), lv)) return -1;
		int old = ReadLValue(lv);
		if (old < 0) return -1;
		VType t = lv.type;
		int one = NewReg(t);
		Instr c;
		c.kind = IK_Const;
		c.dst = one; c.type = t; c.line = u->getLine();
		for (int i = 0; i < t.comps(); ++i)
		{
			if (ElemKind(t.kind) == VKInt) c.ivals.push_back(1);
			else c.fvals.push_back(1.0f);
		}
		Emit(c);
		int updated = NewReg(t);
		Instr bin;
		bin.kind = IK_Bin;
		bin.dst = updated; bin.a = old; bin.b = one;
		bin.toper = (op == EOpPostIncrement || op == EOpPreIncrement) ? EOpAdd : EOpSub;
		bin.type = t; bin.line = u->getLine();
		Emit(bin);
		StoreLValue(lv, updated);
		return (op == EOpPostIncrement || op == EOpPostDecrement) ? old : updated;
	}

	VType t;
	if (!MapNodeType(u, t, "unary expression")) return -1;
	int src = CompileExpr(u->getOperand());
	if (src < 0) return -1;

	Instr in;
	in.kind = IK_Un;
	in.dst = NewReg(t); in.a = src; in.toper = op; in.type = t; in.line = u->getLine();

	switch (op)
	{
	case EOpNegative: case EOpLogicalNot: case EOpVectorLogicalNot:
	case EOpConvIntToBool: case EOpConvFloatToBool: case EOpConvBoolToFloat:
	case EOpConvIntToFloat: case EOpConvFloatToInt: case EOpConvBoolToInt:
	case EOpRadians: case EOpDegrees: case EOpSin: case EOpCos: case EOpTan:
	case EOpAsin: case EOpAcos: case EOpAtan: case EOpExp: case EOpLog:
	case EOpExp2: case EOpLog2: case EOpSqrt: case EOpInverseSqrt:
	case EOpAbs: case EOpSign: case EOpFloor: case EOpCeil: case EOpFract:
	case EOpLength: case EOpNormalize: case EOpAny: case EOpAll:
		break;
	case EOpRound: m_UsedHelpers.insert("round"); break;
	case EOpTrunc: m_UsedHelpers.insert("trunc"); break;
	case EOpLog10: m_UsedHelpers.insert("log10"); break;
	case EOpSaturate: m_UsedHelpers.insert("saturate"); break;
	default:
		Error(u->getLine(), "unsupported unary operation in a recursive component");
		return -1;
	}
	Emit(in);
	return in.dst;
}

int FunctionCompiler::CompileBinary(TIntermBinary* b)
{
	const TSourceLoc& loc = b->getLine();
	TOperator op = b->getOp();

	if (op == EOpAssign || op == EOpAddAssign || op == EOpSubAssign || op == EOpMulAssign ||
	    op == EOpDivAssign || op == EOpModAssign || op == EOpVectorTimesScalarAssign)
	{
		LValue lv;
		if (!CompileLValue(b->getLeft(), lv)) return -1;
		int rhs = CompileExpr(b->getRight());
		if (rhs < 0) return -1;
		if (op == EOpAssign)
		{
			StoreLValue(lv, rhs);
			return rhs;
		}
		int old = ReadLValue(lv);
		if (old < 0) return -1;
		TOperator arith = EOpNull;
		switch (op)
		{
		case EOpAddAssign: arith = EOpAdd; break;
		case EOpSubAssign: arith = EOpSub; break;
		case EOpMulAssign: arith = EOpMul; break;
		case EOpDivAssign: arith = EOpDiv; break;
		case EOpModAssign: arith = EOpMod; break;
		case EOpVectorTimesScalarAssign: arith = EOpMul; break;
		default: break;
		}
		VType t;
		if (!MapNodeType(b, t, "assignment")) return -1;
		if (op == EOpModAssign && ElemKind(t.kind) == VKFloat) m_UsedHelpers.insert("mod");
		int updated = NewReg(t);
		Instr bin;
		bin.kind = IK_Bin;
		bin.dst = updated; bin.a = old; bin.b = rhs; bin.toper = arith;
		bin.type = t; bin.line = loc;
		Emit(bin);
		StoreLValue(lv, updated);
		return updated;
	}
	if (op == EOpVectorTimesMatrixAssign || op == EOpMatrixTimesScalarAssign ||
	    op == EOpMatrixTimesMatrixAssign)
	{
		Error(loc, "matrix assignment is not supported in a recursive component");
		return -1;
	}
	if (op == EOpLogicalAnd) return CompileLogical(b, true);
	if (op == EOpLogicalOr) return CompileLogical(b, false);
	if (op == EOpLogicalXor)
	{
		int la = CompileExpr(b->getLeft());
		if (la < 0) return -1;
		la = CoerceToBool(la);
		if (la < 0) return -1;
		int ra = CompileExpr(b->getRight());
		if (ra < 0) return -1;
		ra = CoerceToBool(ra);
		if (ra < 0) return -1;
		int r = NewReg(VType(VKBool));
		Instr bin;
		bin.kind = IK_Bin;
		bin.dst = r; bin.a = la; bin.b = ra; bin.toper = EOpLogicalXor;
		bin.type = VType(VKBool); bin.line = loc;
		Emit(bin);
		return r;
	}
	if (op == EOpIndexDirect || op == EOpIndexIndirect || op == EOpIndexDirectStruct)
	{
		if (op == EOpIndexDirectStruct)
		{
			Error(loc, "structures are not supported in a recursive component");
			return -1;
		}
		VType baseType;
		if (!MapNodeType(b->getLeft()->getAsTyped(), baseType, "index")) return -1;
		if (!baseType.isVector() && !baseType.isBoolVector())
		{
			Error(loc, "arrays are not supported in a recursive component");
			return -1;
		}
		int base = CompileExpr(b->getLeft());
		if (base < 0) return -1;
		VType rt = VType(ElemKind(baseType.kind));
		int r = NewReg(rt);
		Instr in;
		in.kind = IK_Index;
		in.dst = r; in.a = base; in.type = rt; in.line = loc;
		if (op == EOpIndexDirect && b->getRight()->getAsConstant())
		{
			in.dynamic = false;
			in.indexConst = b->getRight()->getAsConstant()->toInt();
			if (in.indexConst < 0 || in.indexConst >= baseType.comps())
			{
				Error(loc, "vector index out of range");
				return -1;
			}
		}
		else
		{
			int idx = CompileExpr(b->getRight());
			if (idx < 0) return -1;
			in.dynamic = true;
			in.indexReg = idx;
		}
		Emit(in);
		return r;
	}
	if (op == EOpVectorSwizzle)
	{
		VType baseType;
		if (!MapNodeType(b->getLeft()->getAsTyped(), baseType, "swizzle")) return -1;
		if (!baseType.isVector() && !baseType.isBoolVector())
		{
			Error(loc, "swizzle applied to a non-vector value");
			return -1;
		}
		TIntermAggregate* fields = b->getRight()->getAsAggregate();
		if (!fields) { Error(loc, "invalid swizzle"); return -1; }
		std::vector<int> indices;
		for (size_t i = 0; i < fields->getNodes().size(); ++i)
		{
			TIntermConstant* c = fields->getNodes()[i]->getAsConstant();
			if (!c) { Error(loc, "non-constant swizzle"); return -1; }
			int idx = c->toInt();
			if (idx < 0 || idx >= baseType.comps())
			{
				Error(loc, "swizzle index out of range");
				return -1;
			}
			indices.push_back(idx);
		}
		int base = CompileExpr(b->getLeft());
		if (base < 0) return -1;
		VType rt = indices.size() == 1 ? VType(ElemKind(baseType.kind))
		                              : MakeVectorType((int)indices.size(), baseType.isBoolVector());
		if (!rt.valid()) { Error(loc, "invalid swizzle width"); return -1; }
		int r = NewReg(rt);
		Instr in;
		in.kind = IK_Swizzle;
		in.dst = r; in.a = base; in.idx = indices; in.type = rt; in.line = loc;
		Emit(in);
		return r;
	}
	if (op == EOpComma)
	{
		if (b->getLeft()->getAsTyped()) CompileExpr(b->getLeft());
		return CompileExpr(b->getRight());
	}

	int left = CompileExpr(b->getLeft());
	if (left < 0) return -1;
	int right = CompileExpr(b->getRight());
	if (right < 0) return -1;

	VType lt = RegType(left);
	VType rt = RegType(right);
	VType t;
	switch (op)
	{
	case EOpLessThan: case EOpGreaterThan: case EOpLessThanEqual: case EOpGreaterThanEqual:
	case EOpEqual: case EOpNotEqual: case EOpVectorEqual: case EOpVectorNotEqual:
		{
			int comps = Max(lt.comps(), rt.comps());
			t = comps > 1 ? MakeVectorType(comps, true) : VType(VKBool);
		}
		break;
	case EOpAdd: case EOpSub: case EOpMul: case EOpDiv: case EOpMod:
	case EOpVectorTimesScalar: case EOpAnd: case EOpInclusiveOr: case EOpExclusiveOr:
	case EOpLeftShift: case EOpRightShift:
		if (!MapNodeType(b, t, "binary operation")) return -1;
		if (lt.comps() > 1 && rt.comps() > 1 && lt.comps() != rt.comps())
		{
			Error(loc, "mismatched vector widths in a binary operation");
			return -1;
		}
		if (op == EOpMod && ElemKind(t.kind) == VKFloat) m_UsedHelpers.insert("mod");
		break;
	default:
		Error(loc, "unsupported binary operation in a recursive component");
		return -1;
	}
	if (b->isMatrix())
	{
		Error(loc, "matrices are not supported in a recursive component");
		return -1;
	}
	int r = NewReg(t);
	Instr bin;
	bin.kind = IK_Bin;
	bin.dst = r; bin.a = left; bin.b = right; bin.toper = op;
	bin.type = t; bin.line = loc;
	Emit(bin);
	return r;
}

int FunctionCompiler::CompileBuiltin(TOperator op, TIntermAggregate* agg)
{
	const TSourceLoc& loc = agg->getLine();
	VType t;
	if (!MapNodeType(agg, t, "built-in call")) return -1;
	std::string name;
	int expected = -1;
	switch (op)
	{
	case EOpPow: name = "pow"; expected = 2; break;
	case EOpAtan2: name = "atan"; expected = 2; break;
	case EOpMin: name = "min"; expected = 2; break;
	case EOpMax: name = "max"; expected = 2; break;
	case EOpClamp: name = "clamp"; expected = 3; break;
	case EOpMix: name = "mix"; expected = 3; break;
	case EOpStep: name = "step"; expected = 2; break;
	case EOpSmoothStep: name = "smoothstep"; expected = 3; break;
	case EOpDistance: name = "distance"; expected = 2; break;
	case EOpDot: name = "dot"; expected = 2; break;
	case EOpCross: name = "cross"; expected = 2; break;
	case EOpFaceForward: name = "faceforward"; expected = 3; break;
	case EOpReflect: name = "reflect"; expected = 2; break;
	case EOpRefract: name = "refract"; expected = 3; break;
	case EOpMul: name = "*"; expected = 2; break;
	default:
		Error(loc, "unsupported built-in function in a recursive component");
		return -1;
	}
	if ((int)agg->getNodes().size() != expected)
	{
		Error(loc, "wrong number of arguments to a built-in function");
		return -1;
	}
	std::vector<int> args;
	for (size_t i = 0; i < agg->getNodes().size(); ++i)
	{
		int a = CompileExpr(agg->getNodes()[i]);
		if (a < 0) return -1;
		args.push_back(a);
	}
	if (name == "*")
	{
		int r = NewReg(t);
		Instr bin;
		bin.kind = IK_Bin;
		bin.dst = r; bin.a = args[0]; bin.b = args[1]; bin.toper = EOpMul; bin.type = t; bin.line = loc;
		Emit(bin);
		return r;
	}
	int r = NewReg(t);
	Instr in;
	in.kind = IK_Builtin;
	in.dst = r; in.name = name; in.args = args; in.type = t; in.line = loc;
	Emit(in);
	return r;
}

int FunctionCompiler::CompileConstructor(TOperator op, TIntermAggregate* agg)
{
	const TSourceLoc& loc = agg->getLine();
	VType t;
	if (!MapNodeType(agg, t, "constructor")) return -1;

	if (op == EOpConstructFloat || op == EOpConstructInt || op == EOpConstructBool)
	{
		if (agg->getNodes().size() != 1)
		{
			Error(loc, "scalar constructor expects exactly one argument");
			return -1;
		}
		int src = CompileExpr(agg->getNodes()[0]);
		if (src < 0) return -1;
		if (RegType(src).same(t)) return src;
		int r = NewReg(t);
		Instr in;
		in.kind = IK_Un;
		in.dst = r; in.a = src; in.type = t; in.line = loc;
		VType st = RegType(src);
		if (t.kind == VKFloat && st.kind == VKInt) in.toper = EOpConvIntToFloat;
		else if (t.kind == VKFloat && st.kind == VKBool) in.toper = EOpConvBoolToFloat;
		else if (t.kind == VKInt && st.kind == VKFloat) in.toper = EOpConvFloatToInt;
		else if (t.kind == VKInt && st.kind == VKBool) in.toper = EOpConvBoolToInt;
		else if (t.kind == VKBool && st.kind == VKFloat) in.toper = EOpConvFloatToBool;
		else if (t.kind == VKBool && st.kind == VKInt) in.toper = EOpConvIntToBool;
		else in.toper = EOpNull;
		Emit(in);
		return r;
	}

	int comps = t.comps();
	if (comps < 2) { Error(loc, "invalid vector constructor"); return -1; }

	struct Part { int reg; int comp; };
	std::vector<Part> parts;
	for (size_t i = 0; i < agg->getNodes().size(); ++i)
	{
		int a = CompileExpr(agg->getNodes()[i]);
		if (a < 0) return -1;
		VType at = RegType(a);
		for (int c = 0; c < at.comps(); ++c)
		{
			Part p; p.reg = a; p.comp = c;
			parts.push_back(p);
		}
	}
	if (parts.empty()) { Error(loc, "empty vector constructor"); return -1; }

	int r = NewReg(t);
	Instr in;
	in.kind = IK_Ctor;
	in.dst = r; in.type = t; in.line = loc;

	if (parts.size() == 1)
	{
		int scalarReg = parts[0].reg;
		if (RegType(scalarReg).comps() > 1)
		{
			int ex = NewReg(VType(ElemKind(RegType(scalarReg).kind)));
			Instr ix;
			ix.kind = IK_Index;
			ix.dst = ex; ix.a = scalarReg; ix.indexConst = parts[0].comp; ix.dynamic = false;
			ix.type = VType(ElemKind(RegType(scalarReg).kind)); ix.line = loc;
			Emit(ix);
			scalarReg = ex;
		}
		in.a = scalarReg;
		Emit(in);
		return r;
	}
	if ((int)parts.size() < comps)
	{
		Error(loc, "not enough components for a vector constructor");
		return -1;
	}
	for (int c = 0; c < comps; ++c)
	{
		int reg = parts[c].reg;
		if (RegType(reg).comps() > 1)
		{
			int ex = NewReg(VType(ElemKind(RegType(reg).kind)));
			Instr ix;
			ix.kind = IK_Index;
			ix.dst = ex; ix.a = reg; ix.indexConst = parts[c].comp; ix.dynamic = false;
			ix.type = VType(ElemKind(RegType(reg).kind)); ix.line = loc;
			Emit(ix);
			reg = ex;
		}
		in.args.push_back(reg);
	}
	Emit(in);
	return r;
}

int FunctionCompiler::CompileExpr(TIntermNode* node)
{
	if (!node) return -1;
	if (node->getAsDeclaration())
	{
		TIntermDeclaration* decl = node->getAsDeclaration();
		CompileDeclaration(decl);
		TIntermTyped* d = decl->getDeclaration();
		if (d && d->getAsBinaryNode() && d->getAsBinaryNode()->getOp() == EOpAssign)
			return CompileExpr(d->getAsBinaryNode()->getRight());
		return -1;
	}
	if (node->getAsConstant()) return CompileConstant(node->getAsConstant());
	if (node->getAsSymbolNode()) return MapSymbol(node->getAsSymbolNode());
	if (node->getAsBinaryNode()) return CompileBinary(node->getAsBinaryNode());
	if (node->getAsUnaryNode()) return CompileUnary(node->getAsUnaryNode());
	if (node->getAsSelectionNode()) return CompileSelectionExpr(node->getAsSelectionNode());
	if (node->getAsAggregate()) return CompileAggregate(node->getAsAggregate());
	Error(node->getLine(), "unsupported expression in a recursive component");
	return -1;
}

int FunctionCompiler::CompileAggregate(TIntermAggregate* agg)
{
	switch (agg->getOp())
	{
	case EOpSequence:
	case EOpComma:
		{
			int last = -1;
			for (size_t i = 0; i < agg->getNodes().size(); ++i)
				last = CompileExpr(agg->getNodes()[i]);
			return last;
		}
	case EOpFunctionCall: return CompileUserCall(agg);
	case EOpConstructFloat: return CompileConstructor(EOpConstructFloat, agg);
	case EOpConstructInt: return CompileConstructor(EOpConstructInt, agg);
	case EOpConstructBool: return CompileConstructor(EOpConstructBool, agg);
	case EOpConstructVec2: return CompileConstructor(EOpConstructVec2, agg);
	case EOpConstructVec3: return CompileConstructor(EOpConstructVec3, agg);
	case EOpConstructVec4: return CompileConstructor(EOpConstructVec4, agg);
	case EOpConstructBVec2: return CompileConstructor(EOpConstructBVec2, agg);
	case EOpConstructBVec3: return CompileConstructor(EOpConstructBVec3, agg);
	case EOpConstructBVec4: return CompileConstructor(EOpConstructBVec4, agg);
	case EOpConstructStruct: case EOpConstructArray:
	case EOpConstructMat2x2: case EOpConstructMat2x3: case EOpConstructMat2x4:
	case EOpConstructMat3x2: case EOpConstructMat3x3: case EOpConstructMat3x4:
	case EOpConstructMat4x2: case EOpConstructMat4x3: case EOpConstructMat4x4:
	case EOpConstructMat2x2FromMat: case EOpConstructMat3x3FromMat:
		Error(agg->getLine(), "structures, arrays and matrices are not supported in a recursive component");
		return -1;
	default:
		return CompileBuiltin(agg->getOp(), agg);
	}
}

int FunctionCompiler::CompileUserCall(TIntermAggregate* call)
{
	const TSourceLoc& loc = call->getLine();
	FunctionInfo* callee = m_L.FindFunction(call->getName().c_str());
	if (!callee)
	{
		Error(loc, std::string("unresolved function call '") + call->getPlainName().c_str() +
		      "' in a recursive component");
		return -1;
	}
	std::vector<int> args;
	for (size_t i = 0; i < call->getNodes().size(); ++i)
	{
		int a = CompileExpr(call->getNodes()[i]);
		if (a < 0) return -1;
		args.push_back(a);
	}
	return CallFunction(callee->index, args, loc);
}

int FunctionCompiler::CallFunction(int calleeIndex, const std::vector<int>& args, const TSourceLoc& loc)
{
	FunctionInfo& callee = m_L.GetFunction(calleeIndex);
	if (m_L.IsComponent(calleeIndex))
	{
		int dst = -1;
		if (!callee.returnType.isVoid()) dst = NewReg(callee.returnType);
		Instr in;
		bool same = m_L.SameComponent(m_Fn.index, calleeIndex);
		in.kind = same ? IK_CallSameComp : IK_ExtCall;
		in.callee = calleeIndex;
		in.args = args;
		in.dst = dst;
		in.type = callee.returnType;
		in.line = loc;
		Emit(in);
		if (same && dst >= 0)
		{
			// The child stores its result in the shared return register; this receive
			// instruction is where the caller resumes and reads it.
			Instr recv;
			recv.kind = IK_Receive;
			recv.dst = dst;
			recv.type = callee.returnType;
			recv.line = loc;
			Emit(recv);
		}
		return dst;
	}
	return InlineFunction(calleeIndex, args, loc);
}

int FunctionCompiler::InlineFunction(int calleeIndex, const std::vector<int>& args, const TSourceLoc& loc)
{
	FunctionInfo& callee = m_L.GetFunction(calleeIndex);
	if (callee.params.size() != args.size())
	{
		Error(loc, "wrong number of arguments in a call");
		return -1;
	}
	for (size_t i = 0; i < callee.params.size(); ++i)
	{
		VType pt;
		if (!MapType(callee.params[i]->getType(), pt, loc, "parameter")) return -1;
		int pr = NewReg(pt);
		m_SymbolRegs[callee.params[i]->getId()] = pr;
		Instr mv;
		mv.kind = IK_Move;
		mv.dst = pr; mv.a = args[i]; mv.type = pt; mv.line = loc;
		Emit(mv);
	}
	// Nonrecursive helpers were never compiled as machines, so derive their return type now.
	if (!callee.returnType.valid())
	{
		VType rt;
		if (!MapType(callee.node->getType(), rt, callee.node->getLine(), "return type"))
			return -1;
		callee.returnType = rt;
		if (callee.returnType.isVoid())
			callee.returnType = VType(VKVoid);
	}
	int retReg = -1;
	if (!callee.returnType.isVoid()) retReg = NewReg(callee.returnType);

	InlineCtx ctx;
	ctx.retReg = retReg;
	ctx.retType = callee.returnType;
	m_InlineStack.push_back(ctx);
	for (size_t i = 0; i < callee.body.size(); ++i)
		CompileStmt(callee.body[i]);
	InlineCtx done = m_InlineStack.back();
	m_InlineStack.pop_back();
	PatchJumps(done.returnJumps);
	return retReg;
}

bool FunctionCompiler::CompileLValue(TIntermTyped* node, LValue& lv)
{
	if (!node)
	{
		Error(gNullSourceLoc, "invalid assignment target");
		return false;
	}
	if (node->getAsSymbolNode())
	{
		TIntermSymbol* sym = node->getAsSymbolNode();
		if (sym->getQualifier() == EvqUniform || sym->getQualifier() == EvqConst ||
		    sym->getQualifier() == EvqGlobal || sym->getQualifier() == EvqStatic ||
		    sym->getQualifier() == EvqMutableUniform)
		{
			Error(node->getLine(), std::string("cannot write to read-only or global variable '") +
			      sym->getSymbol().c_str() + "' in a recursive component");
			return false;
		}
		int r = MapSymbol(sym);
		if (r < 0) return false;
		lv.kind = LValue::LV_Var;
		lv.base = r;
		lv.type = RegType(r);
		return true;
	}
	if (node->getAsBinaryNode())
	{
		TIntermBinary* b = node->getAsBinaryNode();
		if (b->getOp() == EOpIndexDirect || b->getOp() == EOpIndexIndirect)
		{
			TIntermSymbol* baseSym = b->getLeft()->getAsSymbolNode();
			if (!baseSym)
			{
				Error(node->getLine(), "unsupported assignment target in a recursive component");
				return false;
			}
			int base = MapSymbol(baseSym);
			if (base < 0) return false;
			VType bt = RegType(base);
			if (!bt.isVector() && !bt.isBoolVector())
			{
				Error(node->getLine(), "arrays are not supported in a recursive component");
				return false;
			}
			lv.kind = LValue::LV_Comp;
			lv.base = base;
			lv.type = VType(ElemKind(bt.kind));
			if (b->getOp() == EOpIndexDirect && b->getRight()->getAsConstant())
			{
				lv.dynamic = false;
				lv.indexConst = b->getRight()->getAsConstant()->toInt();
				if (lv.indexConst < 0 || lv.indexConst >= bt.comps())
				{
					Error(node->getLine(), "vector index out of range");
					return false;
				}
			}
			else
			{
				int idx = CompileExpr(b->getRight());
				if (idx < 0) return false;
				lv.dynamic = true;
				lv.indexReg = idx;
			}
			return true;
		}
		if (b->getOp() == EOpVectorSwizzle)
		{
			TIntermSymbol* baseSym = b->getLeft()->getAsSymbolNode();
			if (!baseSym)
			{
				Error(node->getLine(), "unsupported assignment target in a recursive component");
				return false;
			}
			int base = MapSymbol(baseSym);
			if (base < 0) return false;
			VType bt = RegType(base);
			if (!bt.isVector() && !bt.isBoolVector())
			{
				Error(node->getLine(), "swizzle assignment on a non-vector value");
				return false;
			}
			TIntermAggregate* fields = b->getRight()->getAsAggregate();
			if (!fields) { Error(node->getLine(), "invalid swizzle assignment"); return false; }
			lv.kind = LValue::LV_Swz;
			lv.base = base;
			for (size_t i = 0; i < fields->getNodes().size(); ++i)
			{
				TIntermConstant* c = fields->getNodes()[i]->getAsConstant();
				if (!c) { Error(node->getLine(), "non-constant swizzle assignment"); return false; }
				int idx = c->toInt();
				if (idx < 0 || idx >= bt.comps())
				{
					Error(node->getLine(), "swizzle index out of range");
					return false;
				}
				lv.swz.push_back(idx);
			}
			if (lv.swz.empty()) { Error(node->getLine(), "empty swizzle assignment"); return false; }
			lv.type = lv.swz.size() == 1 ? VType(ElemKind(bt.kind))
			                             : MakeVectorType((int)lv.swz.size(), bt.isBoolVector());
			return true;
		}
	}
	Error(node->getLine(), "unsupported assignment target in a recursive component");
	return false;
}

int FunctionCompiler::ReadLValue(const LValue& lv)
{
	if (lv.kind == LValue::LV_Var) return lv.base;
	int r = NewReg(lv.type);
	Instr in;
	in.dst = r; in.a = lv.base; in.type = lv.type;
	if (lv.kind == LValue::LV_Comp)
	{
		in.kind = IK_Index;
		in.dynamic = lv.dynamic;
		in.indexReg = lv.indexReg;
		in.indexConst = lv.indexConst;
	}
	else
	{
		in.kind = IK_Swizzle;
		in.idx = lv.swz;
	}
	Emit(in);
	return r;
}

void FunctionCompiler::Broadcast(int& valueReg, const VType& target)
{
	VType vt = RegType(valueReg);
	if (target.isVector() && vt.isScalar())
	{
		Instr in;
		in.kind = IK_Ctor;
		in.type = target;
		in.a = valueReg;
		in.dst = NewReg(target);
		valueReg = in.dst;
		Emit(in);
	}
}

void FunctionCompiler::StoreLValue(const LValue& lv, int valueReg)
{
	int v = valueReg;
	if (lv.kind == LValue::LV_Var)
	{
		if (RegType(lv.base).isVector() && RegType(v).isScalar()) Broadcast(v, RegType(lv.base));
		Instr in;
		in.kind = IK_Store;
		in.dst = lv.base;
		in.a = v;
		in.type = RegType(lv.base);
		Emit(in);
		return;
	}
	if (lv.kind == LValue::LV_Comp)
	{
		Instr in;
		in.kind = IK_StoreComp;
		in.dst = lv.base;
		in.a = v;
		in.dynamic = lv.dynamic;
		in.indexReg = lv.indexReg;
		in.indexConst = lv.indexConst;
		in.type = lv.type;
		Emit(in);
		return;
	}
	VType vt = RegType(v);
	if (vt.comps() == 1)
	{
		Instr in;
		in.kind = IK_StoreComp;
		in.dst = lv.base;
		in.a = v;
		in.dynamic = false;
		in.indexConst = lv.swz[0];
		in.type = lv.type;
		Emit(in);
		return;
	}
	Instr in;
	in.kind = IK_StoreSwz;
	in.dst = lv.base;
	in.a = v;
	in.idx = lv.swz;
	in.type = lv.type;
	Emit(in);
}

void FunctionCompiler::CompileDeclaration(TIntermDeclaration* decl)
{
	VType t;
	if (!MapType(*decl->getTypePointer(), t, decl->getLine(), "local variable")) return;
	TIntermTyped* d = decl->getDeclaration();
	TIntermSymbol* sym = 0;
	TIntermTyped* init = 0;
	if (d && d->getAsSymbolNode())
		sym = d->getAsSymbolNode();
	else if (d && d->getAsBinaryNode() && d->getAsBinaryNode()->getOp() == EOpAssign)
	{
		sym = d->getAsBinaryNode()->getLeft()->getAsSymbolNode();
		init = d->getAsBinaryNode()->getRight();
	}
	if (!sym)
	{
		Error(decl->getLine(), "unsupported declaration in a recursive component");
		return;
	}
	int r = NewReg(t);
	m_SymbolRegs[sym->getId()] = r;

	Instr def;
	def.kind = IK_Const;
	def.dst = r; def.type = t; def.line = decl->getLine();
	for (int i = 0; i < t.comps(); ++i)
	{
		if (ElemKind(t.kind) == VKInt) def.ivals.push_back(0);
		else if (ElemKind(t.kind) == VKBool) def.bvals.push_back(false);
		else def.fvals.push_back(0.0f);
	}
	Emit(def);

	if (init)
	{
		int v = CompileExpr(init);
		if (v >= 0)
		{
			Broadcast(v, t);
			Instr st;
			st.kind = IK_Store;
			st.dst = r; st.a = v; st.type = t;
			Emit(st);
		}
	}
}

void FunctionCompiler::CompileSequence(TIntermAggregate* agg)
{
	for (size_t i = 0; i < agg->getNodes().size(); ++i)
		CompileStmt(agg->getNodes()[i]);
}

void FunctionCompiler::CompileSelection(TIntermSelection* sel)
{
	int cond = CompileExpr(sel->getCondition());
	if (cond < 0) return;
	cond = CoerceToBool(cond);
	if (cond < 0) return;
	Instr jf;
	jf.kind = IK_JumpIfFalse;
	jf.a = cond; jf.target = -1; jf.line = sel->getLine();
	int jfIndex = Emit(jf);

	if (sel->getTrueBlock()) CompileStmt(sel->getTrueBlock());

	if (sel->getFalseBlock())
	{
		std::vector<int> endJumps;
		AddJump(endJumps);
		Patch(jfIndex, (int)m_Code.size());
		CompileStmt(sel->getFalseBlock());
		PatchJumps(endJumps);
	}
	else
	{
		Patch(jfIndex, (int)m_Code.size());
	}
}

void FunctionCompiler::CompileLoop(TIntermLoop* loop)
{
	TLoopType type = loop->getType();
	if (type == ELoopFor)
	{
		int start = (int)m_Code.size();
		std::vector<int> exitJumps;
		if (loop->getCondition())
		{
			int cond = CompileExpr(loop->getCondition());
			if (cond < 0) return;
			cond = CoerceToBool(cond);
			if (cond < 0) return;
			Instr jf;
			jf.kind = IK_JumpIfFalse;
			jf.a = cond; jf.target = -1; jf.line = loop->getLine();
			exitJumps.push_back(Emit(jf));
		}
		LoopCtx ctx;
		m_LoopStack.push_back(ctx);
		if (loop->getBody()) CompileStmt(loop->getBody());
		int contTarget = (int)m_Code.size();
		for (size_t i = 0; i < m_LoopStack.back().continueJumps.size(); ++i)
			Patch(m_LoopStack.back().continueJumps[i], contTarget);
		m_LoopStack.back().continueJumps.clear();
		if (loop->getExpression()) CompileExpr(loop->getExpression());
		Instr back;
		back.kind = IK_Jump;
		back.target = start;
		Emit(back);
		LoopCtx done = m_LoopStack.back();
		m_LoopStack.pop_back();
		PatchJumps(done.breakJumps);
		PatchJumps(exitJumps);
		return;
	}
	if (type == ELoopWhile)
	{
		int start = (int)m_Code.size();
		int cond = CompileExpr(loop->getCondition());
		if (cond < 0) return;
		cond = CoerceToBool(cond);
		if (cond < 0) return;
		Instr jf;
		jf.kind = IK_JumpIfFalse;
		jf.a = cond; jf.target = -1; jf.line = loop->getLine();
		int exit = Emit(jf);
		LoopCtx ctx;
		ctx.continueKnown = true;
		ctx.continueTarget = start;
		m_LoopStack.push_back(ctx);
		if (loop->getBody()) CompileStmt(loop->getBody());
		Instr back;
		back.kind = IK_Jump;
		back.target = start;
		Emit(back);
		LoopCtx done = m_LoopStack.back();
		m_LoopStack.pop_back();
		Patch(exit, (int)m_Code.size());
		PatchJumps(done.breakJumps);
		return;
	}
	{
		int start = (int)m_Code.size();
		LoopCtx ctx;
		m_LoopStack.push_back(ctx);
		if (loop->getBody()) CompileStmt(loop->getBody());
		int condPos = (int)m_Code.size();
		for (size_t i = 0; i < m_LoopStack.back().continueJumps.size(); ++i)
			Patch(m_LoopStack.back().continueJumps[i], condPos);
		m_LoopStack.back().continueJumps.clear();
		int cond = CompileExpr(loop->getCondition());
		if (cond < 0) { m_LoopStack.pop_back(); return; }
		cond = CoerceToBool(cond);
		if (cond < 0) { m_LoopStack.pop_back(); return; }
		Instr jf;
		jf.kind = IK_JumpIfFalse;
		jf.a = cond; jf.target = -1; jf.line = loop->getLine();
		int skip = Emit(jf);
		Instr back;
		back.kind = IK_Jump;
		back.target = start;
		Emit(back);
		Patch(skip, (int)m_Code.size());
		LoopCtx done = m_LoopStack.back();
		m_LoopStack.pop_back();
		PatchJumps(done.breakJumps);
	}
}

void FunctionCompiler::CompileBranch(TIntermBranch* br)
{
	const TSourceLoc& loc = br->getLine();
	switch (br->getFlowOp())
	{
	case EOpKill:
		Error(loc, "discard is not supported in a recursive component");
		return;
	case EOpBreak:
		if (m_LoopStack.empty()) { Error(loc, "break outside a loop"); return; }
		AddJump(m_LoopStack.back().breakJumps);
		return;
	case EOpContinue:
		if (m_LoopStack.empty()) { Error(loc, "continue outside a loop"); return; }
		if (m_LoopStack.back().continueKnown)
		{
			Instr in;
			in.kind = IK_Jump;
			in.target = m_LoopStack.back().continueTarget;
			in.line = loc;
			Emit(in);
		}
		else
		{
			AddJump(m_LoopStack.back().continueJumps);
		}
		return;
	case EOpReturn:
		{
			int value = -1;
			if (br->getExpression())
			{
				value = CompileExpr(br->getExpression());
				if (value < 0) return;
			}
			if (!m_InlineStack.empty())
			{
				InlineCtx& ctx = m_InlineStack.back();
				if (ctx.retReg >= 0 && value >= 0)
				{
					Instr mv;
					mv.kind = IK_Move;
					mv.dst = ctx.retReg; mv.a = value; mv.type = ctx.retType; mv.line = loc;
					Emit(mv);
				}
				AddJump(ctx.returnJumps);
				return;
			}
			Instr in;
			in.kind = IK_Return;
			in.a = value;
			in.type = m_Fn.returnType;
			in.line = loc;
			Emit(in);
			return;
		}
	default:
		Error(loc, "unsupported control flow in a recursive component");
		return;
	}
}

void FunctionCompiler::CompileStmt(TIntermNode* node)
{
	if (!node) return;
	if (node->getAsDeclaration()) { CompileDeclaration(node->getAsDeclaration()); return; }
	if (node->getAsSelectionNode() && node->getAsSelectionNode()->getBasicType() == EbtVoid)
	{
		CompileSelection(node->getAsSelectionNode());
		return;
	}
	if (node->getAsLoop()) { CompileLoop(node->getAsLoop()); return; }
	if (node->getAsBranch()) { CompileBranch(node->getAsBranch()); return; }
	if (node->getAsAggregate())
	{
		TIntermAggregate* agg = node->getAsAggregate();
		if (agg->getOp() == EOpSequence) { CompileSequence(agg); return; }
		if (agg->getOp() == EOpNull) return;
		CompileExpr(agg);
		return;
	}
	if (node->getAsTyped()) { CompileExpr(node); return; }
	Error(node->getLine(), "unsupported statement in a recursive component");
}

bool FunctionCompiler::compile()
{
	for (size_t i = 0; i < m_Fn.params.size(); ++i)
	{
		VType pt;
		if (!MapType(m_Fn.params[i]->getType(), pt, m_Fn.params[i]->getLine(), "parameter"))
			return false;
		TQualifier q = m_Fn.params[i]->getQualifier();
		if (q == EvqOut || q == EvqInOut)
		{
			Error(m_Fn.params[i]->getLine(), "out/inout parameters are not supported in a recursive component");
			return false;
		}
		int r = NewReg(pt);
		m_ParamRegs.push_back(r);
		m_SymbolRegs[m_Fn.params[i]->getId()] = r;
	}
	VType rt;
	if (!MapType(m_Fn.node->getType(), rt, m_Fn.node->getLine(), "return type")) return false;
	m_Fn.returnType = rt;
	for (size_t i = 0; i < m_Fn.body.size(); ++i)
		CompileStmt(m_Fn.body[i]);
	return !m_Failed;
}

} // namespace
// ---------------------------------------------------------------------------------------------
// Driver: analysis
// ---------------------------------------------------------------------------------------------

namespace {

void Lowering::Fail(const TSourceLoc& loc, const std::string& msg)
{
	if (m_Failed) return;
	m_Failed = true;
	std::stringstream ss;
	if (loc.file) ss << loc.file;
	ss << "(" << (loc.line > 0 ? loc.line : 0) << "): ERROR: " << msg << "\n";
	m_Sink.info << ss.str();
}

std::string Lowering::WrapperName(int fn) const
{
	std::string safe = m_Functions[fn].plain;
	std::string out;
	for (size_t i = 0; i < safe.size(); ++i)
	{
		char c = safe[i];
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')
			out += c;
		else
			out += '_';
	}
	return "xlat_br_f" + IntToStr(fn) + "_" + out;
}

void Lowering::CollectFunctions(TIntermNode* node)
{
	if (!node) return;
	if (node->getAsAggregate())
	{
		TIntermAggregate* agg = node->getAsAggregate();
		if (agg->getOp() == EOpFunction)
		{
			FunctionInfo fn;
			fn.index = (int)m_Functions.size();
			fn.node = agg;
			fn.mangled = agg->getName().c_str();
			fn.plain = agg->getPlainName().c_str();
			m_Functions.push_back(fn);
			m_FunctionByName[fn.mangled] = fn.index;

			FunctionInfo* self = &m_Functions.back();
			for (size_t i = 0; i < agg->getNodes().size(); ++i)
			{
				TIntermAggregate* child = agg->getNodes()[i]->getAsAggregate();
				if (child && child->getOp() == EOpParameters)
				{
					for (size_t j = 0; j < child->getNodes().size(); ++j)
					{
						TIntermSymbol* p = child->getNodes()[j]->getAsSymbolNode();
						if (p) self->params.push_back(p);
					}
				}
				else if (i > 0)
				{
					self->body.push_back(agg->getNodes()[i]);
				}
			}
			return;
		}
		for (size_t i = 0; i < agg->getNodes().size(); ++i)
			CollectFunctions(agg->getNodes()[i]);
	}
}

void Lowering::CollectCalls(TIntermNode* node, FunctionInfo& fn)
{
	if (!node) return;
	if (node->getAsAggregate())
	{
		TIntermAggregate* agg = node->getAsAggregate();
		if (agg->getOp() == EOpFunctionCall)
		{
			FunctionInfo* callee = FindFunction(agg->getName().c_str());
			if (callee && std::find(fn.calls.begin(), fn.calls.end(), callee->index) == fn.calls.end())
				fn.calls.push_back(callee->index);
		}
		for (size_t i = 0; i < agg->getNodes().size(); ++i)
			CollectCalls(agg->getNodes()[i], fn);
		return;
	}
	if (node->getAsBinaryNode())
	{
		CollectCalls(node->getAsBinaryNode()->getLeft(), fn);
		CollectCalls(node->getAsBinaryNode()->getRight(), fn);
		return;
	}
	if (node->getAsUnaryNode()) { CollectCalls(node->getAsUnaryNode()->getOperand(), fn); return; }
	if (node->getAsSelectionNode())
	{
		CollectCalls(node->getAsSelectionNode()->getCondition(), fn);
		CollectCalls(node->getAsSelectionNode()->getTrueBlock(), fn);
		CollectCalls(node->getAsSelectionNode()->getFalseBlock(), fn);
		return;
	}
	if (node->getAsLoop())
	{
		CollectCalls(node->getAsLoop()->getCondition(), fn);
		CollectCalls(node->getAsLoop()->getBody(), fn);
		CollectCalls(node->getAsLoop()->getExpression(), fn);
		return;
	}
	if (node->getAsBranch()) { CollectCalls(node->getAsBranch()->getExpression(), fn); return; }
	if (node->getAsDeclaration()) { CollectCalls(node->getAsDeclaration()->getDeclaration(), fn); return; }
}

void Lowering::Tarjan(int v)
{
	m_TarjanIndex[v] = m_TarjanLow[v] = m_TarjanCounter++;
	m_TarjanStack.push_back(v);
	m_TarjanOnStack[v] = true;
	const std::vector<int>& calls = m_Functions[v].calls;
	for (size_t i = 0; i < calls.size(); ++i)
	{
		int w = calls[i];
		if (m_TarjanIndex[w] < 0)
		{
			Tarjan(w);
			m_TarjanLow[v] = Min(m_TarjanLow[v], m_TarjanLow[w]);
		}
		else if (m_TarjanOnStack[w])
		{
			m_TarjanLow[v] = Min(m_TarjanLow[v], m_TarjanIndex[w]);
		}
	}
	if (m_TarjanLow[v] == m_TarjanIndex[v])
	{
		int scc = m_SccCounter++;
		std::vector<int> members;
		for (;;)
		{
			int w = m_TarjanStack.back();
			m_TarjanStack.pop_back();
			m_TarjanOnStack[w] = false;
			m_Functions[w].sccId = scc;
			members.push_back(w);
			if (w == v) break;
		}
		bool selfRecursive = false;
		for (size_t i = 0; i < members.size(); ++i)
		{
			int m = members[i];
			for (size_t c = 0; c < m_Functions[m].calls.size(); ++c)
				if (m_Functions[m].calls[c] == m) selfRecursive = true;
		}
		bool recursive = (members.size() > 1) || selfRecursive;
		for (size_t i = 0; i < members.size(); ++i)
		{
			m_Functions[members[i]].recursive = recursive;
			if (recursive) m_SccMembers[scc] = members;
		}
	}
}

void Lowering::ComputeSCCs()
{
	int n = (int)m_Functions.size();
	m_TarjanIndex.assign(n, -1);
	m_TarjanLow.assign(n, -1);
	m_TarjanOnStack.assign(n, false);
	m_TarjanStack.clear();
	m_TarjanCounter = 0;
	m_SccCounter = 0;
	m_SccMembers.clear();
	for (int i = 0; i < n; ++i)
		if (m_TarjanIndex[i] < 0) Tarjan(i);
	m_IsComponent.assign(n, false);
	for (int i = 0; i < n; ++i) m_IsComponent[i] = m_Functions[i].recursive;
}

int Lowering::FindEntry()
{
	for (size_t i = 0; i < m_Functions.size(); ++i)
		if (m_Functions[i].plain == "main" || m_Functions[i].plain == "xlat_main" ||
		    m_Functions[i].mangled == "xlat_main(")
			return (int)i;
	return -1;
}

void Lowering::ComputeReachable()
{
	for (size_t i = 0; i < m_Functions.size(); ++i) m_Functions[i].reachable = false;
	if (m_EntryIndex < 0) return;
	std::vector<int> stack;
	stack.push_back(m_EntryIndex);
	m_Functions[m_EntryIndex].reachable = true;
	while (!stack.empty())
	{
		int v = stack.back();
		stack.pop_back();
		for (size_t i = 0; i < m_Functions[v].calls.size(); ++i)
		{
			int w = m_Functions[v].calls[i];
			if (!m_Functions[w].reachable)
			{
				m_Functions[w].reachable = true;
				stack.push_back(w);
			}
		}
	}
}

// Order components so that callee components (in the SCC condensation) are emitted before
// callers. Cross-component entry points get prototypes anyway, but a deterministic order
// keeps generated output stable.

} // namespace

// ---------------------------------------------------------------------------------------------
// Driver: code emission
// ---------------------------------------------------------------------------------------------

namespace {

std::string Lowering::Access(const Member& m, int localReg) const
{
	const RegInfo& ri = m.compiler->getRegs()[localReg];
	if (ri.isUniform) return ri.uniformName;
	return "f.f" + IntToStr(m.localId) + "_r" + IntToStr(localReg);
}

std::string Lowering::BroadcastText(const std::string& expr, const VType& from,
                                    int targetComps, bool boolVector) const
{
	if (targetComps > 1 && from.comps() == 1)
		return std::string(VTypeName(MakeVectorType(targetComps, boolVector))) + "(" + expr + ")";
	return expr;
}


std::string Lowering::InstrText(const Component& comp, const Member& m, const Instr& in,
                                int memberIndex, int compId) const
{
	std::stringstream out;
	const FunctionCompiler* fc = m.compiler;
	const std::vector<RegInfo>& regs = fc->getRegs();
	#define ACC(r) Access(m, (r))
	#define RT(r) regs[(r)].type

	switch (in.kind)
	{
	case IK_Const:
		out << Access(m, in.dst) << " = ";
		if (in.type.comps() == 1)
		{
			if (!in.bvals.empty()) out << (in.bvals[0] ? "true" : "false");
			else if (!in.ivals.empty()) out << in.ivals[0];
			else out << FloatToStr(in.fvals.empty() ? 0.0f : in.fvals[0]);
		}
		else
		{
			out << VTypeName(in.type) << "(";
			for (int i = 0; i < in.type.comps(); ++i)
			{
				if (i) out << ", ";
				if (!in.bvals.empty()) out << (in.bvals[Min((int)i, (int)in.bvals.size() - 1)] ? "true" : "false");
				else if (!in.ivals.empty()) out << in.ivals[Min((int)i, (int)in.ivals.size() - 1)];
				else out << FloatToStr(in.fvals.empty() ? 0.0f : in.fvals[Min((int)i, (int)in.fvals.size() - 1)]);
			}
			out << ")";
		}
		break;
	case IK_Move:
	case IK_Store:
		out << Access(m, in.dst) << " = "
		    << BroadcastText(ACC(in.a), RT(in.a), RT(in.dst).comps(), RT(in.dst).isBoolVector());
		break;
	case IK_Bin:
		{
			VType lt = RT(in.a), rt = RT(in.b), resT = RT(in.dst);
			int targetComps = Max(lt.comps(), rt.comps());
			bool bvec = resT.isBoolVector() || lt.isBoolVector() || rt.isBoolVector();
			std::string l = BroadcastText(ACC(in.a), lt, targetComps, bvec);
			std::string r = BroadcastText(ACC(in.b), rt, targetComps, bvec);
			out << Access(m, in.dst) << " = ";
			switch (in.toper)
			{
			case EOpAdd: out << "(" << l << " + " << r << ")"; break;
			case EOpSub: out << "(" << l << " - " << r << ")"; break;
			case EOpMul: out << "(" << l << " * " << r << ")"; break;
			case EOpDiv: out << "(" << l << " / " << r << ")"; break;
			case EOpMod: out << "xll_mod_" << TypeSuffix(resT) << "_" << TypeSuffix(resT) << "(" << l << ", " << r << ")"; break;
			case EOpLessThan:
				out << (targetComps > 1 ? "lessThan(" + l + ", " + r + ")" : "(" + l + " < " + r + ")"); break;
			case EOpGreaterThan:
				out << (targetComps > 1 ? "greaterThan(" + l + ", " + r + ")" : "(" + l + " > " + r + ")"); break;
			case EOpLessThanEqual:
				out << (targetComps > 1 ? "lessThanEqual(" + l + ", " + r + ")" : "(" + l + " <= " + r + ")"); break;
			case EOpGreaterThanEqual:
				out << (targetComps > 1 ? "greaterThanEqual(" + l + ", " + r + ")" : "(" + l + " >= " + r + ")"); break;
			case EOpEqual: out << "(" << l << " == " << r << ")"; break;
			case EOpNotEqual: out << "(" << l << " != " << r << ")"; break;
			case EOpVectorEqual: out << "equal(" << l << ", " << r << ")"; break;
			case EOpVectorNotEqual: out << "notEqual(" << l << ", " << r << ")"; break;
			case EOpLogicalAnd: out << "(" << l << " && " << r << ")"; break;
			case EOpLogicalOr: out << "(" << l << " || " << r << ")"; break;
			case EOpLogicalXor: out << "(" << l << " != " << r << ")"; break;
			default: out << "(" << l << " + " << r << ")"; break;
			}
			break;
		}
	case IK_Un:
		{
			std::string s = ACC(in.a);
			std::string d = Access(m, in.dst);
			VType dt = RT(in.dst);
			out << d << " = ";
			switch (in.toper)
			{
			case EOpNegative: out << "(-" << s << ")"; break;
			case EOpLogicalNot: case EOpVectorLogicalNot: out << "(!" << s << ")"; break;
			case EOpConvIntToFloat: case EOpConvBoolToFloat: out << "float(" << s << ")"; break;
			case EOpConvFloatToInt: case EOpConvBoolToInt: out << "int(" << s << ")"; break;
			case EOpConvFloatToBool: case EOpConvIntToBool: out << "bool(" << s << ")"; break;
			case EOpRadians: out << "radians(" << s << ")"; break;
			case EOpDegrees: out << "degrees(" << s << ")"; break;
			case EOpSin: out << "sin(" << s << ")"; break;
			case EOpCos: out << "cos(" << s << ")"; break;
			case EOpTan: out << "tan(" << s << ")"; break;
			case EOpAsin: out << "asin(" << s << ")"; break;
			case EOpAcos: out << "acos(" << s << ")"; break;
			case EOpAtan: out << "atan(" << s << ")"; break;
			case EOpExp: out << "exp(" << s << ")"; break;
			case EOpLog: out << "log(" << s << ")"; break;
			case EOpExp2: out << "exp2(" << s << ")"; break;
			case EOpLog2: out << "log2(" << s << ")"; break;
			case EOpSqrt: out << "sqrt(" << s << ")"; break;
			case EOpInverseSqrt: out << "inversesqrt(" << s << ")"; break;
			case EOpAbs: out << "abs(" << s << ")"; break;
			case EOpSign: out << "sign(" << s << ")"; break;
			case EOpFloor: out << "floor(" << s << ")"; break;
			case EOpCeil: out << "ceil(" << s << ")"; break;
			case EOpFract: out << "fract(" << s << ")"; break;
			case EOpLength: out << "length(" << s << ")"; break;
			case EOpNormalize: out << "normalize(" << s << ")"; break;
			case EOpAny: out << "any(" << s << ")"; break;
			case EOpAll: out << "all(" << s << ")"; break;
			case EOpRound: out << "xll_round_" << TypeSuffix(dt) << "(" << s << ")"; break;
			case EOpTrunc: out << "xll_trunc_" << TypeSuffix(dt) << "(" << s << ")"; break;
			case EOpLog10: out << "xll_log10_" << TypeSuffix(dt) << "(" << s << ")"; break;
			case EOpSaturate: out << "xll_saturate_" << TypeSuffix(dt) << "(" << s << ")"; break;
			default: out << VTypeName(dt) << "(" << s << ")"; break;
			}
			break;
		}
	case IK_Ctor:
		out << Access(m, in.dst) << " = " << VTypeName(in.type) << "(";
		if (in.a >= 0 && in.args.empty()) out << ACC(in.a);
		else
			for (size_t i = 0; i < in.args.size(); ++i)
			{
				if (i) out << ", ";
				out << ACC(in.args[i]);
			}
		out << ")";
		break;
	case IK_Swizzle:
		{
			// Emit via indexing (no .xyzw) so the generated code stays in the portable subset.
			out << Access(m, in.dst) << " = ";
			if (in.idx.size() == 1)
				out << ACC(in.a) << "[" << in.idx[0] << "]";
			else
			{
				out << VTypeName(in.type) << "(";
				for (size_t i = 0; i < in.idx.size(); ++i)
				{
					if (i) out << ", ";
					out << ACC(in.a) << "[" << in.idx[i] << "]";
				}
				out << ")";
			}
			break;
		}
	case IK_Index:
		out << Access(m, in.dst) << " = " << ACC(in.a) << "["
		    << (in.dynamic ? ACC(in.indexReg) : IntToStr(in.indexConst)) << "]";
		break;
	case IK_StoreComp:
		out << Access(m, in.dst) << "["
		    << (in.dynamic ? ACC(in.indexReg) : IntToStr(in.indexConst)) << "] = " << ACC(in.a);
		break;
	case IK_StoreSwz:
		{
			// One component store per lane; reads of the source vector use constant indexing.
			for (size_t i = 0; i < in.idx.size(); ++i)
			{
				if (i) out << "\n            ";
				out << Access(m, in.dst) << "[" << in.idx[i] << "] = " << ACC(in.a) << "["
				    << i << "]";
			}
			break;
		}
	case IK_Builtin:
		out << Access(m, in.dst) << " = " << in.name << "(";
		for (size_t i = 0; i < in.args.size(); ++i)
		{
			if (i) out << ", ";
			out << ACC(in.args[i]);
		}
		out << ")";
		break;
	default:
		out << "/* nop */";
		break;
	}
	(void)comp; (void)memberIndex; (void)compId;
	#undef ACC
	#undef RT
	return out.str();
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Driver: component construction, code emission, orchestration
// ---------------------------------------------------------------------------------------------

namespace {

void Lowering::BuildComponents()
{
	m_Components.clear();
	m_ComponentOfScc.clear();
	m_LocalOfFunction.clear();
	m_ComponentOfFunction.assign(m_Functions.size(), -1);

	// One component per recursive SCC.
	for (std::map<int, std::vector<int> >::iterator it = m_SccMembers.begin(); it != m_SccMembers.end(); ++it)
	{
		Component comp;
		comp.id = (int)m_Components.size();
		comp.scc = it->first;
		comp.regCount = 0;
		comp.instrCount = 0;
		int localId = 0;
		for (size_t i = 0; i < it->second.size(); ++i)
		{
			int fn = it->second[i];
			Member m;
			m.fn = fn;
			m.localId = localId++;
			m.baseReg = comp.regCount;
			m.basePc = comp.instrCount;
			m.compiler = m_Compilers[fn];
			comp.members.push_back(m);
			comp.memberIndex[fn] = (int)comp.members.size() - 1;
			comp.regCount += (int)m.compiler->getRegs().size();
			comp.instrCount += (int)m.compiler->getCode().size() + 1;
			m_LocalOfFunction[fn] = m.localId;
			m_ComponentOfFunction[fn] = comp.id;
		}
		m_ComponentOfScc[comp.scc] = comp.id;
		m_Components.push_back(comp);
	}
}

#define KI(x) (x)

// --- shared runtime: only globals with constant initialisers (GLSL 1.20) ---------------------
void Lowering::BuildPrelude(std::string& out)
{
	std::stringstream ss;
	ss << "\n// --- bounded-recursion runtime ---\n";
	ss << "int xlat_br_depth = 0;\n";
	ss << "bool xlat_br_overflow = false;\n";
	ss << "float xlat_br_rvf = 0.0;\n";
	ss << "int xlat_br_rvi = 0;\n";
	ss << "bool xlat_br_rvb = false;\n";
	ss << "vec2 xlat_br_rvv2 = vec2(0.0);\n";
	ss << "vec3 xlat_br_rvv3 = vec3(0.0);\n";
	ss << "vec4 xlat_br_rvv4 = vec4(0.0);\n";
	ss << "bvec2 xlat_br_rvbv2 = bvec2(false);\n";
	ss << "bvec3 xlat_br_rvbv3 = bvec3(false);\n";
	ss << "bvec4 xlat_br_rvbv4 = bvec4(false);\n";
	ss << "vec4 xlat_br_ret(vec4 c) { if (xlat_br_overflow) return vec4(1.0, 0.0, 1.0, 1.0); return c; }\n";
	out += ss.str();
}

// Frame struct, prototype for the zero-constructing factory, frame stack, stack pointer and
// saved-pc stack for one component. The factory is defined later (GLSL 1.20 has no struct
// constructors); the backward declaration keeps the definition order free.
void Lowering::BuildFrameAndData(int compId, std::string& out)
{
	const Component& comp = m_Components[compId];
	std::stringstream ss;
	ss << "struct " << FrameType(compId) << " {\n";
	ss << "    int pc;\n";
	ss << "    int fn;\n";
	for (size_t mi = 0; mi < comp.members.size(); ++mi)
	{
		const Member& m = comp.members[mi];
		const std::vector<RegInfo>& regs = m.compiler->getRegs();
		for (size_t r = 0; r < regs.size(); ++r)
		{
			if (regs[r].isUniform) continue;
			ss << "    " << VTypeName(regs[r].type) << " f" << IntToStr(m.localId)
			   << "_r" << IntToStr((int)r) << ";\n";
		}
	}
	ss << "};\n";
	ss << FrameType(compId) << " " << MakeFn(compId) << "();\n\n";

	ss << FrameType(compId) << " " << StackName(compId) << "[" << IntToStr(m_MaxDepth + 1) << "];\n";
	ss << "int " << SpName(compId) << " = 0;\n";
	ss << "int xlat_br_pc_" << ComponentPrefix(compId) << "[" << IntToStr(m_MaxDepth + 1) << "];\n\n";
	out += ss.str();
}

// The zero factory: writes every field to a safe default, so no register is ever read before
// it is assigned. It takes no arguments and returns by value.
void Lowering::BuildFactory(int compId, std::string& out)
{
	const Component& comp = m_Components[compId];
	std::stringstream ss;
	ss << FrameType(compId) << " " << MakeFn(compId) << "() {\n";
	ss << "    " << FrameType(compId) << " f;\n";
	ss << "    f.pc = -1;\n    f.fn = 0;\n";
	for (size_t mi = 0; mi < comp.members.size(); ++mi)
	{
		const Member& m = comp.members[mi];
		const std::vector<RegInfo>& regs = m.compiler->getRegs();
		for (size_t r = 0; r < regs.size(); ++r)
		{
			if (regs[r].isUniform) continue;
			ss << "    f.f" << IntToStr(m.localId) << "_r" << IntToStr((int)r)
			   << " = " << VDefault(regs[r].type) << ";\n";
		}
	}
	ss << "    return f;\n}\n\n";
	out += ss.str();
}

// Entry wrapper: one machine invocation. Sets up frame 0, runs the step loop until the root
// frame returns, then yields the shared return register.
void Lowering::BuildWrapper(int compId, const Member& m, std::string& out)
{
	const FunctionInfo& fn = m_Functions[m.fn];
	const std::vector<RegInfo>& regs = m.compiler->getRegs();
	std::stringstream ss;

	ss << VTypeName(fn.returnType) << " " << MemberName(m.fn) << "(";
	for (size_t i = 0; i < m.compiler->getParamRegs().size(); ++i)
	{
		int pr = m.compiler->getParamRegs()[i];
		if (i) ss << ", ";
		ss << "in " << VTypeName(regs[pr].type) << " p" << IntToStr((int)i);
	}
	ss << ") {\n";
	ss << "    if (xlat_br_depth == 0) { xlat_br_overflow = false; }\n";
	ss << "    if (xlat_br_overflow) ";
	if (!fn.returnType.isVoid()) ss << "return " << VDefault(fn.returnType) << ";\n";
	else ss << "return;\n";
	ss << "    " << SpName(compId) << " = 0;\n";
	ss << "    " << StackName(compId) << "[0] = " << MakeFn(compId) << "();\n";
	for (size_t i = 0; i < m.compiler->getParamRegs().size(); ++i)
	{
		int pr = m.compiler->getParamRegs()[i];
		ss << "    " << StackName(compId) << "[0].f" << IntToStr(m.localId) << "_r"
		   << IntToStr(pr) << " = p" << IntToStr((int)i) << ";\n";
	}
	// The root frame occupies a budget slot: exceeding it here can only happen defensively.
	ss << "    if (xlat_br_depth >= " << IntToStr(m_MaxDepth) << ") { xlat_br_overflow = true;";
	if (!fn.returnType.isVoid()) ss << " return " << VDefault(fn.returnType) << ";";
	else ss << " return;";
	ss << " }\n";
	ss << "    xlat_br_depth = xlat_br_depth + 1;\n";
	ss << "    " << StackName(compId) << "[0].pc = " << IntToStr(m.basePc) << ";\n";
	ss << "    " << StepName(compId) << "();\n";
	if (!fn.returnType.isVoid())
		ss << "    return " << RvName(fn.returnType) << ";\n";
	ss << "}\n\n";
	out += ss.str();
}

// Forward declarations of the wrapper entry points and step functions, so cross-component
// calls and step/wrapper mutual references order-independently.
void Lowering::BuildPrototypes(int compId, std::string& out)
{
	const Component& comp = m_Components[compId];
	std::stringstream ss;
	for (size_t mi = 0; mi < comp.members.size(); ++mi)
	{
		const Member& m = comp.members[mi];
		const FunctionInfo& fn = m_Functions[m.fn];
		const std::vector<RegInfo>& regs = m.compiler->getRegs();
		ss << VTypeName(fn.returnType) << " " << MemberName(m.fn) << "(";
		for (size_t i = 0; i < m.compiler->getParamRegs().size(); ++i)
		{
			int pr = m.compiler->getParamRegs()[i];
			if (i) ss << ", ";
			ss << "in " << VTypeName(regs[pr].type) << " p" << IntToStr((int)i);
		}
		ss << ");\n";
	}
	ss << "void " << StepName(compId) << "();\n";
	out += ss.str();
}

void Lowering::EmitCallSame(std::stringstream& ss, const Component& comp, const Member& caller,
                            const Instr& in, int compId, int resumePc) const
{
	const Member& callee = comp.members[comp.memberIndex.find(in.callee)->second];
	const std::vector<RegInfo>& cregs = callee.compiler->getRegs();
	const std::vector<RegInfo>& rregs = caller.compiler->getRegs();
	ss << "            if (xlat_br_depth >= " << IntToStr(m_MaxDepth) << ") { xlat_br_overflow = true; return; }\n";
	ss << "            f.pc = " << resumePc << ";\n";
	ss << "            " << StackName(compId) << "[" << SpName(compId) << "] = f;\n";
	ss << "            xlat_br_depth = xlat_br_depth + 1;\n";
	ss << "            " << SpName(compId) << " = " << SpName(compId) << " + 1;\n";
	ss << "            " << StackName(compId) << "[" << SpName(compId) << "] = "
	   << MakeFn(compId) << "();\n";
	const std::vector<int>& pregs = callee.compiler->getParamRegs();
	for (size_t k = 0; k < in.args.size() && k < pregs.size(); ++k)
	{
		int preg = pregs[k];
		ss << "            " << StackName(compId) << "[" << SpName(compId) << "].f"
		   << IntToStr(callee.localId) << "_r" << IntToStr(preg) << " = "
		   << BroadcastText(Access(caller, in.args[k]), rregs[in.args[k]].type,
		                    cregs[preg].type.comps(), cregs[preg].type.isBoolVector()) << ";\n";
	}
	ss << "            " << StackName(compId) << "[" << SpName(compId) << "].pc = "
	   << IntToStr(callee.basePc) << ";\n";
}

void Lowering::EmitCallExt(std::stringstream& ss, const Component& comp, const Member& caller,
                           const Instr& in, int compId, int resumePc) const
{
	(void)comp;
	std::stringstream args;
	for (size_t k = 0; k < in.args.size(); ++k)
	{
		if (k) args << ", ";
		args << Access(caller, in.args[k]);
	}
	ss << "            f.pc = " << resumePc << ";\n";
	ss << "            " << StackName(compId) << "[" << SpName(compId) << "] = f;\n";
	if (!in.type.isVoid())
		ss << "            f.f" << IntToStr(caller.localId) << "_r" << IntToStr(in.dst)
		   << " = " << MemberName(in.callee) << "(" << args.str() << ");\n";
	else
		ss << "            " << MemberName(in.callee) << "(" << args.str() << ");\n";
	ss << "            if (xlat_br_overflow) return;\n";
	ss << "            " << StackName(compId) << "[" << SpName(compId) << "] = f;\n";
}

// The step function runs the machine iteratively. Each loop iteration reloads the top frame,
// executes exactly one transition and writes it back (or changes the stack). A push simply
// continues the loop with the freshly pushed child. A return pops; when the root frame is
// popped the loop ends and the wrapper yields the shared return register.
void Lowering::BuildStepFunction(int compId, std::string& out)
{
	const Component& comp = m_Components[compId];
	std::stringstream ss;
	ss << "void " << StepName(compId) << "() {\n";
	ss << "    while (true) {\n";
	ss << "        if (xlat_br_overflow) return;\n";
	ss << "        " << FrameType(compId) << " f = " << StackName(compId) << "["
	   << SpName(compId) << "];\n";

	bool first = true;
	// Emit a dispatch over every pc in the component.
	for (int pass = 0; pass < 2; ++pass)
	{
		for (size_t mi = 0; mi < comp.members.size(); ++mi)
		{
			const Member& m = comp.members[mi];
			const std::vector<Instr>& code = m.compiler->getCode();
			const std::vector<RegInfo>& regs = m.compiler->getRegs();
			int basePc = m.basePc;
			if (pass == 0)
			{
				// First pass is only to compute the total pc range for the trailing else.
				continue;
			}
			for (size_t ii = 0; ii < code.size(); ++ii)
			{
				const Instr& in = code[ii];
				int pc = basePc + (int)ii;
				ss << "        ";
				if (first) { first = false; ss << "if"; }
				else ss << "else if";
				ss << " (f.pc == " << pc << ") {\n";

				if (in.kind == IK_Jump)
				{
					ss << "            f.pc = " << (in.target >= 0 ? basePc + in.target : basePc + (int)code.size()) << ";\n";
					ss << "            " << StackName(compId) << "[" << SpName(compId) << "] = f;\n";
				}
				else if (in.kind == IK_JumpIfFalse)
				{
					ss << "            if (!" << Access(m, in.a) << ") f.pc = "
					   << (in.target >= 0 ? basePc + in.target : basePc + (int)code.size()) << ";\n";
					ss << "            else f.pc = " << (pc + 1) << ";\n";
					ss << "            " << StackName(compId) << "[" << SpName(compId) << "] = f;\n";
				}
				else if (in.kind == IK_Return)
				{
					if (in.a >= 0)
						ss << "            " << RvName(regs[in.a].type) << " = " << Access(m, in.a) << ";\n";
					ss << "            " << SpName(compId) << " = " << SpName(compId) << " - 1;\n";
					ss << "            xlat_br_depth = xlat_br_depth - 1;\n";
					ss << "            if (" << SpName(compId) << " < 0) return;\n";
				}
				else if (in.kind == IK_CallSameComp)
				{
					EmitCallSame(ss, comp, m, in, compId, pc + 1);
				}
				else if (in.kind == IK_ExtCall)
				{
					EmitCallExt(ss, comp, m, in, compId, pc + 1);
				}
				else if (in.kind == IK_Receive)
				{
					ss << "            f.f" << IntToStr(m.localId) << "_r" << IntToStr(in.dst)
					   << " = " << RvName(in.type) << ";\n";
					ss << "            f.pc = " << (pc + 1) << ";\n";
					ss << "            " << StackName(compId) << "[" << SpName(compId) << "] = f;\n";
				}
				else
				{
					ss << "            " << InstrText(comp, m, in, (int)mi, compId) << ";\n";
					ss << "            f.pc = " << (pc + 1) << ";\n";
					ss << "            " << StackName(compId) << "[" << SpName(compId) << "] = f;\n";
				}
				ss << "        }\n";
			}
		}
	}

	ss << "        else { return; }\n";
	ss << "    }\n";
	ss << "}\n\n";
	out += ss.str();
}

bool Lowering::run(TIntermNode*& root)
{
	m_Failed = false;
	m_Changed = false;
	m_NeedsRetHelper = false;

	CollectFunctions(root);
	if (m_Functions.empty()) return true;
	for (size_t i = 0; i < m_Functions.size(); ++i)
		CollectCalls(m_Functions[i].node, m_Functions[i]);

	ComputeSCCs();
	m_EntryIndex = FindEntry();
	if (m_EntryIndex < 0)
	{
		Fail(gNullSourceLoc, "failed to find the entry function");
		return false;
	}
	ComputeReachable();

	bool anyComponent = false;
	for (size_t i = 0; i < m_Functions.size(); ++i)
		if (m_IsComponent[i] && m_Functions[i].reachable) anyComponent = true;
	if (!anyComponent) return true;

	// Compile every reachable recursive member.
	m_Compilers.assign(m_Functions.size(), (FunctionCompiler*)0);
	for (std::map<int, std::vector<int> >::iterator it = m_SccMembers.begin(); it != m_SccMembers.end(); ++it)
	{
		for (size_t i = 0; i < it->second.size(); ++i)
		{
			int fn = it->second[i];
			FunctionCompiler* fc = new FunctionCompiler(*this, m_Functions[fn]);
			m_Compilers[fn] = fc;
			if (!fc->compile())
			{
				if (!m_Failed)
					Fail(m_Functions[fn].node->getLine(),
					     std::string("cannot lower recursive function '") + m_Functions[fn].plain + "'");
				return false;
			}
		}
	}

	BuildComponents();

	std::string generated;
	BuildPrelude(generated);

	// Component definitions in a deterministic order.
	std::vector<int> order;
	for (size_t c = 0; c < m_Components.size(); ++c) order.push_back((int)c);
	for (size_t oi = 0; oi < order.size(); ++oi) BuildFrameAndData(order[oi], generated);
	for (size_t oi = 0; oi < order.size(); ++oi) BuildPrototypes(order[oi], generated);
	for (size_t oi = 0; oi < order.size(); ++oi) BuildFactory(order[oi], generated);
	for (size_t oi = 0; oi < order.size(); ++oi)
	{
		const Component& comp = m_Components[order[oi]];
		for (size_t mi = 0; mi < comp.members.size(); ++mi)
			BuildWrapper(comp.id, comp.members[mi], generated);
	}
	for (size_t oi = 0; oi < order.size(); ++oi) BuildStepFunction(order[oi], generated);

	TIntermAggregate* rootAgg = root->getAsAggregate();
	if (!rootAgg)
	{
		Fail(gNullSourceLoc, "unexpected shader root");
		return false;
	}
	RewriteEntry(rootAgg);

	// Register the support-library functions used by the generated machine code (the linker
	// cannot discover them inside raw text), so they are emitted with the shader.
	{
		std::set<TOperator> libOps;
		for (size_t c = 0; c < m_Compilers.size(); ++c)
		{
			if (!m_Compilers[c]) continue;
			const std::set<std::string>& h = m_Compilers[c]->getUsedHelpers();
			for (std::set<std::string>::const_iterator it = h.begin(); it != h.end(); ++it)
			{
				if (*it == "mod") libOps.insert(EOpMod);
				else if (*it == "round") libOps.insert(EOpRound);
				else if (*it == "trunc") libOps.insert(EOpTrunc);
				else if (*it == "log10") libOps.insert(EOpLog10);
				else if (*it == "saturate") libOps.insert(EOpSaturate);
			}
		}
		if (!libOps.empty())
		{
			TIntermAggregate* newEntry = rootAgg->getNodes().back()->getAsAggregate();
			if (newEntry && newEntry->getName() == "xlat_main")
				for (std::set<TOperator>::iterator it = libOps.begin(); it != libOps.end(); ++it)
					newEntry->addExtraLibFunction(*it);
		}
	}

	// Append generated code at global scope. It is emitted with the global declarations, i.e.
	// before the functions that reference it.
	rootAgg->getNodes().push_back(new TIntermRawCode(generated, gNullSourceLoc));

	// The lowered wrappers must be considered "called" so the linker emits them (they are
	// reachable from the entry and from recursive function bodies now).
	m_Changed = true;
	return true;
}

void Lowering::RewriteCallSites(TIntermNode* node)
{
	if (!node) return;
	if (node->getAsAggregate())
	{
		TIntermAggregate* agg = node->getAsAggregate();
		if (agg->getOp() == EOpFunctionCall)
		{
			FunctionInfo* callee = FindFunction(agg->getName().c_str());
			if (callee && m_IsComponent[callee->index])
			{
				agg->setName(MemberName(callee->index).c_str());
				agg->setPlainName(MemberName(callee->index).c_str());
			}
		}
		for (size_t i = 0; i < agg->getNodes().size(); ++i)
			RewriteCallSites(agg->getNodes()[i]);
		return;
	}
	if (node->getAsBinaryNode())
	{
		RewriteCallSites(node->getAsBinaryNode()->getLeft());
		RewriteCallSites(node->getAsBinaryNode()->getRight());
		return;
	}
	if (node->getAsUnaryNode()) { RewriteCallSites(node->getAsUnaryNode()->getOperand()); return; }
	if (node->getAsSelectionNode())
	{
		RewriteCallSites(node->getAsSelectionNode()->getCondition());
		RewriteCallSites(node->getAsSelectionNode()->getTrueBlock());
		RewriteCallSites(node->getAsSelectionNode()->getFalseBlock());
		return;
	}
	if (node->getAsLoop())
	{
		RewriteCallSites(node->getAsLoop()->getCondition());
		RewriteCallSites(node->getAsLoop()->getBody());
		RewriteCallSites(node->getAsLoop()->getExpression());
		return;
	}
	if (node->getAsBranch()) { RewriteCallSites(node->getAsBranch()->getExpression()); return; }
	if (node->getAsDeclaration()) { RewriteCallSites(node->getAsDeclaration()->getDeclaration()); return; }
}

// Rewrite every recursive function's body into a single call to its generated wrapper, so the
// original (now removed) recursive body is no longer required and the emitted GLSL function
// simply forwards. Such a forwarding function is a leaf in the user call graph.
void Lowering::RewriteEntry(TIntermAggregate* root)
{
	TNodeArray& nodes = root->getNodes();
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		TIntermAggregate* agg = nodes[i]->getAsAggregate();
		if (!agg || agg->getOp() != EOpFunction) continue;
		FunctionInfo* fi = FindFunction(agg->getName().c_str());
		if (!fi || !m_IsComponent[fi->index]) continue;

		std::stringstream ss;
		if (!fi->returnType.isVoid()) ss << "return ";
		ss << MemberName(fi->index) << "(";
		for (size_t p = 0; p < fi->params.size(); ++p)
		{
			if (p) ss << ", ";
			ss << SafeName(fi->params[p]->getSymbol().c_str());
		}
		ss << ")";

		TNodeArray& fnNodes = agg->getNodes();
		fnNodes.resize(1);   // keep EOpParameters only
		fnNodes.push_back(new TIntermRawCode(ss.str(), agg->getLine()));

	}

	// Wrap the entry point so an overflow forces the fixed color. The user entry is renamed
	// and a new xlat_main forwards to it, applying the overflow color on return.
	WrapEntry(root);
}

// Rename the user's entry function and synthesize a new xlat_main that calls it, replacing
// its result with the overflow color when the frame budget was exceeded. Both functions are
// plain AST functions (no raw text), so the linker sees a well-formed, acyclic call graph.
void Lowering::WrapEntry(TIntermAggregate* root)
{
	FunctionInfo* entry = &m_Functions[m_EntryIndex];
	TIntermAggregate* entryNode = entry->node;
	if (entry->returnType.isVoid()) return;

	std::string origName = "xlat_br_orig_entry";
	entryNode->setName(origName.c_str());
	entryNode->setPlainName(origName.c_str());

	// New xlat_main, same return type + semantic, same parameters called through.
	TIntermAggregate* newEntry = new TIntermAggregate(EOpFunction);
	newEntry->setLine(entryNode->getLine());
	newEntry->setType(entryNode->getType());
	newEntry->setSemantic(entryNode->getSemantic());
	newEntry->setName("xlat_main");
	newEntry->setPlainName("xlat_main");

	// Parameters aggregate: reuse the parameter symbols (ids/types).
	TIntermAggregate* params = new TIntermAggregate(EOpParameters);
	std::string callArgs;
	for (size_t p = 0; p < entry->params.size(); ++p)
	{
		TIntermSymbol* src = entry->params[p];
		TIntermSymbol* copy = new TIntermSymbol(src->getId(), src->getSymbol(), src->getInfo(), src->getType());
		params->getNodes().push_back(copy);
		if (p) callArgs += ", ";
		callArgs += std::string(src->getSymbol().c_str());
	}
	newEntry->getNodes().push_back(params);

	// Reset the per-fragment machine state before the entry runs, then forward and apply the
	// overflow color. The leading newline makes the emitter treat this as a statement block.
	std::stringstream body;
	body << "\n    xlat_br_depth = 0;\n    xlat_br_overflow = false;\n";
	body << "    return xlat_br_ret(" << origName << "(" << callArgs << "));";
	newEntry->getNodes().push_back(new TIntermRawCode(body.str(), entryNode->getLine()));

	// The raw body references these functions; tell the emitter so they are kept.
	newEntry->addExtraCalledFunction(origName.c_str());

	root->getNodes().push_back(newEntry);
	m_NeedsRetHelper = true;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Public entry
// ---------------------------------------------------------------------------------------------

bool LowerBoundedRecursion(HlslCrossCompiler* compiler, TIntermNode*& root, int maxDepth,
                           TInfoSink& infoSink, BoundedRecursionResult& result)
{
	result.lowered = false;
	if (!root) return true;
	if (maxDepth < 1 || maxDepth > 64)
	{
		infoSink.info.message(EPrefixError, "bounded recursion depth must be in [1,64]");
		return false;
	}

	Lowering lowering(compiler, infoSink, maxDepth);
	if (!lowering.run(root)) return false;
	result.lowered = lowering.Changed();
	result.usedUniforms = lowering.Uniforms();
	for (int i = 0; i < lowering.FunctionCount(); ++i)
	{
		if (lowering.IsComponent((int)i) && lowering.Reachable((int)i))
			result.loweredFunctions.insert(lowering.GetFunction((int)i).mangled);
	}
	return true;
}
