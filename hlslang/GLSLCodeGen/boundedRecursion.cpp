// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.

#include "boundedRecursion.h"

#include "hlslCrossCompiler.h"
#include "glslFunction.h"
#include "glslSymbol.h"
#include "glslCommon.h"

#include "../Include/InfoSink.h"
#include "../Include/intermediate.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <sstream>
#include <vector>

namespace BoundedRecursion
{

bool ValidMaxDepth(int maxDepth)
{
   return maxDepth >= 1 && maxDepth <= 64;
}

} // namespace BoundedRecursion

// ---------------------------------------------------------------------------
// Internal analysis and lowering engine
// ---------------------------------------------------------------------------

namespace
{

using namespace BoundedRecursion;

static std::string ToStd(const TString& s)
{
   return std::string(s.c_str());
}

static std::string TypeGlslName(EGlslSymbolType t)
{
   return std::string(getTypeString(t));
}

// Format a scalar/vector constant as GLSL source.
static std::string FormatConstant(TIntermConstant* c)
{
   EGlslSymbolType t = translateType(c->getTypePointer());
   unsigned count = (unsigned)c->getCount();
   std::ostringstream out;

   auto floatLit = [](float f) -> std::string {
      char tmp[64];
      std::snprintf(tmp, sizeof(tmp), "%.7g", f);
      char* dot = std::strchr(tmp, '.');
      char* e = std::strchr(tmp, 'e');
      char* E = std::strchr(tmp, 'E');
      if (!dot && !e && !E)
         std::strcat(tmp, ".0");
      return std::string(tmp);
   };

   if (count <= 1 || t == EgstFloat || t == EgstInt || t == EgstBool)
   {
      TBasicType bt = c->getBasicType();
      if (bt == EbtBool)
         return c->toBool(0) ? "true" : "false";
      if (bt == EbtInt)
         return std::to_string(c->toInt(0));
      return floatLit(c->toFloat(0));
   }

   // Vector constant (rare; normally constructors are used).
   int elems = getElements(t);
   out << TypeGlslName(t) << "(";
   for (int i = 0; i < elems; ++i)
   {
      if (i) out << ", ";
      unsigned idx = std::min<unsigned>(i, count - 1);
      TBasicType bt = c->getValue(idx).type;
      if (bt == EbtBool)
         out << (c->toBool(idx) ? "true" : "false");
      else if (bt == EbtInt)
         out << c->toInt(idx);
      else
         out << floatLit(c->toFloat(idx));
   }
   out << ")";
   return out.str();
}

struct FuncInfo
{
   std::string key;          // resolved mangled identity (aggregate getName)
   std::string plain;         // source/GLSL plain name
   TIntermAggregate* def;    // EOpFunction node (valid while AST alive)
   EGlslSymbolType ret;
   TSourceLoc loc;
   std::vector<TIntermSymbol*> params;
};

struct Analysis
{
   std::vector<FuncInfo> funcs;
   std::map<std::string, int> indexByKey;
   std::vector<std::vector<int> > edges;   // callee func indices per func
   int entry;                               // xlat_main index, -1 if absent
};

static void CollectFunctions(TIntermNode* root, Analysis& a)
{
   TIntermAggregate* rootAgg = root ? root->getAsAggregate() : 0;

   std::vector<TIntermAggregate*> defs;
   if (rootAgg && rootAgg->getOp() == EOpFunction)
      defs.push_back(rootAgg);
   else if (rootAgg)
   {
      const TNodeArray& nodes = rootAgg->getNodes();
      for (size_t i = 0; i < nodes.size(); ++i)
      {
         TIntermAggregate* ag = nodes[i] ? nodes[i]->getAsAggregate() : 0;
         if (ag && ag->getOp() == EOpFunction)
            defs.push_back(ag);
      }
   }

   for (size_t d = 0; d < defs.size(); ++d)
   {
      TIntermAggregate* ag = defs[d];
      FuncInfo f;
      f.key = ToStd(ag->getName());
      f.plain = ToStd(ag->getPlainName());
      f.def = ag;
      f.ret = translateType(ag->getTypePointer());
      f.loc = ag->getLine();

      if (ag->getNodes().size() >= 1)
      {
         TIntermAggregate* paramsAgg = ag->getNodes()[0] ? ag->getNodes()[0]->getAsAggregate() : 0;
         if (paramsAgg && paramsAgg->getOp() == EOpParameters)
         {
            const TNodeArray& pn = paramsAgg->getNodes();
            for (size_t i = 0; i < pn.size(); ++i)
            {
               TIntermSymbol* sym = pn[i] ? pn[i]->getAsSymbolNode() : 0;
               if (sym)
                  f.params.push_back(sym);
            }
         }
      }

      int idx = (int)a.funcs.size();
      a.indexByKey[f.key] = idx;
      if (f.plain == "xlat_main")
         a.entry = idx;
      a.funcs.push_back(f);
   }

   a.edges.assign(a.funcs.size(), std::vector<int>());

   // Collect resolved user-function call edges from every definition body.
   for (size_t fi = 0; fi < a.funcs.size(); ++fi)
   {
      struct CallWalker
      {
         const Analysis& a;
         std::vector<int>& out;
         void walk(TIntermNode* n)
         {
            if (!n) return;
            if (TIntermAggregate* ag = n->getAsAggregate())
            {
               if (ag->getOp() == EOpFunctionCall)
               {
                  std::string k = ToStd(ag->getName());
                  std::map<std::string,int>::const_iterator it = a.indexByKey.find(k);
                  if (it != a.indexByKey.end())
                     out.push_back(it->second);
               }
            }
            // Recurse through all node kinds generically via their children.
            if (TIntermAggregate* ag = n->getAsAggregate())
            {
               const TNodeArray& ns = ag->getNodes();
               for (size_t i = 0; i < ns.size(); ++i) walk(ns[i]);
            }
            else if (TIntermBinary* b = n->getAsBinaryNode())
            {
               walk(b->getLeft()); walk(b->getRight());
            }
            else if (dynamic_cast<TIntermUnary*>(n))
            {
               walk(static_cast<TIntermUnary*>(n)->getOperand());
            }
            else if (TIntermSelection* s = n->getAsSelectionNode())
            {
               walk(s->getCondition()); walk(s->getTrueBlock()); walk(s->getFalseBlock());
            }
            else if (dynamic_cast<TIntermLoop*>(n))
            {
               TIntermLoop* l = static_cast<TIntermLoop*>(n);
               walk(l->getCondition()); walk(l->getBody()); walk(l->getExpression());
            }
            else if (dynamic_cast<TIntermBranch*>(n))
            {
               walk(static_cast<TIntermBranch*>(n)->getExpression());
            }
            else if (TIntermDeclaration* d = n->getAsDeclaration())
            {
               walk(d->getDeclaration());
            }
         }
      };
      CallWalker w{ a, a.edges[fi] };
      TIntermAggregate* def = a.funcs[fi].def;
      for (size_t i = 1; i < def->getNodes().size(); ++i)
         w.walk(def->getNodes()[i]);
   }
}

static std::string DescribeCycle(const Analysis& a, const std::vector<int>& cycle)
{
   std::ostringstream os;
   os << "recursive call cycle detected: ";
   for (size_t i = 0; i < cycle.size(); ++i)
   {
      if (i) os << " -> ";
      os << a.funcs[cycle[i]].plain;
   }
   os << " (use Hlsl2Glsl_ParseBoundedRecursion for bounded iterative lowering)";
   return os.str();
}

// DFS from the entry; returns a cycle node chain (indices) if a reachable
// back-edge is found.
static bool FindCycleFromEntry(const Analysis& a, std::vector<int>& cycleOut)
{
   if (a.entry < 0) return false;
   std::vector<int> color(a.funcs.size(), 0); // 0 unvisited, 1 on stack, 2 done
   std::vector<int> stack;

   struct Dfs
   {
      const Analysis& a;
      std::vector<int>& color;
      std::vector<int>& stack;
      std::vector<int>& cycleOut;
      bool found;

      void visit(int v)
      {
         if (found) return;
         color[v] = 1;
         stack.push_back(v);
         const std::vector<int>& es = a.edges[v];
         for (size_t i = 0; i < es.size(); ++i)
         {
            int w = es[i];
            if (color[w] == 0)
               visit(w);
            else if (color[w] == 1)
            {
               std::vector<int>::iterator it = std::find(stack.begin(), stack.end(), w);
               if (it != stack.end())
               {
                  cycleOut.assign(it, stack.end());
                  cycleOut.push_back(w);
                  found = true;
                  return;
               }
            }
            if (found) return;
         }
         stack.pop_back();
         color[v] = 2;
      }
   };

   Dfs d{ a, color, stack, cycleOut, false };
   d.visit(a.entry);
   return d.found;
}

// Returns a human readable cycle description when the entry reaches a
// recursive call; "" for an acyclic shader.
static std::string ComputeReachableCycleDescription(TIntermNode* root)
{
   Analysis a;
   CollectFunctions(root, a);
   std::vector<int> cycle;
   if (FindCycleFromEntry(a, cycle))
      return DescribeCycle(a, cycle);
   return std::string();
}

// SCC decomposition (Kosaraju).
struct SccResult
{
   std::vector<int> compOf;          // func index -> component id
   std::vector<std::vector<int> > comps;
};

static SccResult ComputeSccs(const Analysis& a)
{
   int n = (int)a.funcs.size();
   SccResult r;
   r.compOf.assign(n, -1);

   std::vector<std::vector<int> > radj(n);
   for (int v = 0; v < n; ++v)
      for (size_t i = 0; i < a.edges[v].size(); ++i)
         radj[a.edges[v][i]].push_back(v);

   std::vector<int> order;
   std::vector<char> vis(n, 0);
   struct Dfs1
   {
      const std::vector<std::vector<int> >& g;
      std::vector<char>& vis;
      std::vector<int>& order;
      void go(int v)
      {
         vis[v] = 1;
         for (size_t i = 0; i < g[v].size(); ++i)
            if (!vis[g[v][i]]) go(g[v][i]);
         order.push_back(v);
      }
   };
   Dfs1 d1{ a.edges, vis, order };
   for (int v = 0; v < n; ++v) if (!vis[v]) d1.go(v);

   std::vector<char> vis2(n, 0);
   struct Dfs2
   {
      const std::vector<std::vector<int> >& g;
      std::vector<char>& vis;
      std::vector<std::vector<int> >& comps;
      std::vector<int>& compOf;
      int cid;
      void go(int v)
      {
         vis[v] = 1;
         compOf[v] = cid;
         comps[cid].push_back(v);
         for (size_t i = 0; i < g[v].size(); ++i)
            if (!vis[g[v][i]]) go(g[v][i]);
      }
   };
   std::vector<std::vector<int> > comps;
   Dfs2 d2{ radj, vis2, comps, r.compOf, 0 };
   for (int i = (int)order.size() - 1; i >= 0; --i)
   {
      int v = order[i];
      if (!vis2[v])
      {
         comps.push_back(std::vector<int>());
         d2.cid = (int)comps.size() - 1;
         d2.go(v);
      }
   }
   r.comps = comps;
   return r;
}

// ---------------------------------------------------------------------------
// Per-component state-machine generator
// ---------------------------------------------------------------------------

struct TrampolineSpec
{
   std::string name;
   EGlslSymbolType ret;
   std::vector<std::pair<std::string, EGlslSymbolType> > params;
   std::string body;        // statements for the GlslFunction stream
   std::vector<std::string> linkDeps; // mangled ids / trampoline names to link
};

struct ComponentPlan
{
   int ci;
   std::vector<int> members;          // func indices, sorted
   std::string structName;
   std::string stackName;
   std::string spName;
   std::string runName;
   std::string chunk;                 // struct + stack + run function
   std::vector<TrampolineSpec> tramps;
   std::set<int> uniformIds;
};

static const char* kSwizChars = "xyzw";

class ComponentEmitter
{
public:
   ComponentEmitter(const Analysis& a, int ci, const std::vector<int>& members, int maxDepth)
   : A(a), ci(ci), members(members), maxDepth(maxDepth), tempSeq(0), localSeq(0), idSeq(0),
     cur(-1), curRet(EgstVoid), curMember(-1)
   {
      structName = "brFr" + std::to_string(ci);
      stackName = "brStk" + std::to_string(ci);
      spName = "brSp" + std::to_string(ci);
      runName = "br_rc" + std::to_string(ci) + "_run";
      trampPrefix = "br_rc" + std::to_string(ci) + "_fn";

      // Fixed frame slots: program counter and per-type return values.
      addField("_pc", EgstInt);
      addField("_rvf", EgstFloat);
      addField("_rv2", EgstFloat2);
      addField("_rv3", EgstFloat3);
      addField("_rv4", EgstFloat4);
      addField("_rvi", EgstInt);
      addField("_rvb", EgstBool);
   }

   bool failed() const { return !errorMsg.empty(); }
   const std::string& error() const { return errorMsg; }
   TSourceLoc errorLoc() const { return errLoc; }

   void fail(const char* msg, TSourceLoc loc)
   {
      if (errorMsg.empty())
      {
         errorMsg = msg;
         errLoc = loc;
      }
   }

   std::string trampName(int mi) const { return trampPrefix + std::to_string(mi); }

   void addField(const std::string& name, EGlslSymbolType t)
   {
      fields.push_back(Field{ name, t });
   }

   // ---- block/emit plumbing ----
   int reserveId() { return idSeq++; }
   void openBlock(int id)
   {
      Block b; b.id = id;
      blocks.push_back(b);
      cur = (int)blocks.size() - 1;
   }
   void line(const std::string& s) { blocks[cur].code += "    " + s + "\n"; }
   void raw(const std::string& s) { blocks[cur].code += s; }

   std::string topFrame() const { return stackName + "[" + spName + "-1]"; }
   std::string pcLvalue() { return topFrame() + "._pc"; }

   std::string allocTemp(EGlslSymbolType t)
   {
      std::string n = "_t" + std::to_string(tempSeq++);
      addField(n, t);
      return topFrame() + "." + n;
   }

   std::string rvField(EGlslSymbolType t) const
   {
      switch (t)
      {
      case EgstFloat:  return "_rvf";
      case EgstFloat2: return "_rv2";
      case EgstFloat3: return "_rv3";
      case EgstFloat4: return "_rv4";
      case EgstInt:    return "_rvi";
      case EgstBool:   return "_rvb";
      default:         return "";
      }
   }

   std::string zeroLiteral(EGlslSymbolType t) const
   {
      switch (t)
      {
      case EgstBool:   return "false";
      case EgstInt:    return "0";
      case EgstFloat:  return "0.0";
      case EgstFloat2: return "vec2(0.0)";
      case EgstFloat3: return "vec3(0.0)";
      case EgstFloat4: return "vec4(0.0)";
      default:         return "0.0";
      }
   }

   void jumpTo(int id)
   {
      line(pcLvalue() + " = " + std::to_string(id) + ";");
      line("continue;");
   }

   // ---- type/support validation ----
   void checkSupportedType(const TType* t, TSourceLoc loc)
   {
      if (!t) { fail("internal error: missing type", loc); return; }
      if (t->isArray()) { fail("arrays are not supported inside bounded recursive functions", loc); return; }
      if (t->isMatrix()) { fail("matrices are not supported inside bounded recursive functions", loc); return; }
      if (t->getBasicType() == EbtStruct) { fail("structs are not supported inside bounded recursive functions", loc); return; }
      if (t->getBasicType() == EbtSamplerGeneric ||
          t->getBasicType() == EbtSampler1D || t->getBasicType() == EbtSampler2D ||
          t->getBasicType() == EbtSampler3D || t->getBasicType() == EbtSamplerCube ||
          t->getBasicType() == EbtSamplerRect || t->getBasicType() == EbtSampler2DArray)
      {
         fail("textures/samplers are not supported inside bounded recursive functions", loc);
         return;
      }
      TQualifier q = t->getQualifier();
      if (q == EvqOut || q == EvqInOut)
         fail("out/inout parameters are not supported inside bounded recursive functions", loc);
   }

   // ---- entry point: compile every member and assemble chunk + tramps ----
   bool build(ComponentPlan& plan)
   {
      plan.ci = ci;
      plan.members = members;
      plan.structName = structName;
      plan.stackName = stackName;
      plan.spName = spName;
      plan.runName = runName;

      // Reserve every member's entry block id up front: an earlier member's
      // body may call a later member of the same SCC, and its push sequence
      // needs the callee entry id while its block text is being generated.
      memberEntryId.assign(members.size(), 0);
      for (size_t mi = 0; mi < members.size(); ++mi)
         memberEntryId[mi] = reserveId();

      for (size_t mi = 0; mi < members.size(); ++mi)
      {
         if (failed()) break;
         compileMember((int)mi, members[mi]);
      }
      if (failed()) return false;

      // Assemble frame struct.
      std::ostringstream ch;
      ch << "struct " << structName << " {\n";
      for (size_t i = 0; i < fields.size(); ++i)
         ch << "    " << TypeGlslName(fields[i].type) << " " << fields[i].name << ";\n";
      ch << "};\n";
      ch << structName << " " << stackName << "[" << maxDepth << "];\n";
      ch << "int " << spName << ";\n\n";

      // Dispatcher loop: one branch per basic block / continuation state.
      // An if/else-if chain (rather than a switch) stays valid on the oldest
      // GLSL 1.20 drivers targeted by this mode.  Every block already ends in
      // a pc transition + continue/return; the trailing continue is a guaranteed
      // no-fallthrough safety net (unreachable after a terminator).
      ch << "void " << runName << "() {\n";
      ch << "    while (true) {\n";
      ch << "        if (br_overflow) { return; }\n";
      for (size_t i = 0; i < blocks.size(); ++i)
      {
         ch << "        " << (i == 0 ? "if" : "else if")
            << " (" << topFrame() << "._pc == " << blocks[i].id << ") {\n";
         ch << blocks[i].code;
         ch << "            continue;\n";
         ch << "        }\n";
      }
      ch << "    }\n";
      ch << "}\n\n";
      plan.chunk = ch.str();

      // Trampolines (one per member) with their setup body.
      for (size_t mi = 0; mi < members.size(); ++mi)
      {
         int fi = members[mi];
         const FuncInfo& f = A.funcs[fi];
         TrampolineSpec ts;
         ts.name = trampName((int)mi);
         ts.ret = f.ret;
         std::ostringstream body;

         for (size_t k = 0; k < f.params.size(); ++k)
         {
            EGlslSymbolType pt = translateType(f.params[k]->getTypePointer());
            ts.params.push_back(std::make_pair("pa" + std::to_string(k), pt));
         }

         body << "    if (br_overflow) { return " << zeroLiteral(f.ret) << "; }\n";
         body << "    if (br_depth >= " << maxDepth << ") { br_overflow = true; }\n";
         body << "    if (br_overflow) { return " << zeroLiteral(f.ret) << "; }\n";
         body << "    " << stackName << "[0]._pc = " << memberEntryId[(int)mi] << ";\n";
         for (size_t k = 0; k < f.params.size(); ++k)
         {
            std::string pf = "_p" + std::to_string(mi) + "_" + std::to_string(k);
            body << "    " << stackName << "[0]." << pf << " = pa" << k << ";\n";
         }
         body << "    " << spName << " = 1;\n";
         body << "    br_depth = br_depth + 1;\n";
         body << "    " << runName << "();\n";
         if (f.ret != EgstVoid)
            body << "    return " << stackName << "[0]." << rvField(f.ret) << ";\n";
         ts.body = body.str();
         ts.linkDeps.assign(trampDeps.begin(), trampDeps.end());
         plan.tramps.push_back(ts);
      }

      plan.uniformIds = uniformIds;
      return true;
   }

   const std::set<std::string>& helperKeysUsed() const { return helperKeys; }

private:
   struct Field { std::string name; EGlslSymbolType type; };
   struct Block { int id; std::string code; };
   struct LoopCtx { int continueTarget; int exitId; };

   const Analysis& A;
   int ci;
   std::vector<int> members;
   int maxDepth;
   std::string structName, stackName, spName, runName, trampPrefix;

   std::vector<Field> fields;
   std::map<int, std::string> symField;
   int tempSeq;
   int localSeq;
   int idSeq;
   std::vector<Block> blocks;
   int cur;
   std::vector<LoopCtx> loops;

   std::string errorMsg;
   TSourceLoc errLoc;

   EGlslSymbolType curRet;
   int curMember;
   std::vector<int> memberEntryId;

   std::set<std::string> helperKeys;   // mangled keys of ordinary helpers called
   std::set<std::string> trampDeps;    // linker dependency names for tramps
   std::set<int> uniformIds;

   // ---- member compilation ----
   void compileMember(int mi, int funcIdx)
   {
      const FuncInfo& f = A.funcs[funcIdx];
      curMember = mi;
      curRet = f.ret;
      symField.clear();
      localSeq = 0;
      // tempSeq and idSeq are component-global: frame field and block ids
      // must be unique across all members sharing one dispatcher switch.

      for (size_t k = 0; k < f.params.size(); ++k)
      {
         TIntermSymbol* p = f.params[k];
         checkSupportedType(p->getTypePointer(), p->getLine());
         if (failed()) return;
         std::string fn = "_p" + std::to_string(mi) + "_" + std::to_string(k);
         addField(fn, translateType(p->getTypePointer()));
         symField[p->getId()] = fn;
      }

      int entryId = memberEntryId[mi];
      openBlock(entryId);

      TIntermNode* body = 0;
      if (f.def->getNodes().size() >= 2)
         body = f.def->getNodes()[1];
      compileStmt(body);
      if (failed()) return;

      // Defensive fall-through return (valid sources always return on all
      // paths for non-void functions; this only keeps the state machine total).
      emitReturnProtocol(true);
   }

   // ---- statements ----
   void compileStmt(TIntermNode* n)
   {
      if (!n || failed()) return;

      if (TIntermAggregate* ag = n->getAsAggregate())
      {
         if (ag->getOp() == EOpSequence)
         {
            const TNodeArray& ns = ag->getNodes();
            for (size_t i = 0; i < ns.size(); ++i)
               compileStmt(ns[i]);
            return;
         }
         // Expression-shaped aggregate (call/constructor) used as a statement.
         std::string dst;
         if (ag->getOp() == EOpFunctionCall)
         {
            EGlslSymbolType rt = translateType(ag->getTypePointer());
            if (rt != EgstVoid) dst = allocTemp(rt);
         }
         else
            dst = allocTemp(translateType(ag->getTypePointer()));
         compileExpr(ag, dst);
         return;
      }

      if (TIntermDeclaration* d = n->getAsDeclaration())
      {
         compileDecl(d);
         return;
      }
      if (dynamic_cast<TIntermLoop*>(n))
      {
         compileLoop(static_cast<TIntermLoop*>(n));
         return;
      }
      if (dynamic_cast<TIntermBranch*>(n))
      {
         compileBranch(static_cast<TIntermBranch*>(n));
         return;
      }
      if (TIntermSelection* s = n->getAsSelectionNode())
      {
         if (s->getBasicType() == EbtVoid)
            compileIf(s);
         else
         {
            std::string dst = allocTemp(translateType(s->getTypePointer()));
            compileTernary(s, dst);
         }
         return;
      }
      if (TIntermBinary* b = n->getAsBinaryNode())
      {
         if (isAssignOp(b->getOp()))
            compileAssignment(b);
         else
         {
            std::string dst = allocTemp(translateType(b->getTypePointer()));
            compileBinary(b, dst);
         }
         return;
      }
      if (TIntermUnary* u = dynamic_cast<TIntermUnary*>(n))
      {
         if (u->getOp() == EOpPostIncrement || u->getOp() == EOpPostDecrement ||
             u->getOp() == EOpPreIncrement || u->getOp() == EOpPreDecrement)
         {
            std::string dst = allocTemp(translateType(u->getTypePointer()));
            compileIncrement(u, dst);
         }
         else
         {
            std::string dst = allocTemp(translateType(u->getTypePointer()));
            compileUnary(u, dst);
         }
         return;
      }
      if (TIntermSymbol* s = n->getAsSymbolNode())
      {
         std::string dst = allocTemp(translateType(s->getTypePointer()));
         compileSymbol(s, dst);
         return;
      }
      if (TIntermConstant* c = n->getAsConstant())
      {
         std::string dst = allocTemp(translateType(c->getTypePointer()));
         line(dst + " = " + FormatConstant(c) + ";");
         return;
      }

      fail("unsupported statement in bounded recursive function", n->getLine());
   }

   static bool isAssignOp(TOperator op)
   {
      return op == EOpAssign || op == EOpAddAssign || op == EOpSubAssign ||
             op == EOpMulAssign || op == EOpDivAssign || op == EOpModAssign ||
             op == EOpAndAssign || op == EOpInclusiveOrAssign || op == EOpExclusiveOrAssign ||
             op == EOpLeftShiftAssign || op == EOpRightShiftAssign ||
             op == EOpVectorTimesScalarAssign || op == EOpMatrixTimesScalarAssign ||
             op == EOpVectorTimesMatrixAssign || op == EOpMatrixTimesMatrixAssign;
   }

   void compileDecl(TIntermDeclaration* d)
   {
      TSourceLoc loc = d->getLine();
      checkSupportedType(d->getTypePointer(), loc);
      if (failed()) return;

      TIntermTyped* decl = d->getDeclaration();
      TIntermSymbol* sym = 0;
      TIntermTyped* init = 0;
      if (TIntermBinary* asg = decl ? decl->getAsBinaryNode() : 0)
      {
         if (asg->getOp() != EOpAssign)
         {
            fail("unsupported declaration form", loc);
            return;
         }
         sym = asg->getLeft() ? asg->getLeft()->getAsSymbolNode() : 0;
         init = asg->getRight();
      }
      else if (decl)
      {
         sym = decl->getAsSymbolNode();
      }
      if (!sym)
      {
         fail("unsupported local declaration", loc);
         return;
      }

      EGlslSymbolType et = translateType(sym->getTypePointer());
      std::string fn = "_l" + std::to_string(curMember) + "_" + std::to_string(localSeq++);
      addField(fn, et);
      symField[sym->getId()] = fn;

      if (init)
         compileExpr(init, topFrame() + "." + fn);
   }

   // Return protocol.  When `forceInitial` is true (defensive fall-through at
   // function end) the frame is treated as the component's initial frame.
   void emitReturnProtocol(bool forceInitial)
   {
      std::string sp = spName;
      line("if (" + sp + " <= 1) {");
      line("    " + sp + " = 0;");
      line("    br_depth = br_depth - 1;");
      line("    return;");
      line("}");
      line(sp + " = " + sp + " - 1;");
      line("br_depth = br_depth - 1;");
      line("continue;");
      (void)forceInitial;
   }

   void compileBranch(TIntermBranch* b)
   {
      TOperator op = b->getFlowOp();
      TSourceLoc loc = b->getLine();
      if (op == EOpKill)
      {
         fail("discard is not supported inside bounded recursive functions", loc);
         return;
      }
      if (op == EOpBreak)
      {
         if (loops.empty()) { fail("break outside loop", loc); return; }
         jumpTo(loops.back().exitId);
         return;
      }
      if (op == EOpContinue)
      {
         if (loops.empty()) { fail("continue outside loop", loc); return; }
         jumpTo(loops.back().continueTarget);
         return;
      }
      if (op == EOpReturn)
      {
         TIntermTyped* e = b->getExpression();
         if (curRet != EgstVoid && e)
         {
            std::string dst = topFrame() + "." + rvField(curRet);
            compileExpr(e, dst);
         }
         else if (curRet != EgstVoid && !e)
         {
            fail("return value missing", loc);
            return;
         }
         emitReturnProtocol(false);
         return;
      }
      fail("unsupported branch statement", loc);
   }

   void compileIf(TIntermSelection* s)
   {
      int thenId = reserveId();
      int elseId = s->getFalseBlock() ? reserveId() : -1;
      int joinId = reserveId();

      std::string ct = allocTemp(EgstBool);
      compileExpr(s->getCondition(), ct);
      if (failed()) return;

      line("if (" + ct + ") { " + pcLvalue() + " = " + std::to_string(thenId) + "; }"
           " else { " + pcLvalue() + " = " + std::to_string(elseId >= 0 ? elseId : joinId) + "; }");
      line("continue;");

      openBlock(thenId);
      compileStmt(s->getTrueBlock());
      if (!failed()) jumpTo(joinId);

      if (elseId >= 0)
      {
         openBlock(elseId);
         compileStmt(s->getFalseBlock());
         if (!failed()) jumpTo(joinId);
      }
      openBlock(joinId);
   }

   void compileTernary(TIntermSelection* s, const std::string& dst)
   {
      int thenId = reserveId();
      int elseId = reserveId();
      int joinId = reserveId();
      std::string ct = allocTemp(EgstBool);
      compileExpr(s->getCondition(), ct);
      if (failed()) return;
      line("if (" + ct + ") { " + pcLvalue() + " = " + std::to_string(thenId) + "; }"
           " else { " + pcLvalue() + " = " + std::to_string(elseId) + "; }");
      line("continue;");

      openBlock(thenId);
      compileExpr(s->getTrueBlock(), dst);
      if (!failed()) jumpTo(joinId);

      openBlock(elseId);
      compileExpr(s->getFalseBlock(), dst);
      if (!failed()) jumpTo(joinId);

      openBlock(joinId);
   }

   void compileLoop(TIntermLoop* l)
   {
      TLoopType lt = l->getType();
      int condId = reserveId();
      int bodyId = reserveId();
      int incId = reserveId();
      int exitId = reserveId();

      LoopCtx ctx;
      ctx.exitId = exitId;
      ctx.continueTarget = (lt == ELoopFor) ? incId : condId;
      loops.push_back(ctx);

      if (lt == ELoopDoWhile)
      {
         jumpTo(bodyId);
         openBlock(bodyId);
         compileStmt(l->getBody());
         if (failed()) { loops.pop_back(); return; }
         jumpTo(condId);
         openBlock(condId);
         compileCondBranch(l->getCondition(), bodyId, exitId);
         openBlock(exitId);
         loops.pop_back();
         return;
      }

      // while / for: condition first (for-init is emitted by the wrapping
      // sequence before this loop node).
      jumpTo(condId);
      openBlock(condId);
      if (l->getCondition())
         compileCondBranch(l->getCondition(), bodyId, exitId);
      else
      {
         line(pcLvalue() + " = " + std::to_string(bodyId) + ";");
         line("continue;");
      }

      openBlock(bodyId);
      compileStmt(l->getBody());
      if (failed()) { loops.pop_back(); return; }
      jumpTo(incId);

      openBlock(incId);
      if (lt == ELoopFor && l->getExpression())
         compileStmt(l->getExpression());
      if (failed()) { loops.pop_back(); return; }
      jumpTo(condId);

      openBlock(exitId);
      loops.pop_back();
   }

   void compileCondBranch(TIntermTyped* cond, int trueId, int falseId)
   {
      std::string ct = allocTemp(EgstBool);
      compileExpr(cond, ct);
      if (failed()) return;
      line("if (" + ct + ") { " + pcLvalue() + " = " + std::to_string(trueId) + "; }"
           " else { " + pcLvalue() + " = " + std::to_string(falseId) + "; }");
      line("continue;");
   }

   // ---- expressions ----
   void compileExpr(TIntermNode* n, const std::string& dst)
   {
      if (!n || failed()) return;

      if (TIntermConstant* c = n->getAsConstant())
      {
         if (!dst.empty()) line(dst + " = " + FormatConstant(c) + ";");
         return;
      }
      if (TIntermSymbol* s = n->getAsSymbolNode())
      {
         compileSymbol(s, dst);
         return;
      }
      if (TIntermSelection* s = n->getAsSelectionNode())
      {
         compileTernary(s, dst);
         return;
      }
      if (TIntermBinary* b = n->getAsBinaryNode())
      {
         if (isAssignOp(b->getOp()))
            compileAssignment(b);
         else
            compileBinary(b, dst);
         return;
      }
      if (TIntermUnary* u = dynamic_cast<TIntermUnary*>(n))
      {
         compileUnary(u, dst);
         return;
      }
      if (TIntermAggregate* ag = n->getAsAggregate())
      {
         compileAggregate(ag, dst);
         return;
      }
      fail("unsupported expression in bounded recursive function", n->getLine());
   }

   void compileSymbol(TIntermSymbol* s, const std::string& dst)
   {
      int id = s->getId();
      std::map<int,std::string>::iterator it = symField.find(id);
      if (it != symField.end())
      {
         if (!dst.empty()) line(dst + " = " + topFrame() + "." + it->second + ";");
         return;
      }
      TQualifier q = s->getQualifier();
      if (q == EvqUniform)
      {
         uniformIds.insert(id);
         if (!dst.empty()) line(dst + " = " + s->getSymbol().c_str() + ";");
         return;
      }
      if (q == EvqConst)
      {
         if (!dst.empty()) line(dst + " = " + s->getSymbol().c_str() + ";");
         return;
      }
      if (s->isGlobal() || q == EvqMutableUniform || q == EvqGlobal)
      {
         fail("mutable/writable global variables are not supported inside recursive functions", s->getLine());
         return;
      }
      fail("unresolved local symbol in bounded recursive function", s->getLine());
   }

   // Resolve an lvalue node to a GLSL lvalue string rooted at the current
   // frame (or a read-only global).  Used by assignments and increments.
   std::string lvalueOf(TIntermNode* n, bool& frameRooted)
   {
      frameRooted = false;
      if (TIntermSymbol* s = n->getAsSymbolNode())
      {
         std::map<int,std::string>::iterator it = symField.find(s->getId());
         if (it != symField.end())
         {
            frameRooted = true;
            return topFrame() + "." + it->second;
         }
         if (s->getQualifier() == EvqUniform || s->getQualifier() == EvqConst)
            return std::string(s->getSymbol().c_str());
         fail("assignment to unsupported/global lvalue in recursive function", s->getLine());
         return "";
      }
      if (TIntermBinary* b = n->getAsBinaryNode())
      {
         TOperator op = b->getOp();
         if (op == EOpVectorSwizzle || op == EOpIndexDirect)
         {
            // Swizzle/component write: handled by the caller via lowerSwizzleAssign.
            return "";
         }
      }
      fail("unsupported assignment lvalue in recursive function", n->getLine());
      return "";
   }

   void compileAssignment(TIntermBinary* b)
   {
      TOperator op = b->getOp();
      TIntermTyped* lhs = b->getLeft();
      TIntermTyped* rhs = b->getRight();
      TSourceLoc loc = b->getLine();

      // Swizzle / vector component assignment: evaluate RHS once into a temp,
      // then write components explicitly (valid GLSL and trivial to execute).
      TIntermBinary* lb = lhs ? lhs->getAsBinaryNode() : 0;
      if (lb && (lb->getOp() == EOpVectorSwizzle || lb->getOp() == EOpIndexDirect) &&
          lhs->getTypePointer() && lhs->getTypePointer()->isVector())
      {
         std::vector<int> idx;
         if (!extractSwizzleIndices(lb->getRight(), idx, loc)) return;
         EGlslSymbolType rt = translateType(rhs->getTypePointer());
         std::string rv = allocTemp(rt);
         compileExpr(rhs, rv);
         if (failed()) return;
         // Receiver lvalue (a frame vector field or global vector).
         bool frameRooted = false;
         std::string recv = lvalueOf(lb->getLeft(), frameRooted);
         if (failed()) return;
         if (op != EOpAssign)
         {
            // compound swizzle assignment: read-modify-write per component
            for (size_t i = 0; i < idx.size(); ++i)
            {
               char c = kSwizChars[idx[i]];
               std::string oldv = recv + "." + c;
               std::string newv;
               if (op == EOpAddAssign) newv = "(" + oldv + " + " + rv + "." + kSwizChars[i] + ")";
               else if (op == EOpSubAssign) newv = "(" + oldv + " - " + rv + "." + kSwizChars[i] + ")";
               else if (op == EOpMulAssign) newv = "(" + oldv + " * " + rv + "." + kSwizChars[i] + ")";
               else if (op == EOpDivAssign) newv = "(" + oldv + " / " + rv + "." + kSwizChars[i] + ")";
               else { fail("unsupported compound swizzle assignment", loc); return; }
               line(recv + "." + c + " = " + newv + ";");
            }
         }
         else
         {
            for (size_t i = 0; i < idx.size(); ++i)
               line(recv + "." + kSwizChars[idx[i]] + " = " + rv + "." + kSwizChars[i] + ";");
         }
         return;
      }

      bool frameRooted = false;
      std::string lv = lvalueOf(lhs, frameRooted);
      if (failed()) return;

      if (op == EOpAssign)
      {
         compileExpr(rhs, lv);
         return;
      }

      // Compound assignment: RHS into temp, then lv = lv OP rhs.
      EGlslSymbolType rt = translateType(rhs->getTypePointer());
      std::string rv = allocTemp(rt);
      compileExpr(rhs, rv);
      if (failed()) return;
      const char* opStr = compoundOpText(op);
      if (!opStr) { fail("unsupported compound assignment operator", loc); return; }
      line(lv + " = (" + lv + " " + opStr + " " + rv + ");");
   }

   static const char* compoundOpText(TOperator op)
   {
      switch (op)
      {
      case EOpAddAssign: return "+";
      case EOpSubAssign: return "-";
      case EOpMulAssign:
      case EOpVectorTimesScalarAssign:
      case EOpMatrixTimesScalarAssign:
         return "*";
      case EOpDivAssign: return "/";
      case EOpModAssign: return "%";
      default: return 0;
      }
   }

   bool extractSwizzleIndices(TIntermNode* right, std::vector<int>& out, TSourceLoc loc)
   {
      if (TIntermConstant* c = right ? right->getAsConstant() : 0)
      {
         out.push_back(c->toInt(0));
         return true;
      }
      if (TIntermAggregate* ag = right ? right->getAsAggregate() : 0)
      {
         if (ag->getOp() == EOpSequence)
         {
            const TNodeArray& ns = ag->getNodes();
            for (size_t i = 0; i < ns.size(); ++i)
            {
               TIntermConstant* c = ns[i] ? ns[i]->getAsConstant() : 0;
               if (!c) { fail("invalid swizzle indices", loc); return false; }
               out.push_back(c->toInt(0));
            }
            return true;
         }
      }
      fail("invalid swizzle node", loc);
      return false;
   }

   void compileIncrement(TIntermUnary* u, const std::string& dst)
   {
      TIntermTyped* op = u->getOperand();
      TSourceLoc loc = u->getLine();
      bool frameRooted = false;
      std::string lv = lvalueOf(op, frameRooted);
      if (failed()) return;
      bool pre = (u->getOp() == EOpPreIncrement || u->getOp() == EOpPreDecrement);
      bool inc = (u->getOp() == EOpPreIncrement || u->getOp() == EOpPostIncrement);
      std::string delta = inc ? "1" : "-1";

      if (pre)
      {
         line(lv + " = (" + lv + " + (" + delta + "));");
         if (!dst.empty()) line(dst + " = " + lv + ";");
      }
      else
      {
         if (!dst.empty()) line(dst + " = " + lv + ";");
         line(lv + " = (" + lv + " + (" + delta + "));");
      }
   }

   void compileUnary(TIntermUnary* u, const std::string& dst)
   {
      TOperator op = u->getOp();
      TSourceLoc loc = u->getLine();
      EGlslSymbolType ut = translateType(u->getTypePointer());

      if (op == EOpNegative)
      {
         std::string a = allocTemp(translateType(u->getOperand()->getTypePointer()));
         compileExpr(u->getOperand(), a);
         if (failed()) return;
         line(dst + " = -(" + a + ");");
         return;
      }
      if (op == EOpLogicalNot)
      {
         std::string a = allocTemp(EgstBool);
         compileExpr(u->getOperand(), a);
         if (failed()) return;
         line(dst + " = !(" + a + ");");
         return;
      }
      if (op == EOpBitwiseNot)
      {
         fail("bitwise operators are not supported in bounded recursive functions", loc);
         return;
      }
      // Type conversions inserted by promotion / casts.
      if (op == EOpConvIntToFloat || op == EOpConvBoolToFloat ||
          op == EOpConvIntToBool || op == EOpConvFloatToBool ||
          op == EOpConvFloatToInt || op == EOpConvBoolToInt)
      {
         std::string a = allocTemp(translateType(u->getOperand()->getTypePointer()));
         compileExpr(u->getOperand(), a);
         if (failed()) return;
         line(dst + " = " + TypeGlslName(ut) + "(" + a + ");");
         return;
      }
      // Screen derivatives and clip are explicitly out of scope.
      if (op == EOpDPdx || op == EOpDPdy || op == EOpFwidth || op == EOpFclip)
      {
         fail("screen derivatives/discard-clip are not supported inside recursive functions", loc);
         return;
      }
      // Native GLSL numeric builtins represented as unary operators.
      const char* fn = unaryBuiltinName(op);
      if (fn)
      {
         std::string a = allocTemp(translateType(u->getOperand()->getTypePointer()));
         compileExpr(u->getOperand(), a);
         if (failed()) return;
         line(dst + " = " + fn + "(" + a + ");");
         return;
      }
      fail("unsupported unary operation in bounded recursive function", loc);
   }

   static const char* unaryBuiltinName(TOperator op)
   {
      switch (op)
      {
      case EOpSin: return "sin";
      case EOpCos: return "cos";
      case EOpTan: return "tan";
      case EOpAsin: return "asin";
      case EOpAcos: return "acos";
      case EOpAtan: return "atan";
      case EOpExp: return "exp";
      case EOpLog: return "log";
      case EOpExp2: return "exp2";
      case EOpLog2: return "log2";
      case EOpLog10: return "br_log10"; // provided by preamble (C++ adapter has log10)
      case EOpSqrt: return "sqrt";
      case EOpInverseSqrt: return "inversesqrt";
      case EOpAbs: return "abs";
      case EOpSign: return "sign";
      case EOpFloor: return "floor";
      case EOpCeil: return "ceil";
      case EOpFract: return "fract";
      case EOpLength: return "length";
      case EOpNormalize: return "normalize";
      case EOpAny: return "any";
      case EOpAll: return "all";
      case EOpRound: return "round";
      case EOpTrunc: return "trunc";
      case EOpRadians: return "radians";
      case EOpDegrees: return "degrees";
      default: return 0;
      }
   }

   void compileBinary(TIntermBinary* b, const std::string& dst)
   {
      TOperator op = b->getOp();
      TSourceLoc loc = b->getLine();

      // Short-circuit logical operators need continuation blocks so that a
      // recursive call in the dead branch is never evaluated.
      if (op == EOpLogicalAnd || op == EOpLogicalOr)
      {
         compileLogical(b, dst, op == EOpLogicalAnd);
         return;
      }
      if (op == EOpLogicalXor)
      {
         std::string l = allocTemp(EgstBool);
         std::string r = allocTemp(EgstBool);
         compileExpr(b->getLeft(), l);
         compileExpr(b->getRight(), r);
         if (failed()) return;
         line(dst + " = ((" + l + ") != (" + r + "));");
         return;
      }
      if (op == EOpComma)
      {
         std::string dummy = allocTemp(translateType(b->getLeft()->getTypePointer()));
         compileExpr(b->getLeft(), dummy);
         compileExpr(b->getRight(), dst);
         return;
      }

      EGlslSymbolType lt = translateType(b->getLeft()->getTypePointer());
      EGlslSymbolType rt = translateType(b->getRight()->getTypePointer());
      bool isCmpOp = (op == EOpEqual || op == EOpNotEqual || op == EOpLessThan ||
                      op == EOpGreaterThan || op == EOpLessThanEqual || op == EOpGreaterThanEqual);
      bool scalarType = (lt == EgstFloat || lt == EgstInt || lt == EgstBool) &&
                        (rt == EgstFloat || rt == EgstInt || rt == EgstBool);
      bool vecCmp = isCmpOp && !scalarType;
      if (vecCmp)
      {
         fail("vector comparisons are not supported inside bounded recursive functions", loc);
         return;
      }

      std::string l = allocTemp(lt);
      std::string r = allocTemp(rt);
      compileExpr(b->getLeft(), l);
      if (failed()) return;
      compileExpr(b->getRight(), r);
      if (failed()) return;

      const char* infix = binaryInfix(op);
      if (infix)
      {
         if (op == EOpMod && (lt == EgstFloat || rt == EgstFloat))
            line(dst + " = br_fmod(" + l + ", " + r + ");");
         else
            line(dst + " = (" + l + " " + infix + " " + r + ");");
         return;
      }
      const char* fn = binaryBuiltinName(op);
      if (fn)
      {
         line(dst + " = " + fn + "(" + l + ", " + r + ");");
         return;
      }
      fail("unsupported binary operation in bounded recursive function", loc);
   }

   static const char* binaryInfix(TOperator op)
   {
      switch (op)
      {
      case EOpAdd: return "+";
      case EOpSub: return "-";
      case EOpMul:
      case EOpVectorTimesScalar:
      case EOpVectorTimesMatrix:
      case EOpMatrixTimesVector:
      case EOpMatrixTimesScalar:
         return "*";
      case EOpDiv: return "/";
      case EOpMod: return "%";
      case EOpEqual: return "==";
      case EOpNotEqual: return "!=";
      case EOpLessThan: return "<";
      case EOpGreaterThan: return ">";
      case EOpLessThanEqual: return "<=";
      case EOpGreaterThanEqual: return ">=";
      case EOpAnd: return "&";
      case EOpInclusiveOr: return "|";
      case EOpExclusiveOr: return "^";
      case EOpLeftShift: return "<<";
      case EOpRightShift: return ">>";
      default: return 0;
      }
   }

   static const char* binaryBuiltinName(TOperator op)
   {
      switch (op)
      {
      case EOpPow: return "pow";
      case EOpAtan2: return "atan";
      case EOpMin: return "min";
      case EOpMax: return "max";
      case EOpClamp: return "clamp";
      case EOpMix: return "mix";
      case EOpStep: return "step";
      case EOpSmoothStep: return "smoothstep";
      case EOpDistance: return "distance";
      case EOpDot: return "dot";
      case EOpCross: return "cross";
      case EOpFaceForward: return "faceforward";
      case EOpReflect: return "reflect";
      case EOpRefract: return "refract";
      default: return 0;
      }
   }

   void compileLogical(TIntermBinary* b, const std::string& dst, bool isAnd)
   {
      int rightId = reserveId();
      int joinId = reserveId();
      std::string l = allocTemp(EgstBool);
      compileExpr(b->getLeft(), l);
      if (failed()) return;
      // AND: if left is false -> dst=false, join; else evaluate right.
      // OR : if left is true  -> dst=true,  join; else evaluate right.
      line(std::string("if (") + (isAnd ? "!" : "") + l + ") { " + dst + " = " + (isAnd ? "false" : "true") +
           "; " + pcLvalue() + " = " + std::to_string(joinId) + "; }"
           " else { " + pcLvalue() + " = " + std::to_string(rightId) + "; }");
      line("continue;");

      openBlock(rightId);
      compileExpr(b->getRight(), dst);
      if (failed()) return;
      jumpTo(joinId);
      openBlock(joinId);
   }

   void compileAggregate(TIntermAggregate* ag, const std::string& dst)
   {
      TOperator op = ag->getOp();
      TSourceLoc loc = ag->getLine();

      // Constructors.
      if (isConstructorOp(op))
      {
         EGlslSymbolType ct = translateType(ag->getTypePointer());
         checkSupportedType(ag->getTypePointer(), loc);
         if (failed()) return;
         const TNodeArray& args = ag->getNodes();
         std::vector<std::string> argTemps;
         for (size_t i = 0; i < args.size(); ++i)
         {
            EGlslSymbolType at = translateType(args[i]->getAsTyped() ? args[i]->getAsTyped()->getTypePointer()
                                                                     : ag->getTypePointer());
            std::string t = allocTemp(at);
            compileExpr(args[i], t);
            if (failed()) return;
            argTemps.push_back(t);
         }
         std::ostringstream call;
         call << TypeGlslName(ct) << "(";
         for (size_t i = 0; i < argTemps.size(); ++i)
         {
            if (i) call << ", ";
            call << argTemps[i];
         }
         call << ")";
         if (!dst.empty()) line(dst + " = " + call.str() + ";");
         return;
      }

      if (op == EOpFunctionCall)
      {
         compileCall(ag, dst);
         return;
      }

      // Built-in function calls that the parser kept as operator aggregates
      // (comparisons, min/max, ...).  Most binary builtins are TIntermBinary
      // ops; aggregate forms cover constructors and a few intrinsics.
      const char* fn = aggregateBuiltinName(op);
      if (fn)
      {
         const TNodeArray& args = ag->getNodes();
         std::vector<std::string> argTemps;
         for (size_t i = 0; i < args.size(); ++i)
         {
            EGlslSymbolType at = translateType(args[i]->getAsTyped() ? args[i]->getAsTyped()->getTypePointer()
                                                                     : ag->getTypePointer());
            std::string t = allocTemp(at);
            compileExpr(args[i], t);
            if (failed()) return;
            argTemps.push_back(t);
         }
         std::ostringstream call;
         call << fn << "(";
         for (size_t i = 0; i < argTemps.size(); ++i) { if (i) call << ", "; call << argTemps[i]; }
         call << ")";
         if (!dst.empty()) line(dst + " = " + call.str() + ";");
         return;
      }

      // Texture / derivative / unsupported aggregate ops.
      if (op >= EOpTex1D && op <= EOpTexCubeProj)
         fail("texture sampling is not supported inside bounded recursive functions", loc);
      if (op == EOpConstructStruct || op == EOpConstructArray)
         fail("struct/array construction is not supported inside bounded recursive functions", loc);

      fail("unsupported call/aggregate in bounded recursive function", loc);
   }

   static bool isConstructorOp(TOperator op)
   {
      return op == EOpConstructFloat || op == EOpConstructInt || op == EOpConstructBool ||
             op == EOpConstructVec2 || op == EOpConstructVec3 || op == EOpConstructVec4 ||
             op == EOpConstructIVec2 || op == EOpConstructIVec3 || op == EOpConstructIVec4 ||
             op == EOpConstructBVec2 || op == EOpConstructBVec3 || op == EOpConstructBVec4;
   }

   static const char* aggregateBuiltinName(TOperator op)
   {
      switch (op)
      {
      case EOpLessThan: return "lessThan";
      case EOpGreaterThan: return "greaterThan";
      case EOpLessThanEqual: return "lessThanEqual";
      case EOpGreaterThanEqual: return "greaterThanEqual";
      case EOpVectorEqual: return "equal";
      case EOpVectorNotEqual: return "notEqual";
      case EOpMod: return "br_fmod";
      case EOpPow: return "pow";
      case EOpAtan2: return "atan";
      case EOpMin: return "min";
      case EOpMax: return "max";
      case EOpClamp: return "clamp";
      case EOpMix: return "mix";
      case EOpStep: return "step";
      case EOpSmoothStep: return "smoothstep";
      case EOpDistance: return "distance";
      case EOpDot: return "dot";
      case EOpCross: return "cross";
      default: return 0;
      }
   }

   // Resolve a user-function call and emit either an inline frame push
   // (same SCC component), a cross-component trampoline call, or an ordinary
   // helper call emitted by the standard GLSL traverser.
   void compileCall(TIntermAggregate* ag, const std::string& dst)
   {
      std::string key = ToStd(ag->getName());
      TSourceLoc loc = ag->getLine();

      std::map<std::string, int>::const_iterator kit = A.indexByKey.find(key);
      if (kit == A.indexByKey.end())
      {
         // Not a shader-declared user function: could be a built-in that the
         // parser left as EOpFunctionCall; emit using its plain GLSL name.
         std::string plain = ToStd(ag->getPlainName());
         const TNodeArray& args = ag->getNodes();
         std::vector<std::string> argTemps;
         for (size_t i = 0; i < args.size(); ++i)
         {
            EGlslSymbolType at = translateType(args[i]->getAsTyped() ? args[i]->getAsTyped()->getTypePointer()
                                                                     : ag->getTypePointer());
            std::string t = allocTemp(at);
            compileExpr(args[i], t);
            if (failed()) return;
            argTemps.push_back(t);
         }
         std::ostringstream call;
         call << plain << "(";
         for (size_t i = 0; i < argTemps.size(); ++i) { if (i) call << ", "; call << argTemps[i]; }
         call << ")";
         if (!dst.empty()) line(dst + " = " + call.str() + ";");
         return;
      }

      int calleeFunc = kit->second;
      int calleeCi = compOfFunc.count(calleeFunc) ? compOfFunc[calleeFunc] : -1;
      int calleeMi = memberOrdinal.count(calleeFunc) ? memberOrdinal[calleeFunc] : -1;

      // Evaluate arguments left to right into caller-frame temps.
      const TNodeArray& args = ag->getNodes();
      std::vector<std::string> argTemps;
      std::vector<EGlslSymbolType> argTypes;
      for (size_t i = 0; i < args.size(); ++i)
      {
         TIntermTyped* atn = args[i]->getAsTyped();
         EGlslSymbolType at = atn ? translateType(atn->getTypePointer()) : EgstVoid;
         std::string t = allocTemp(at);
         compileExpr(args[i], t);
         if (failed()) return;
         argTemps.push_back(t);
         argTypes.push_back(at);
      }

      if (calleeCi == ci && calleeMi >= 0)
      {
         emitSameComponentCall(calleeMi, key, argTemps, dst, ag);
         return;
      }

      // Cross lowered component: real GLSL call to its entry trampoline.
      if (calleeCi >= 0)
      {
         std::string tname = "br_rc" + std::to_string(calleeCi) + "_fn" + std::to_string(calleeMi);
         trampDeps.insert(tname);
         emitPlainCall(tname, argTemps, dst);
         return;
      }

      // Ordinary (non-recursive SCC) user helper: normal pipeline emits it.
      helperKeys.insert(key);
      trampDeps.insert(key);
      std::string plain = A.funcs[calleeFunc].plain;
      emitPlainCall(plain, argTemps, dst);
   }

   void emitPlainCall(const std::string& callee, const std::vector<std::string>& args, const std::string& dst)
   {
      std::ostringstream call;
      call << callee << "(";
      for (size_t i = 0; i < args.size(); ++i) { if (i) call << ", "; call << args[i]; }
      call << ")";
      if (!dst.empty())
         line(dst + " = " + call.str() + ";");
      else
         line(call.str() + ";");
   }

   void emitSameComponentCall(int calleeMi, const std::string& /*key*/,
                              const std::vector<std::string>& argTemps,
                              const std::string& dst, TIntermAggregate* callNode)
   {
      const FuncInfo& cf = A.funcs[members[calleeMi]];
      int resumeId = reserveId();

      // Pre-existing overflow (e.g. after a cross-component call earlier in the
      // same straight-line block) must stop before touching the stack.
      line("if (br_overflow) { return; }");
      line("if (br_depth >= " + std::to_string(maxDepth) + ") { br_overflow = true; }");
      line("else {");
      line("    " + pcLvalue() + " = " + std::to_string(resumeId) + ";");
      line("    " + stackName + "[" + spName + "]._pc = " + std::to_string(memberEntryId[calleeMi]) + ";");
      for (size_t k = 0; k < cf.params.size(); ++k)
      {
         std::string pf = "_p" + std::to_string(calleeMi) + "_" + std::to_string(k);
         line("    " + stackName + "[" + spName + "]." + pf + " = " + argTemps[k] + ";");
      }
      line("    " + spName + " = " + spName + " + 1;");
      line("    br_depth = br_depth + 1;");
      line("}");
      line("if (br_overflow) { return; }");
      line("continue;");

      // Resume block: callee frame has been popped by its return protocol;
      // its result slot lives at stack[sp] (the popped slot).
      openBlock(resumeId);
      EGlslSymbolType rt = cf.ret;
      if (!dst.empty() && rt != EgstVoid)
      {
         std::string popped = stackName + "[" + spName + "]." + rvField(rt);
         line(dst + " = " + popped + ";");
      }
      (void)callNode;
   }

public:
   // Global identity maps filled by the engine before constructing emitters.
   std::map<int,int> compOfFunc;
   std::map<int,int> memberOrdinal;
};

// ---------------------------------------------------------------------------
// Lowering orchestration
// ---------------------------------------------------------------------------

struct LoweringEngine
{
   HlslCrossCompiler* compiler;
   TIntermNode* root;
   int maxDepth;
   Analysis a;
   SccResult scc;
   std::vector<int> loweredCompIds;          // SCC ids that become components
   std::map<int,int> funcToComp;             // func index -> component ordinal
   std::map<int,int> funcToMember;           // func index -> member ordinal
   std::map<std::string,std::string> trampOfKey;

   std::string preamble;
   std::vector<TrampolineSpec> allTramps;
   std::set<int> uniformIds;
   std::set<std::string> helperProtoKeys;

   std::string errorMsg;
   TSourceLoc errorLoc;
   bool failed;

   LoweringEngine(HlslCrossCompiler* c, TIntermNode* r, int d)
      : compiler(c), root(r), maxDepth(d), errorLoc(gNullSourceLoc), failed(false) {}

   void fail(const std::string& msg, TSourceLoc loc)
   {
      if (!failed) { failed = true; errorMsg = msg; errorLoc = loc; }
   }

   bool run()
   {
      CollectFunctions(root, a);
      if (a.entry < 0)
      {
         fail("bounded recursion mode requires a fragment entry 'float4 main(...):COLOR0'", gNullSourceLoc);
         return false;
      }

      scc = ComputeSccs(a);

      // Reachability from entry.
      std::vector<char> reach(a.funcs.size(), 0);
      std::vector<int> q;
      q.push_back(a.entry); reach[a.entry] = 1;
      for (size_t qi = 0; qi < q.size(); ++qi)
      {
         int v = q[qi];
         for (size_t i = 0; i < a.edges[v].size(); ++i)
         {
            int w = a.edges[v][i];
            if (!reach[w]) { reach[w] = 1; q.push_back(w); }
         }
      }

      // Identify recursive SCCs reachable from the entry.
      for (size_t cid = 0; cid < scc.comps.size(); ++cid)
      {
         const std::vector<int>& members = scc.comps[cid];
         bool recursive = members.size() > 1;
         if (!recursive)
         {
            int v = members[0];
            const std::vector<int>& es = a.edges[v];
            for (size_t i = 0; i < es.size(); ++i) if (es[i] == v) { recursive = true; break; }
         }
         if (!recursive) continue;
         bool reachable = false;
         for (size_t i = 0; i < members.size(); ++i)
            if (reach[members[i]]) { reachable = true; break; }
         if (!reachable) continue;

         for (size_t i = 0; i < members.size(); ++i)
         {
            if (members[i] == a.entry)
            {
               fail("recursion through the fragment entry 'main' is not supported in bounded recursion mode; "
                    "put recursion in helper functions", a.funcs[a.entry].loc);
               return false;
            }
         }
         loweredCompIds.push_back((int)cid);
      }

      if (loweredCompIds.empty())
      {
         // Nothing recursive: ordinary translation path, no bounded program.
         return true;
      }

      // Order components by the earliest source function index for stable names.
      std::sort(loweredCompIds.begin(), loweredCompIds.end(), [&](int x, int y) {
         int bx = a.funcs.size(), by = a.funcs.size();
         for (size_t i = 0; i < scc.comps[x].size(); ++i) bx = std::min(bx, scc.comps[x][i]);
         for (size_t i = 0; i < scc.comps[y].size(); ++i) by = std::min(by, scc.comps[y][i]);
         return bx < by;
      });

      std::vector<ComponentPlan> plans;
      for (size_t ci = 0; ci < loweredCompIds.size(); ++ci)
      {
         int cid = loweredCompIds[ci];
         std::vector<int> members = scc.comps[cid];
         std::sort(members.begin(), members.end());

         for (size_t mi = 0; mi < members.size(); ++mi)
         {
            funcToComp[members[mi]] = (int)ci;
            funcToMember[members[mi]] = (int)mi;
            trampOfKey[a.funcs[members[mi]].key] =
               "br_rc" + std::to_string(ci) + "_fn" + std::to_string(mi);
         }

         ComponentEmitter em(a, (int)ci, members, maxDepth);
         em.compOfFunc = funcToComp;
         em.memberOrdinal = funcToMember;
         ComponentPlan plan;
         if (!em.build(plan))
         {
            fail(em.error(), em.errorLoc());
            return false;
         }
         plans.push_back(plan);

         for (std::set<int>::const_iterator u = plan.uniformIds.begin(); u != plan.uniformIds.end(); ++u)
            uniformIds.insert(*u);
         for (std::set<std::string>::const_iterator k = em.helperKeysUsed().begin();
              k != em.helperKeysUsed().end(); ++k)
            helperProtoKeys.insert(*k);
         for (size_t t = 0; t < plan.tramps.size(); ++t)
            allTramps.push_back(plan.tramps[t]);
      }

      assemblePreamble(plans);
      rewriteCallSites();
      injectGlslFunctions();

      compiler->boundedPreamble = preamble;
      compiler->boundedRecursionActive = true;
      compiler->boundedUniformSymbolIds.assign(uniformIds.begin(), uniformIds.end());
      return true;
   }

   void assemblePreamble(const std::vector<ComponentPlan>& plans)
   {
      std::ostringstream p;
      p << "// Bounded recursive lowering: frame stacks and iterative dispatchers.\n";
      p << "int br_depth;\n";
      p << "bool br_overflow;\n";
      p << "float br_fmod(float x, float y) {\n";
      p << "    float d = x / y;\n";
      p << "    float f = fract(abs(d)) * y;\n";
      p << "    return d >= 0.0 ? f : -f;\n";
      p << "}\n";
      p << "float br_log10(float x) { return log(x) / 2.302585092994046; }\n";

      // Forward prototypes for ordinary helper functions called from lowered
      // code (their definitions are emitted later by the linker).
      for (std::set<std::string>::const_iterator k = helperProtoKeys.begin(); k != helperProtoKeys.end(); ++k)
      {
         std::map<std::string,int>::const_iterator it = a.indexByKey.find(*k);
         if (it == a.indexByKey.end()) continue;
         const FuncInfo& f = a.funcs[it->second];
         p << TypeGlslName(f.ret) << " " << f.plain << "(";
         for (size_t i = 0; i < f.params.size(); ++i)
         {
            if (i) p << ", ";
            p << TypeGlslName(translateType(f.params[i]->getTypePointer()));
         }
         p << ");\n";
      }

      // Forward prototypes for every component trampoline (run functions call
      // downstream trampolines; trampoline definitions are emitted as GlslFunctions).
      for (size_t i = 0; i < allTramps.size(); ++i)
      {
         const TrampolineSpec& t = allTramps[i];
         p << TypeGlslName(t.ret) << " " << t.name << "(";
         for (size_t k = 0; k < t.params.size(); ++k)
         {
            if (k) p << ", ";
            p << TypeGlslName(t.params[k].second) << " " << t.params[k].first;
         }
         p << ");\n";
      }

      // Per-component frame storage and state-machine bodies.
      for (size_t i = 0; i < plans.size(); ++i)
         p << plans[i].chunk;

      // Per-fragment reset (called from the generated wrapper main).
      p << "void br_reset_fragment() {\n";
      p << "    br_depth = 0;\n";
      p << "    br_overflow = false;\n";
      for (size_t i = 0; i < plans.size(); ++i)
         p << "    " << plans[i].spName << " = 0;\n";
      p << "}\n\n";

      preamble = p.str();
   }

   // Rewrite every resolved recursive call site anywhere in the typed AST to
   // its component entry trampoline.  This makes the standard traverser emit
   // acyclic calls and record the trampoline identity for the linker.
   void rewriteCallSites()
   {
      struct Rewriter
      {
         const std::map<std::string,std::string>& map;
         void walk(TIntermNode* n)
         {
            if (!n) return;
            if (TIntermAggregate* ag = n->getAsAggregate())
            {
               if (ag->getOp() == EOpFunctionCall)
               {
                  std::string k = ToStd(ag->getName());
                  std::map<std::string,std::string>::const_iterator it = map.find(k);
                  if (it != map.end())
                  {
                     TString nm(it->second.c_str());
                     ag->setName(nm);
                     ag->setPlainName(nm);
                  }
               }
            }
            if (TIntermAggregate* ag = n->getAsAggregate())
            {
               const TNodeArray& ns = ag->getNodes();
               for (size_t i = 0; i < ns.size(); ++i) walk(ns[i]);
            }
            else if (TIntermBinary* b = n->getAsBinaryNode())
            {
               walk(b->getLeft()); walk(b->getRight());
            }
            else if (dynamic_cast<TIntermUnary*>(n))
               walk(static_cast<TIntermUnary*>(n)->getOperand());
            else if (TIntermSelection* s = n->getAsSelectionNode())
            {
               walk(s->getCondition()); walk(s->getTrueBlock()); walk(s->getFalseBlock());
            }
            else if (dynamic_cast<TIntermLoop*>(n))
            {
               TIntermLoop* l = static_cast<TIntermLoop*>(n);
               walk(l->getCondition()); walk(l->getBody()); walk(l->getExpression());
            }
            else if (dynamic_cast<TIntermBranch*>(n))
               walk(static_cast<TIntermBranch*>(n)->getExpression());
            else if (TIntermDeclaration* d = n->getAsDeclaration())
               walk(d->getDeclaration());
         }
      };
      Rewriter r{ trampOfKey };
      r.walk(root);
   }

   void injectGlslFunctions()
   {
      TSourceLoc loc; loc.file = 0; loc.line = 1;
      for (size_t i = 0; i < allTramps.size(); ++i)
      {
         const TrampolineSpec& t = allTramps[i];
         GlslFunction* gf = new GlslFunction(t.name, t.name, t.ret, EbpUndefined, "", loc);
         for (size_t k = 0; k < t.params.size(); ++k)
         {
            GlslSymbol* sym = new GlslSymbol(t.params[k].first, "", "", -1,
                                             t.params[k].second, EbpUndefined, EqtNone, 0);
            gf->addParameter(sym);
         }
         gf->getActiveOutput() << t.body << "}\n";
         for (size_t d = 0; d < t.linkDeps.size(); ++d)
            gf->addCalledFunction(t.linkDeps[d]);
         compiler->functionList.push_back(gf);
      }
   }
};

} // anonymous namespace

// ---------------------------------------------------------------------------
// Public entry points
// ---------------------------------------------------------------------------

namespace BoundedRecursion
{

bool Lower(HlslCrossCompiler* compiler, TIntermNode* root, int maxDepth)
{
   if (!compiler || !root || !ValidMaxDepth(maxDepth))
      return false;

   LoweringEngine engine(compiler, root, maxDepth);
   if (!engine.run())
   {
      TInfoSinkBase& info = compiler->getInfoSink().info;
      info.location(engine.errorLoc);
      info.prefix(EPrefixError);
      info << engine.errorMsg << "\n";
      return false;
   }
   return true;
}

void AttachUniformReflection(HlslCrossCompiler* compiler)
{
   if (!compiler || !compiler->boundedRecursionActive) return;

   GlslFunction* globalFn = 0;
   for (size_t i = 0; i < compiler->functionList.size(); ++i)
   {
      if (compiler->functionList[i] && compiler->functionList[i]->isGlobalScopeFunction())
      {
         globalFn = compiler->functionList[i];
         break;
      }
   }
   if (!globalFn) return;

   // Attach the shared global GlslSymbol (same pointer the ordinary traverser
   // created for the uniform declaration) to every injected trampoline so the
   // linker's uniform reflection includes uniforms used only by lowered code.
   for (size_t i = 0; i < compiler->functionList.size(); ++i)
   {
      GlslFunction* gf = compiler->functionList[i];
      if (!gf || gf->isGlobalScopeFunction()) continue;
      // Only the injected bounded trampolines use the br_rc prefix.
      if (gf->getName().compare(0, 5, "br_rc") != 0)
         continue;
      for (size_t u = 0; u < compiler->boundedUniformSymbolIds.size(); ++u)
      {
         int id = compiler->boundedUniformSymbolIds[u];
         if (globalFn->hasSymbol(id))
            gf->addSymbol(&globalFn->getSymbol(id));
      }
   }
}

std::string FindReachableCycle(TIntermNode* root)
{
   return ComputeReachableCycleDescription(root);
}

} // namespace BoundedRecursion
