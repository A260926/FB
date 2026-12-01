// Bounded-recursion lowering tests.
//
// Every case compiles a real material through Hlsl2Glsl_ParseBoundedRecursion /
// Hlsl2Glsl_Translate and then executes the *production-generated GLSL*. The GLSL text is run
// directly by the small interpreter below for the exact GLSL 1.20 subset the lowering and the
// ordinary emitter produce (scalars and 2..4 component vectors/booleans, structs of them,
// fixed-size arrays, functions with value parameters, if/else, for/while, return, arithmetic,
// constructors, component indexing and a few numerical built-ins). Numeric expectations come
// from independent CPU reference functions, so the interpreter only ever runs the real
// emitted program; it is not a second material compiler.

#include "task_support/check.h"
#include "include/hlsl2glsl.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace gs {

// --------------------------------------------------------------------------------------------
// Values
// --------------------------------------------------------------------------------------------

struct Value
{
	// kind: 'f','i','b' scalar; 'v' float vector; 'B' bool vector.
	char kind;
	int comps;
	double f[4];
	bool b[4];
	long long iv;
	std::map<std::string, Value>* fields;
	std::vector<Value>* elems;
	Value() : kind('f'), comps(1), iv(0), fields(0), elems(0) { for (int i=0;i<4;i++){f[i]=0;b[i]=false;} }
	static Value F(double x) { Value v; v.kind='f'; v.f[0]=x; return v; }
	static Value I(long long x) { Value v; v.kind='i'; v.iv=x; return v; }
	static Value B(bool x) { Value v; v.kind='b'; v.b[0]=x; return v; }
	static Value V(int n, const double* xs) { Value v; v.kind='v'; v.comps=n; for(int i=0;i<n;i++)v.f[i]=xs[i]; return v; }
	static Value BV(int n, const bool* xs) { Value v; v.kind='B'; v.comps=n; for(int i=0;i<n;i++)v.b[i]=xs[i]; return v; }
};

static double AsF(const Value& v) { if (v.kind=='v') return v.f[0]; if (v.kind=='i') return (double)v.iv; if (v.kind=='b'||v.kind=='B') return v.b[0]?1.0:0.0; return v.f[0]; }
static long long AsI(const Value& v) { return v.kind=='i' ? v.iv : (long long)AsF(v); }
static bool AsB(const Value& v) { if (v.kind=='B'||v.kind=='b') return v.b[0]; return AsF(v) != 0.0; }

// --------------------------------------------------------------------------------------------
// AST
// --------------------------------------------------------------------------------------------

struct Expr;
struct Stmt;

struct Expr
{
	enum K { Num, Ident, Unary, Binary, Assign, Call, Member, Index, IncDec, Ternary } kind;
	double num;
	std::string op, name;
	std::vector<Expr*> args;
	Expr* a; Expr* b; Expr* c;
	Expr() : kind(Num), num(0), a(0), b(0), c(0) {}
};

struct Decl { std::string type; std::string name; Expr* init; Decl() : init(0) {} };

struct Stmt
{
	enum K { Block, DeclStmt, ExprStmt, If, While, For, Return, Empty } kind;
	std::vector<Stmt*> body;
	std::vector<Decl> decls;
	Expr* expr;
	Expr* cond;
	Stmt* then; Stmt* els;
	Stmt* initStmt;
	Expr* incr;
	Stmt() : kind(Empty), expr(0), cond(0), then(0), els(0), initStmt(0), incr(0) {}
};

struct Function { std::string ret, name; std::vector<Decl> params; Stmt* body; Function() : body(0) {} };
struct StructMember { std::string type, name; };
struct StructDef { std::string name; std::vector<StructMember> members; };

struct Program
{
	std::map<std::string, StructDef> structs;
	std::map<std::string, Function*> funcs;
	std::map<std::string, Decl> globals;
	std::vector<std::string> globalOrder;
	~Program() {}
};

// --------------------------------------------------------------------------------------------
// Lexer
// --------------------------------------------------------------------------------------------

struct Tok { enum K { Id, Num, Punct, End } k; std::string s; double n; };

static bool StartC(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';}
static bool IdC(char c){return StartC(c)||(c>='0'&&c<='9');}
static bool Dig(char c){return c>='0'&&c<='9';}

class Lexer
{
public:
	explicit Lexer(const std::string& src) : s(src), p(0) {}
	Tok Next()
	{
		while (p<s.size() && (s[p]==' '||s[p]=='\t'||s[p]=='\r'||s[p]=='\n')) ++p;
		Tok t; t.n=0;
		if (p>=s.size()) { t.k=Tok::End; return t; }
		char c=s[p];
		if (StartC(c)) { size_t b=p; while(p<s.size()&&IdC(s[p]))++p; t.k=Tok::Id; t.s=s.substr(b,p-b); return t; }
		if (Dig(c) || (c=='.'&&p+1<s.size()&&Dig(s[p+1])))
		{
			size_t b=p;
			while (p<s.size() && (Dig(s[p])||s[p]=='.'||s[p]=='e'||s[p]=='E'||
			       ((s[p]=='+'||s[p]=='-')&&(s[p-1]=='e'||s[p-1]=='E')))) ++p;
			t.k=Tok::Num; t.s=s.substr(b,p-b); t.n=atof(t.s.c_str()); return t;
		}
		static const char* two[]={ "<=",">=","==","!=","&&","||","++","--","+=","-=","*=","/=","%=",0 };
		for (int i=0;two[i];++i) if (s.compare(p,2,two[i])==0){ t.k=Tok::Punct; t.s=two[i]; p+=2; return t; }
		t.k=Tok::Punct; t.s=std::string(1,c); ++p; return t;
	}
private:
	const std::string& s; size_t p;
};

// --------------------------------------------------------------------------------------------
// Parser
// --------------------------------------------------------------------------------------------

static bool IsBuiltinType(const std::string& s)
{
	static const char* t[]={"void","float","int","bool","vec2","vec3","vec4",
		"bvec2","bvec3","bvec4","ivec2","ivec3","ivec4",0};
	for (int i=0;t[i];++i) if (s==t[i]) return true;
	return false;
}

class Parser
{
public:
	explicit Parser(const std::string& src) : lex(src), unknownStructs(false) { adv(); }
	Program* Parse();

private:
	void adv(){ t=lex.Next(); }
	bool isP(const char* s) const { return t.k==Tok::Punct && t.s==s; }
	bool isI(const char* s) const { return t.k==Tok::Id && t.s==s; }
	bool acc(const char* s){ if(isP(s)){adv();return true;} return false; }
	void expect(const char* s){ if(!acc(s)) fail(std::string("expected ")+s); }
	void fail(const std::string& m){ if(err.empty()) err=m; }

	Expr* parseExpr();
	Expr* parseAssign();
	Expr* parseTernary();
	Expr* parseBinary(int minPrec);
	Expr* parseUnary();
	Expr* parsePostfix();
	Expr* parsePrimary();
	Stmt* parseStmt();
	Stmt* parseBlock();
	void parseDeclRest(const std::string& type, Decl& d);

	Lexer lex; Tok t; std::string err; bool unknownStructs;
	Program* prog;
};

static int precOf(const std::string& op)
{
	if (op=="||") return 1;
	if (op=="&&") return 2;
	if (op=="=="||op=="!=") return 3;
	if (op=="<"||op==">"||op=="<="||op==">=") return 4;
	if (op=="+"||op=="-") return 5;
	if (op=="*"||op=="/"||op=="%") return 6;
	return 0;
}

Expr* Parser::parseExpr()
{
	Expr* e = parseAssign();
	while (isP(",")) { adv(); e = parseAssign(); }
	return e;
}

Expr* Parser::parseAssign()
{
	Expr* l = parseTernary();
	static const char* a[]={ "=","+=","-=","*=","/=","%=",0 };
	for (int i=0;a[i];++i)
		if (isP(a[i])) { std::string op=t.s; adv(); Expr* r=parseAssign(); Expr* e=new Expr(); e->kind=Expr::Assign; e->op=op; e->a=l; e->b=r; return e; }
	return l;
}

Expr* Parser::parseTernary()
{
	Expr* c = parseBinary(1);
	if (isP("?"))
	{
		adv();
		Expr* t = parseAssign();
		expect(":");
		Expr* f = parseAssign();
		Expr* e = new Expr(); e->kind = Expr::Ternary; e->a = c; e->b = t; e->c = f; return e;
	}
	return c;
}

Expr* Parser::parseBinary(int minPrec)
{
	Expr* l = parseUnary();
	for (;;)
	{
		if (t.k!=Tok::Punct) break;
		int pr = precOf(t.s);
		if (pr < minPrec) break;
		std::string op=t.s; adv();
		Expr* r = parseBinary(pr+1);
		Expr* e=new Expr(); e->kind=Expr::Binary; e->op=op; e->a=l; e->b=r; l=e;
	}
	return l;
}

Expr* Parser::parseUnary()
{
	if (isP("-")||isP("!")||isP("+"))
	{
		std::string op=t.s; adv();
		Expr* e=new Expr(); e->kind=Expr::Unary; e->op=op; e->a=parseUnary(); return e;
	}
	if (isP("++")||isP("--"))
	{
		std::string op=t.s; adv();
		Expr* e=new Expr(); e->kind=Expr::Unary; e->op="pre"+op; e->a=parseUnary(); return e;
	}
	return parsePostfix();
}

Expr* Parser::parsePostfix()
{
	Expr* e = parsePrimary();
	for (;;)
	{
		if (isP("."))
		{
			adv(); Expr* m=new Expr(); m->kind=Expr::Member; m->name=t.s; m->a=e; adv(); e=m;
		}
		else if (isP("["))
		{
			adv(); Expr* idx=parseExpr(); expect("]");
			Expr* in=new Expr(); in->kind=Expr::Index; in->a=e; in->b=idx; e=in;
		}
		else if (isP("++")||isP("--"))
		{
			std::string op=t.s; adv();
			Expr* in=new Expr(); in->kind=Expr::Unary; in->op="post"+op; in->a=e; e=in;
		}
		else break;
	}
	return e;
}

Expr* Parser::parsePrimary()
{
	if (t.k==Tok::Num) { Expr* e=new Expr(); e->kind=Expr::Num; e->num=t.n; adv(); return e; }
	if (isP("(")) { adv(); Expr* e=parseExpr(); expect(")"); return e; }
	if (t.k==Tok::Id)
	{
		std::string id=t.s; adv();
		if (isP("("))
		{
			adv(); Expr* e=new Expr(); e->kind=Expr::Call; e->name=id;
			if (!isP(")"))
			{
				e->args.push_back(parseAssign());
				while (acc(",")) e->args.push_back(parseAssign());
			}
			expect(")");
			return e;
		}
		Expr* e=new Expr(); e->kind=Expr::Ident; e->name=id; return e;
	}
	fail("bad primary");
	Expr* e=new Expr(); return e;
}

Stmt* Parser::parseBlock()
{
	expect("{");
	Stmt* s=new Stmt(); s->kind=Stmt::Block;
	while (!isP("}") && t.k!=Tok::End) s->body.push_back(parseStmt());
	expect("}");
	return s;
}

void Parser::parseDeclRest(const std::string& type, Decl& d)
{
	d.type = type; d.name = t.s; adv();
	// arrays: `float a[3]` -> expand; the lowering always indexes with constants or an int reg.
	if (acc("[")) { int n=(int)t.n; adv(); expect("]"); d.type = type + "[]"; d.name = d.name + "#" + std::to_string(n) + "#"; }
	if (acc("=")) d.init = parseExpr();
}

Stmt* Parser::parseStmt()
{
	if (isP("{")) return parseBlock();
	if (isI("if"))
	{
		adv(); expect("("); Stmt* s=new Stmt(); s->kind=Stmt::If; s->cond=parseExpr(); expect(")");
		s->then=parseStmt(); if (isI("else")){adv(); s->els=parseStmt();} return s;
	}
	if (isI("while"))
	{
		adv(); expect("("); Stmt* s=new Stmt(); s->kind=Stmt::While; s->cond=parseExpr(); expect(")");
		s->then=parseStmt(); return s;
	}
	if (isI("for"))
	{
		adv(); expect("("); Stmt* s=new Stmt(); s->kind=Stmt::For;
		if (isP(";")) { adv(); s->initStmt=new Stmt(); }
		else if (t.k==Tok::Id && (IsBuiltinType(t.s) || prog->structs.count(t.s)))
		{
			std::string ty=t.s; adv(); Stmt* init=new Stmt(); init->kind=Stmt::DeclStmt;
			Decl d; parseDeclRest(ty,d); init->decls.push_back(d); acc(";"); s->initStmt=init;
		}
		else { Stmt* init=new Stmt(); init->kind=Stmt::ExprStmt; init->expr=parseExpr(); acc(";"); s->initStmt=init; }
		if (!isP(";")) s->cond=parseExpr(); expect(";");
		if (!isP(")")) s->incr=parseExpr(); expect(")");
		s->then=parseStmt(); return s;
	}
	if (isI("return"))
	{
		adv(); Stmt* s=new Stmt(); s->kind=Stmt::Return;
		if (!isP(";")) s->expr=parseExpr(); acc(";"); return s;
	}
	if (isP(";")) { adv(); return new Stmt(); }
	if (t.k==Tok::Id && (IsBuiltinType(t.s) || prog->structs.count(t.s)))
	{
		std::string ty=t.s; adv(); Stmt* s=new Stmt(); s->kind=Stmt::DeclStmt;
		Decl d; parseDeclRest(ty,d); s->decls.push_back(d); acc(";"); return s;
	}
	Stmt* s=new Stmt(); s->kind=Stmt::ExprStmt; s->expr=parseExpr(); acc(";"); return s;
}

Program* Parser::Parse()
{
	prog = new Program();
	while (t.k!=Tok::End)
	{
		if (isI("struct"))
		{
			adv(); StructDef sd; sd.name=t.s; adv(); expect("{");
			while (!isP("}") && t.k!=Tok::End)
			{
				std::string ty=t.s; adv(); StructMember m; m.type=ty; m.name=t.s; adv(); acc(";");
				sd.members.push_back(m);
			}
			expect("}"); acc(";");
			prog->structs[sd.name]=sd; continue;
		}
		if (t.k!=Tok::Id) { adv(); continue; }
		std::string ty=t.s; adv();
		if (t.k!=Tok::Id) { adv(); continue; }
		std::string nm=t.s; adv();
		if (isP("("))
		{
			Function* fn=new Function(); fn->ret=ty; fn->name=nm; adv();
			if (!isP(")"))
			{
				do {
					Decl p;
					if (isI("in")||isI("out")||isI("inout")) adv();
					p.type=t.s; adv(); p.name=t.s; adv();
					fn->params.push_back(p);
				} while (acc(","));
			}
			expect(")");
			if (isP(";")) { adv(); continue; }
			fn->body=parseBlock();
			{ char kc[16]; sprintf(kc,"/%d",(int)fn->params.size()); prog->funcs[nm+kc]=fn; } continue;
		}
		Decl g; g.type=ty; g.name=nm;
		if (acc("[")) { int n=(int)t.n; adv(); expect("]"); g.type=ty+"[]"; g.name=nm+"#"+std::to_string(n)+"#"; }
		if (acc("=")) g.init=parseExpr();
		acc(";");
		prog->globals[nm]=g;
		prog->globalOrder.push_back(nm);
	}
	return err.empty() ? prog : 0;
}

} // namespace gs

// --------------------------------------------------------------------------------------------
// Interpreter for the generated GLSL subset
// --------------------------------------------------------------------------------------------

namespace gs {

static bool g_stop = false;
static long g_loopIter = 0;
static long g_budget = 0;

struct Env
{
	std::vector<std::map<std::string, Value> > scopes;
	void push() { scopes.push_back(std::map<std::string, Value>()); }
	void pop() { scopes.pop_back(); }
	Value* find(const std::string& n)
	{
		for (int i = (int)scopes.size() - 1; i >= 0; --i)
		{
			std::map<std::string, Value>::iterator it = scopes[i].find(n);
			if (it != scopes[i].end()) return &it->second;
		}
		return 0;
	}
};

static double CompOf(const Value& v, int i)
{
	if (v.kind == 'v') return i < v.comps ? v.f[i] : v.f[v.comps ? v.comps - 1 : 0];
	if (v.kind == 'B') return (i < v.comps ? v.b[i] : v.b[0]) ? 1.0 : 0.0;
	if (v.kind == 'i') return (double)v.iv;
	if (v.kind == 'b') return v.b[0] ? 1.0 : 0.0;
	return v.f[0];
}

static bool IsVec(const Value& v) { return v.kind == 'v' || v.kind == 'B'; }

static std::string StripName(const std::string& n) { size_t h = n.find('#'); return h == std::string::npos ? n : n.substr(0, h); }

class Interp
{
public:
	explicit Interp(Program* p) : prog(p) {}

	bool RunMain(double out[4])
	{
		g_stop = false;
		Function* mainFn = FindFunc("main", 0);
		if (!mainFn) { err = "no main"; return false; }
		RunFunction(mainFn, std::vector<Value>());
		if (g_stop) { err = "budget"; return false; }
		Value* frag = FindGlobal("gl_FragData");
		if (!frag || frag->kind != 'a' || !frag->elems || frag->elems->empty()) { err = "no fragdata"; return false; }
		Value& e = (*frag->elems)[0];
		out[0] = CompOf(e, 0); out[1] = CompOf(e, 1); out[2] = CompOf(e, 2); out[3] = CompOf(e, 3);
		return true;
	}
	std::string err;

	Program* prog;
	std::map<std::string, Value> globals;

private:
	Function* FindFunc(const std::string& n, int argc)
	{
		char kc[16]; sprintf(kc,"/%d",argc); std::map<std::string,Function*>::iterator fi=prog->funcs.find(n+kc); if(fi!=prog->funcs.end()) return fi->second;
		for (std::map<std::string,Function*>::iterator it=prog->funcs.begin(); it!=prog->funcs.end(); ++it) { size_t sl=it->first.rfind('/'); if(sl!=std::string::npos && it->first.substr(0,sl)==n) return it->second; }
		return 0;
	}
	Value* FindGlobal(const std::string& n)
	{
		std::map<std::string, Value>::iterator it = globals.find(n);
		return it == globals.end() ? 0 : &it->second;
	}

	Value MakeDefault(const std::string& type, const std::string& name)
	{
		Value v;
		if (type == "float") v.kind = 'f';
		else if (type == "int") v.kind = 'i';
		else if (type == "bool") v.kind = 'b';
		else if (type == "vec2" || type == "vec3" || type == "vec4") { v.kind = 'v'; v.comps = type[3] - '0'; }
		else if (type == "bvec2" || type == "bvec3" || type == "bvec4") { v.kind = 'B'; v.comps = type[4] - '0'; }
		else if (type.size() >= 2 && type.compare(type.size() - 2, 2, "[]") == 0)
		{
			std::string base = type.substr(0, type.size() - 2);
			int n = 0;
			size_t h = name.find('#');
			if (h != std::string::npos) { size_t h2 = name.find('#', h + 1); n = atoi(name.substr(h + 1, h2 - h - 1).c_str()); }
			v.kind = 'a'; v.comps = n; v.elems = new std::vector<Value>();
			for (int i = 0; i < n; ++i) v.elems->push_back(MakeDefault(base, name));
		}
		else
		{
			std::map<std::string, StructDef>::iterator it = prog->structs.find(type);
			if (it != prog->structs.end())
			{
				v.kind = 's'; v.fields = new std::map<std::string, Value>();
				for (size_t i = 0; i < it->second.members.size(); ++i)
					(*v.fields)[it->second.members[i].name] = MakeDefault(it->second.members[i].type, it->second.members[i].name);
			}
		}
		return v;
	}

	static Value* ArrayIndex(Value* v, int i)
	{
		if (!v || v->kind != 'a' || !v->elems) return 0;
		if (i < 0 || i >= (int)v->elems->size()) return 0;
		return &(*v->elems)[i];
	}

	// Evaluate an lvalue address: returns a pointer to the storage cell (for scalars, whole
	// vectors, array elements and struct fields).
	Value* Address(Expr* e, Env& env)
	{
		if (e->kind == Expr::Ident)
		{
			Value* v = env.find(e->name);
			if (v) return v;
			return FindGlobal(e->name);
		}
		if (e->kind == Expr::Member)
		{
			Value* base = Address(e->a, env);
			if (base && base->kind == 's' && base->fields)
			{
				std::map<std::string, Value>::iterator it = base->fields->find(e->name);
				return it == base->fields->end() ? 0 : &it->second;
			}
			return 0;
		}
		if (e->kind == Expr::Index)
		{
			Value* base = Address(e->a, env);
			if (!base) return 0;
			Value idx = Eval(e->b, env);
			int i = (int)AsI(idx);
			if (base->kind == 'a') return ArrayIndex(base, i);
			// Vector component: the whole vector cell is `base`, so indexing writes back via
			// AssignTo below; return the base and let AssignTo handle the lane.
			return base;
		}
		return 0;
	}

	// Store `v` into the lvalue described by `lv`.
	void AssignTo(Expr* lv, const Value& v, Env& env)
	{
		if (lv->kind == Expr::Index)
		{
			Value* base = Address(lv->a, env);
			if (!base) return;
			int i = (int)AsI(Eval(lv->b, env));
			if (base->kind == 'a') { Value* el = ArrayIndex(base, i); if (el) *el = v; return; }
			if (base->kind == 'v' && i >= 0 && i < base->comps) { base->f[i] = AsF(v); return; }
			if (base->kind == 'B' && i >= 0 && i < base->comps) { base->b[i] = AsB(v); return; }
			return;
		}
		Value* p = Address(lv, env);
		if (p) *p = v;
	}

	Value Eval(Expr* e, Env& env);
	Value EvalCall(Expr* e, Env& env);
	Value EvalBinary(Expr* e, Env& env);
	Value EvalUnary(Expr* e, Env& env);
	static Value BinOp(const std::string& op, const Value& a, const Value& b);

	void Exec(Stmt* s, Env& env, bool& returned, Value& retVal)
	{
		if (!s || g_stop) return;
		switch (s->kind)
		{
		case Stmt::Block:
			env.push();
			for (size_t i = 0; i < s->body.size(); ++i) { Exec(s->body[i], env, returned, retVal); if (returned || g_stop) break; }
			env.pop();
			break;
		case Stmt::DeclStmt:
			for (size_t i = 0; i < s->decls.size(); ++i)
			{
				Decl& d = s->decls[i];
				Value v = MakeDefault(d.type, d.name);
				if (d.init) v = Eval(d.init, env);
				env.scopes.back()[StripName(d.name)] = v;
			}
			break;
		case Stmt::ExprStmt:
			if (s->expr) Eval(s->expr, env);
			break;
		case Stmt::If:
			if (AsB(Eval(s->cond, env))) Exec(s->then, env, returned, retVal);
			else Exec(s->els, env, returned, retVal);
			break;
		case Stmt::While:
			while (!returned && !g_stop && AsB(Eval(s->cond, env))) { if(++g_loopIter>20000000){g_stop=true;break;} Exec(s->then, env, returned, retVal); }
			break;
		case Stmt::For:
			env.push();
			Exec(s->initStmt, env, returned, retVal);
			while (!returned && !g_stop)
			{
				if (s->cond && !AsB(Eval(s->cond, env))) break;
				Exec(s->then, env, returned, retVal);
				if (returned || g_stop) break;
				if (s->incr) Eval(s->incr, env);
			}
			env.pop();
			break;
		case Stmt::Return:
			returned = true;
			retVal = s->expr ? Eval(s->expr, env) : Value();
			break;
		default: break;
		}
	}

	Value RunFunction(Function* fn, const std::vector<Value>& args)
	{
		Env env; env.push();
		for (size_t i = 0; i < fn->params.size(); ++i)
			env.scopes.back()[StripName(fn->params[i].name)] = i < args.size() ? args[i] : MakeDefault(fn->params[i].type, fn->params[i].name);
		bool returned = false; Value rv;
		if (fn->body && fn->body->kind == Stmt::Block)
		{
			for (size_t i = 0; i < fn->body->body.size(); ++i) { Exec(fn->body->body[i], env, returned, rv); if (returned || g_stop) break; }
		}
		env.pop();
		return rv;
	}
public:
};

Value Interp::BinOp(const std::string& op, const Value& a, const Value& b)
{
	if (op == "&&") return Value::B(AsB(a) && AsB(b));
	if (op == "||") return Value::B(AsB(a) || AsB(b));
	if (op == "==" || op == "!=")
	{
		bool eq;
		if (IsVec(a))
		{
			eq = (a.comps == b.comps);
			for (int i = 0; i < a.comps && eq; ++i) if (CompOf(a, i) != CompOf(b, i)) eq = false;
		}
		else eq = (AsF(a) == AsF(b));
		return Value::B(op == "==" ? eq : !eq);
	}
	if (op == "<" || op == ">" || op == "<=" || op == ">=")
	{
		double x = AsF(a), y = AsF(b);
		if (op == "<") return Value::B(x < y);
		if (op == ">") return Value::B(x > y);
		if (op == "<=") return Value::B(x <= y);
		return Value::B(x >= y);
	}
	int n = IsVec(a) ? a.comps : (IsVec(b) ? b.comps : 1);
	if (n > 1 || IsVec(a) || IsVec(b))
	{
		double r[4];
		for (int i = 0; i < n; ++i)
		{
			double x = CompOf(a, i), y = CompOf(b, i);
			if (op == "+") r[i] = x + y;
			else if (op == "-") r[i] = x - y;
			else if (op == "*") r[i] = x * y;
			else if (op == "/") r[i] = y != 0 ? x / y : 0;
			else r[i] = x;
		}
		return Value::V(n, r);
	}
	if (op == "+" && a.kind == 'i' && b.kind == 'i') return Value::I(a.iv + b.iv);
	if (op == "-" && a.kind == 'i' && b.kind == 'i') return Value::I(a.iv - b.iv);
	if (op == "*" && a.kind == 'i' && b.kind == 'i') return Value::I(a.iv * b.iv);
	if (op == "/" && a.kind == 'i' && b.kind == 'i') return Value::I(b.iv ? a.iv / b.iv : 0);
	if (op == "%")
	{
		double x = AsF(a), y = AsF(b);
		double d = x / y;
		double fr = d - std::floor(std::fabs(d));
		double m = fr * y;
		return Value::F(d >= 0 ? m : -m);
	}
	double x = AsF(a), y = AsF(b);
	if (op == "+") return Value::F(x + y);
	if (op == "-") return Value::F(x - y);
	if (op == "*") return Value::F(x * y);
	if (op == "/") return Value::F(y != 0 ? x / y : 0);
	return Value::F(0);
}

Value Interp::EvalBinary(Expr* e, Env& env)
{
	Value A = Eval(e->a, env);
	Value B = Eval(e->b, env);
	return BinOp(e->op, A, B);
}

Value Interp::EvalUnary(Expr* e, Env& env)
{
	if (e->op == "pre++" || e->op == "pre--" || e->op == "post++" || e->op == "post--")
	{
		bool inc = e->op.find("++") != std::string::npos;
		if (e->a->kind == Expr::Index || e->a->kind == Expr::Member || e->a->kind == Expr::Ident)
		{
			Value cur = Eval(e->a, env);
			Value nv = cur;
			if (nv.kind == 'i') nv.iv += inc ? 1 : -1;
			else nv.f[0] += inc ? 1.0 : -1.0;
			AssignTo(e->a, nv, env);
			return e->op.find("post") == 0 ? cur : nv;
		}
		return Eval(e->a, env);
	}
	Value v = Eval(e->a, env);
	if (e->op == "-")
	{
		if (v.kind == 'v') { double r[4]; for (int i = 0; i < v.comps; ++i) r[i] = -v.f[i]; return Value::V(v.comps, r); }
		if (v.kind == 'i') return Value::I(-v.iv);
		return Value::F(-AsF(v));
	}
	if (e->op == "!") return Value::B(!AsB(v));
	return v;
}

Value Interp::EvalCall(Expr* e, Env& env)
{
	const std::string& n = e->name;
	if (n == "float" || n == "int" || n == "bool")
	{
		Value a = e->args.empty() ? Value() : Eval(e->args[0], env);
		if (n == "float") return Value::F(AsF(a));
		if (n == "int") return Value::I(AsI(a));
		return Value::B(AsB(a));
	}
	if (n == "vec2" || n == "vec3" || n == "vec4" || n == "bvec2" || n == "bvec3" || n == "bvec4")
	{
		bool bv = n[0] == 'b';
		int nc = n[n.size() - 1] - '0';
		std::vector<double> comps;
		for (size_t i = 0; i < e->args.size(); ++i)
		{
			Value a = Eval(e->args[i], env);
			int k = IsVec(a) ? a.comps : 1;
			for (int j = 0; j < k; ++j) comps.push_back(CompOf(a, j));
		}
		if (comps.empty()) comps.push_back(0.0);
		double r[4]; bool br[4];
		for (int i = 0; i < nc; ++i)
		{
			int maxk = (int)comps.size() - 1; size_t k = comps.size() == 1 ? 0 : (size_t)(i < maxk ? i : maxk);
			r[i] = comps[k]; br[i] = comps[k] != 0.0;
		}
		return bv ? Value::BV(nc, br) : Value::V(nc, r);
	}
	if (n == "min" || n == "max")
	{
		Value a = Eval(e->args[0], env), b = Eval(e->args[1], env);
		int nc = a.kind == 'v' ? a.comps : 1; double r[4];
		for (int i = 0; i < nc; ++i) { double x = CompOf(a, i), y = CompOf(b, i); r[i] = (n == "min") ? (x < y ? x : y) : (x > y ? x : y); }
		return nc > 1 ? Value::V(nc, r) : Value::F(r[0]);
	}
	if (n == "clamp")
	{
		Value a = Eval(e->args[0], env), lo = Eval(e->args[1], env), hi = Eval(e->args[2], env);
		double x = AsF(a), l = AsF(lo), h = AsF(hi);
		return Value::F(x < l ? l : (x > h ? h : x));
	}
	if (n == "dot")
	{
		Value a = Eval(e->args[0], env), b = Eval(e->args[1], env);
		double s = 0; for (int i = 0; i < a.comps; ++i) s += CompOf(a, i) * CompOf(b, i);
		return Value::F(s);
	}
	if (n == "length") { Value a = Eval(e->args[0], env); double s = 0; for (int i = 0; i < a.comps; ++i) { double x = CompOf(a, i); s += x * x; } return Value::F(std::sqrt(s)); }
	if (n == "normalize") { Value a = Eval(e->args[0], env); double s = 0; for (int i = 0; i < a.comps; ++i) { double x = CompOf(a, i); s += x * x; } s = std::sqrt(s); double r[4]; for (int i = 0; i < a.comps; ++i) r[i] = s ? CompOf(a, i) / s : 0; return Value::V(a.comps, r); }
	if (n == "abs" || n == "floor" || n == "ceil" || n == "fract" || n == "sqrt" || n == "sin" || n == "cos" || n == "exp" || n == "log" || n == "sign" || n == "trunc" || n == "round")
	{
		Value a = Eval(e->args[0], env);
		int nc = a.kind == 'v' ? a.comps : 1; double r[4];
		for (int i = 0; i < nc; ++i)
		{
			double x = CompOf(a, i), y = 0;
			if (n == "abs") y = std::fabs(x);
			else if (n == "floor") y = std::floor(x);
			else if (n == "ceil") y = std::ceil(x);
			else if (n == "fract") y = x - std::floor(x);
			else if (n == "sqrt") y = std::sqrt(x);
			else if (n == "sin") y = std::sin(x);
			else if (n == "cos") y = std::cos(x);
			else if (n == "exp") y = std::exp(x);
			else if (n == "log") y = std::log(x);
			else if (n == "sign") y = (x > 0) - (x < 0);
			else if (n == "trunc") y = (x < 0 ? -std::floor(-x) : std::floor(x));
			else if (n == "round") y = std::floor(x + 0.5);
			r[i] = y;
		}
		return nc > 1 ? Value::V(nc, r) : Value::F(r[0]);
	}
	if (n == "saturate") { Value a = Eval(e->args[0], env); double x = AsF(a); return Value::F(x < 0 ? 0 : (x > 1 ? 1 : x)); }
	if (n == "pow") { Value a = Eval(e->args[0], env), b = Eval(e->args[1], env); return Value::F(std::pow(AsF(a), AsF(b))); }
	if (n == "any" || n == "all")
	{
		Value a = Eval(e->args[0], env);
		bool r = (n == "any") ? false : true;
		for (int i = 0; i < a.comps; ++i) { bool c = CompOf(a, i) != 0; if (n == "any") r = r || c; else r = r && c; }
		return Value::B(r);
	}
	if (n == "xll_mod_f_f" || n == "xll_mod_vf2_vf2" || n == "xll_mod_vf3_vf3" || n == "xll_mod_vf4_vf4")
	{
		Value a = Eval(e->args[0], env), b = Eval(e->args[1], env);
		int nc = a.kind == 'v' ? a.comps : 1; double r[4];
		for (int i = 0; i < nc; ++i) { double x = CompOf(a, i), y = CompOf(b, i); double d = x / y; double fr = d - std::floor(std::fabs(d)); double m = fr * y; r[i] = d >= 0 ? m : -m; }
		return nc > 1 ? Value::V(nc, r) : Value::F(r[0]);
	}
	Function* fn = FindFunc(n, (int)e->args.size());
	if (fn)
	{
		std::vector<Value> args;
		for (size_t i = 0; i < e->args.size(); ++i) args.push_back(Eval(e->args[i], env));
		return RunFunction(fn, args);
	}
	err = std::string("unknown function ") + n;
	return Value();
}

Value Interp::Eval(Expr* e, Env& env)
{
	if (!e || g_stop) return Value();
	if (++g_budget > 3000000) { g_stop = true; return Value(); }
	switch (e->kind)
	{
	case Expr::Num: return Value::F(e->num);
	case Expr::Ident:
		{
			Value* v = env.find(e->name);
			if (v) return *v;
			v = FindGlobal(e->name);
			if (v) return *v;
			if (e->name == "true") return Value::B(true);
			if (e->name == "false") return Value::B(false);
			return Value();
		}
	case Expr::Unary: return EvalUnary(e, env);
	case Expr::Binary: return EvalBinary(e, env);
	case Expr::Assign:
		{
			Value rhs = Eval(e->b, env);
			if (e->op != "=")
			{
				Value cur = Eval(e->a, env);
				rhs = BinOp(e->op.substr(0, e->op.size() - 1), cur, rhs);
			}
			AssignTo(e->a, rhs, env);
			return rhs;
		}
	case Expr::Ternary: return AsB(Eval(e->a, env)) ? Eval(e->b, env) : Eval(e->c, env);
	case Expr::Call: return EvalCall(e, env);
	case Expr::Member:
		{
			Value* base = Address(e->a, env);
			Value bv = base ? *base : Eval(e->a, env);
			if (bv.kind == 's' && bv.fields)
			{
				std::map<std::string, Value>::iterator it = bv.fields->find(e->name);
				if (it != bv.fields->end()) return it->second;
			}
			if (bv.kind == 'v' || bv.kind == 'B')
			{
				static const char* fld = "xyzw";
				if (e->name.size() == 1)
				{
					int idx = -1; for (int i = 0; i < 4; ++i) if (e->name[0] == fld[i]) idx = i;
					if (idx >= 0) return bv.kind == 'v' ? Value::F(CompOf(bv, idx)) : Value::B(CompOf(bv, idx) != 0);
				}
				else
				{
					double r[4];
					for (size_t i = 0; i < e->name.size(); ++i) { int k = 0; for (int j = 0; j < 4; ++j) if (e->name[i] == fld[j]) k = j; r[i] = CompOf(bv, k); }
					return Value::V((int)e->name.size(), r);
				}
			}
			return Value();
		}
	case Expr::Index:
		{
			Value base = Eval(e->a, env);
			Value idx = Eval(e->b, env);
			if (base.kind == 'a') { Value* el = ArrayIndex(&base, (int)AsI(idx)); return el ? *el : Value(); }
			int i = (int)AsI(idx);
			if (base.kind == 'v') return Value::F(CompOf(base, i));
			if (base.kind == 'B') return Value::B(CompOf(base, i) != 0);
			return Value();
		}
	default: return Value();
	}
}

// --------------------------------------------------------------------------------------------
// Program setup and execution
// --------------------------------------------------------------------------------------------

static void InitGlobals(Interp& interp, Program* prog)
{
	interp.globals.clear();
	for (std::map<std::string, Decl>::iterator it = prog->globals.begin(); it != prog->globals.end(); ++it)
	{
		if (it->first == "gl_FragData") continue;
		// MakeDefault-visible through a temporary function call is not available here; build
		// a minimal default by interpreting the declaration's type/name.
		Value v;
		const std::string& t = it->second.type;
		const std::string& n = it->second.name;
		if (t == "float") v.kind = 'f';
		else if (t == "int") v.kind = 'i';
		else if (t == "bool") v.kind = 'b';
		else if (t.size() >= 2 && t.compare(t.size() - 2, 2, "[]") == 0)
		{
			std::string base = t.substr(0, t.size() - 2);
			int count = 0; size_t h = n.find('#');
			if (h != std::string::npos) { size_t h2 = n.find('#', h + 1); count = atoi(n.substr(h + 1, h2 - h - 1).c_str()); }
			v.kind = 'a'; v.comps = count; v.elems = new std::vector<Value>();
			for (int k = 0; k < count; ++k)
			{
				Value e;
				std::map<std::string, StructDef>::iterator sd = prog->structs.find(base);
				if (sd != prog->structs.end())
				{
					e.kind = 's'; e.fields = new std::map<std::string, Value>();
					for (size_t m = 0; m < sd->second.members.size(); ++m)
					{
						Value fv; const std::string& mt = sd->second.members[m].type;
						if (mt == "float") fv.kind = 'f';
						else if (mt == "int") fv.kind = 'i';
						else if (mt == "bool") fv.kind = 'b';
						else if (mt == "vec2" || mt == "vec3" || mt == "vec4") { fv.kind = 'v'; fv.comps = mt[3] - '0'; }
						else if (mt == "bvec2" || mt == "bvec3" || mt == "bvec4") { fv.kind = 'B'; fv.comps = mt[4] - '0'; }
						(*e.fields)[sd->second.members[m].name] = fv;
					}
				}
				else if (base == "int") e.kind = 'i';
				else e.kind = 'f';
				v.elems->push_back(e);
			}
		}
		interp.globals[it->first] = v;
	}
	Value frag; frag.kind = 'a'; frag.comps = 1; frag.elems = new std::vector<Value>();
	Value v4; v4.kind = 'v'; v4.comps = 4;
	frag.elems->push_back(v4);
	interp.globals["gl_FragData"] = frag;
}

static bool Execute(const std::string& glsl, double out[4], std::string& err)
{
	g_stop = false; g_loopIter = 0; g_budget = 0;
	Parser parser(glsl);
	Program* prog = parser.Parse();
	if (!prog) { err = "parse failed"; return false; }
	Interp interp(prog);
	InitGlobals(interp, prog);
	if (!interp.RunMain(out)) { err = interp.err; return false; }
	return true;
}

// Run the same fragment several times and verify each result equals the first; catches any
// per-fragment state (frames / depth / overflow) leaking between invocations.
static bool ExecuteRepeated(const std::string& glsl, int times, double out[4], bool& allSame, std::string& err)
{
	Parser parser(glsl);
	Program* prog = parser.Parse();
	if (!prog) { err = "parse failed"; return false; }
	Interp interp(prog);
	InitGlobals(interp, prog);
	allSame = true;
	double first[4] = {0,0,0,0};
	for (int i = 0; i < times; ++i)
	{
		double r[4];
		if (!interp.RunMain(r)) { err = interp.err; return false; }
		if (i == 0) { for (int k=0;k<4;k++) first[k]=r[k]; }
		else { for (int k=0;k<4;k++) if ((r[k]-first[k])>1e-6 || (first[k]-r[k])>1e-6) allSame=false; }
	}
	for (int k=0;k<4;k++) out[k]=first[k];
	return true;
}

} // namespace gs

// ============================================================================================
// Harness
// ============================================================================================

static bool g_inited = false;

struct Compiled { bool parsed, translated; std::string shader, log; };

static Compiled Compile(const char* src, int depth)
{
	Compiled c; c.parsed = c.translated = false;
	if (!g_inited) { Hlsl2Glsl_Initialize(); g_inited = true; }
	ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	c.parsed = Hlsl2Glsl_ParseBoundedRecursion(h, src, depth, ETargetGLSL_120, 0, 0) != 0;
	c.log = Hlsl2Glsl_GetInfoLog(h);
	if (c.parsed)
	{
		c.translated = Hlsl2Glsl_Translate(h, "main", ETargetGLSL_120, 0) != 0;
		c.log += Hlsl2Glsl_GetInfoLog(h);
		if (c.translated) c.shader = Hlsl2Glsl_GetShader(h);
	}
	Hlsl2Glsl_DestructCompiler(h);
	return c;
}

static bool RunMaterial(const char* src, int depth, double out[4])
{
	fflush(stdout);
	Compiled c = Compile(src, depth);
	if (!c.parsed || !c.translated) { fprintf(stderr, "compile failed:\n%s\n", c.log.c_str()); return false; }
	std::string err;
	if (!gs::Execute(c.shader, out, err)) { fprintf(stderr, "execute failed (%s):\n%s\n", err.c_str(), c.shader.c_str()); return false; }
	fflush(stdout); fflush(stderr);
	return true;
}

static bool Near(double a, double b) { return std::fabs(a - b) <= 1e-4 * std::max(1.0, std::fabs(a) + std::fabs(b)); }

// Acyclicity over the user-function call graph, computed from the parsed GLSL AST.
static void CollectCalls(gs::Expr* e, std::set<std::string>& out)
{
	if (!e) return;
	if (e->kind == gs::Expr::Call) out.insert(e->name);
	if (e->a) CollectCalls(e->a, out);
	if (e->b) CollectCalls(e->b, out);
	if (e->c) CollectCalls(e->c, out);
	for (size_t i = 0; i < e->args.size(); ++i) CollectCalls(e->args[i], out);
}

static void CollectCallsStmt(gs::Stmt* s, std::set<std::string>& out)
{
	if (!s) return;
	if (s->expr) CollectCalls(s->expr, out);
	if (s->cond) CollectCalls(s->cond, out);
	if (s->initStmt) CollectCallsStmt(s->initStmt, out);
	if (s->incr) CollectCalls(s->incr, out);
	for (size_t i = 0; i < s->decls.size(); ++i) if (s->decls[i].init) CollectCalls(s->decls[i].init, out);
	for (size_t i = 0; i < s->body.size(); ++i) CollectCallsStmt(s->body[i], out);
	if (s->then) CollectCallsStmt(s->then, out);
	if (s->els) CollectCallsStmt(s->els, out);
}

static bool GraphHasCycle(const std::string& n, std::map<std::string, std::set<std::string> >& edges,
                          std::map<std::string, int>& color)
{
	color[n] = 1;
	for (std::set<std::string>::iterator it = edges[n].begin(); it != edges[n].end(); ++it)
	{
		if (color[*it] == 1) return true;
		if (color[*it] == 0 && GraphHasCycle(*it, edges, color)) return true;
	}
	color[n] = 2;
	return false;
}

static bool AcyclicGraph(const std::string& glsl)
{
	gs::Parser parser(glsl);
	gs::Program* prog = parser.Parse();
	if (!prog) return false;
	std::map<std::string, std::set<std::string> > edges;
	std::set<std::string> names;
	for (std::map<std::string, gs::Function*>::iterator it = prog->funcs.begin(); it != prog->funcs.end(); ++it)
	{
		// key is name/arity; use the plain function name for the graph.
		const std::string& key = it->first;
		size_t sl = key.rfind('/');
		std::string nm = sl == std::string::npos ? key : key.substr(0, sl);
		names.insert(nm);
	}
	for (std::map<std::string, gs::Function*>::iterator it = prog->funcs.begin(); it != prog->funcs.end(); ++it)
	{
		const std::string& key = it->first;
		size_t sl = key.rfind('/');
		std::string nm = sl == std::string::npos ? key : key.substr(0, sl);
		std::set<std::string> calls;
		CollectCallsStmt(it->second->body, calls);
		std::set<std::string> kept;
		for (std::set<std::string>::iterator ci = calls.begin(); ci != calls.end(); ++ci)
			if (names.count(*ci)) kept.insert(*ci);
		edges[nm].insert(kept.begin(), kept.end());
	}
	std::map<std::string, int> color;
	for (std::set<std::string>::iterator it = names.begin(); it != names.end(); ++it) color[*it] = 0;
	for (std::set<std::string>::iterator it = names.begin(); it != names.end(); ++it)
		if (color[*it] == 0 && GraphHasCycle(*it, edges, color)) return false;
	return true;
}

// Independent CPU references for the shallow, terminating materials.
static double RefSum(double n) { return n < 0.5 ? 0.0 : n + RefSum(n - 1.0); }
static double RefFib(double n) { if (n < 2.0) return n; double a = RefFib(n - 1.0); return a + RefFib(n - 2.0); }
static double RefG(double n) { if (n <= 0.0) return 1.0; return RefG(n - 1.0) + 1.0; }
static double RefH(double n) { if (n <= 0.0) return 0.0; return RefG(n) + RefH(n - 1.0); }
static double RefMultiply(double n) { if (n <= 0.0) return 1.0; double p = n * 10.0; return p + RefMultiply(n - 1.0) * 2.0 + RefMultiply(n - 0.5); }

// ============================================================================================
// Cases
// ============================================================================================

static int case_sum() {
	const char* src = "float sum(float n){ if(n<0.5) return 0.0; return n+sum(n-1.0); }"
	                  "float4 main():COLOR0{ return float4(sum(3.0),0.0,0.0,1.0); }";
	double o[4];
	TASK_CHECK(RunMaterial(src, 16, o));
	TASK_CHECK(Near(o[0], RefSum(3.0)));
	TASK_CHECK(Near(o[1],0)&&Near(o[2],0)&&Near(o[3],1));
	return 0;
}

static int case_two_child_sibling() {
	const char* src = "float fib(float n){ if(n<2.0) return n; float a=fib(n-1.0); float b=a+fib(n-2.0); return b; }"
	                  "float4 main():COLOR0{ return float4(fib(6.0),0.0,0.0,1.0); }";
	double o[4];
	TASK_CHECK(RunMaterial(src, 64, o));
	TASK_CHECK(Near(o[0], RefFib(6.0)));
	return 0;
}

static int case_mutual() {
	const char* src = "float g(float n){ if(n<=0.0) return 1.0; return g(n-1.0)+1.0; }"
	                  "float h(float n){ if(n<=0.0) return 0.0; return g(n)+h(n-1.0); }"
	                  "float4 main():COLOR0{ return float4(h(3.0),0.0,0.0,1.0); }";
	double o[4];
	TASK_CHECK(RunMaterial(src, 64, o));
	TASK_CHECK(Near(o[0], RefH(3.0)));
	return 0;
}

static int case_mod_builtin() {
	// A HLSL `%` (floating mod) inside a recursive component needs the support library, which
	// the lowering must register so it is emitted.
	const char* src = "float f(float n){ float a=n%2.0; if(n<=0.0) return a; return a+f(n-1.0); }"
	                  "float4 main():COLOR0{ return float4(f(2.0),0.0,0.0,1.0); }";
	double o[4];
	TASK_CHECK(RunMaterial(src, 16, o));
	// f(0)=0%2=0; f(1)=1%2+0=1; f(2)=2%2+1=0+1=1
	TASK_CHECK(Near(o[0], 1.0));
	return 0;
}

static int case_overloads() {
	const char* src = "float f(float n){ if(n<=0.0) return 0.0; return n+f(n-1.0); }"
	                  "float f(float n,float m){ if(m<=0.0) return 0.0; return n+f(n,m-1.0); }"
	                  "float4 main():COLOR0{ return float4(f(2.0)+f(1.0,2.0),0.0,0.0,1.0); }";
	double o[4];
	TASK_CHECK(RunMaterial(src, 64, o));
	TASK_CHECK(Near(o[0], 3.0 + 2.0));
	return 0;
}

static int case_loop_restore() {
	const char* src = "float f(float n){ float a=0.0; for(int i=0;i<3;i++){ if(i==1) continue; a+=float(i); if(a>5.0) break; }"
	                  " if(n<=0.0) return a; return a+f(n-1.0); }"
	                  "float4 main():COLOR0{ return float4(f(2.0),0.0,0.0,1.0); }";
	double o[4];
	TASK_CHECK(RunMaterial(src, 64, o));
	// loop: i=0 -> a+=0; i=1 continue; i=2 -> a+=2; a==2; each level 2, depth 3 => 6
	TASK_CHECK(Near(o[0], 6.0));
	return 0;
}

static int case_loop_condition() {
	const char* src = "float f(float n){ if(n<=0.0) return 0.0; float s=0.0;"
	                  " for(float i=0.0; i<f(n-1.0)+2.0; i+=1.0){ s+=1.0; } return s+(n-1.0); }"
	                  "float4 main():COLOR0{ return float4(f(3.0),0.0,0.0,1.0); }";
	double o[4];
	TASK_CHECK(RunMaterial(src, 64, o));
	// f0=0; f1: s=2 -> 2; f2: s=4 ->5; f3: s=7 ->9
	TASK_CHECK(Near(o[0], 9.0));
	return 0;
}

static int case_short_circuit() {
	const char* src = "float f(float n){ if(n<=0.0) return 0.0; return n+f(n-1.0); }"
	                  "float4 main():COLOR0{ float a=1.0; bool b=(a>100.0)&&(f(5.0)>0.0);"
	                  " bool c=(a>0.0)||(f(5.0)>0.0); return float4((b?1.0:0.0)+(c?2.0:0.0),0.0,0.0,1.0); }";
	double o[4];
	TASK_CHECK(RunMaterial(src, 64, o));
	TASK_CHECK(Near(o[0], 2.0));
	return 0;
}

static int case_multiple_calls() {
	const char* src = "float f(float n){ if(n<=0.0) return 1.0; float p=n*10.0; return p+f(n-1.0)*2.0+f(n-0.5); }"
	                  "float4 main():COLOR0{ return float4(f(2.0),0.0,0.0,1.0); }";
	double o[4];
	TASK_CHECK(RunMaterial(src, 64, o));
	TASK_CHECK(Near(o[0], RefMultiply(2.0)));
	return 0;
}

static int case_exact_depth() {
	const char* src = "float sum(float n){ if(n<0.5) return 0.0; return n+sum(n-1.0); }"
	                  "float4 main():COLOR0{ return float4(sum(3.0),0.0,0.0,1.0); }";
	double ok[4], ov[4];
	TASK_CHECK(RunMaterial(src, 4, ok));
	TASK_CHECK(Near(ok[0], 6.0));
	TASK_CHECK(RunMaterial(src, 3, ov));
	TASK_CHECK(Near(ov[0],1)&&Near(ov[1],0)&&Near(ov[2],1)&&Near(ov[3],1));
	return 0;
}

static int case_overflow_color() {
	const char* src = "float f(float n){ if(n<=0.0) return 0.0; return 1.0+f(n-1.0); }"
	                  "float4 main():COLOR0{ return float4(f(10.0),0.0,0.0,1.0); }";
	double o[4];
	TASK_CHECK(RunMaterial(src, 2, o));
	TASK_CHECK(Near(o[0],1)&&Near(o[1],0)&&Near(o[2],1)&&Near(o[3],1));
	return 0;
}

static int case_two_invocations_no_leak() {
	const char* src = "float f(float n){ if(n<=0.0) return 1.0; return f(n-1.0)+n; }"
	                  "float4 main():COLOR0{ float a=f(2.0); float b=f(4.0); return float4(a,b,0.0,1.0); }";
	double o[4];
	TASK_CHECK(RunMaterial(src, 64, o));
	TASK_CHECK(Near(o[0], 4.0));   // 1+1+2
	TASK_CHECK(Near(o[1], 11.0));  // 1+1+2+3+4
	return 0;
}

static int case_nested_components() {
	const char* src = "float g(float n){ if(n<=0.0) return 1.0; return g(n-1.0)+1.0; }"
	                  "float h(float n){ if(n<=0.0) return 0.0; return g(n)+h(n-1.0); }"
	                  "float4 main():COLOR0{ return float4(h(3.0),0.0,0.0,1.0); }";
	double o[4];
	TASK_CHECK(RunMaterial(src, 64, o));
	TASK_CHECK(Near(o[0], RefH(3.0)));
	return 0;
}

static int case_depth_not_copied() {
	const char* src = "float f(float n){ float a=0.0; for(int i=0;i<2;i++){ a+=1.0; } if(n<=0.0) return a; return a+f(n-1.0); }"
	                  "float4 main():COLOR0{ return float4(f(3.0),0.0,0.0,1.0); }";
	Compiled c8 = Compile(src, 8), c32 = Compile(src, 32);
	TASK_CHECK(c8.translated && c32.translated);
	int s8 = 0, s32 = 0;
	for (size_t i = 0; i < c8.shader.size(); ++i) if (c8.shader[i] == ';') ++s8;
	for (size_t i = 0; i < c32.shader.size(); ++i) if (c32.shader[i] == ';') ++s32;
	TASK_CHECK(s8 == s32);
	TASK_CHECK(AcyclicGraph(c8.shader));
	TASK_CHECK(AcyclicGraph(c32.shader));
	double o[4];
	TASK_CHECK(RunMaterial(src, 8, o));
	TASK_CHECK(Near(o[0], 8.0));
	return 0;
}

static int case_repeated_fragment_reset() {
	// Exact-depth success material invoked several times: the depth counter and overflow flag
	// must reset, so every invocation succeeds identically.
	const char* src = "float sum(float n){ if(n<0.5) return 0.0; return n+sum(n-1.0); }"
	                  "float4 main():COLOR0{ return float4(sum(3.0),0.0,0.0,1.0); }";
	Compiled c = Compile(src, 4);
	TASK_CHECK(c.translated);
	double o[4]; bool same=false; std::string err;
	TASK_CHECK(gs::ExecuteRepeated(c.shader, 3, o, same, err));
	TASK_CHECK(same);
	TASK_CHECK(Near(o[0], 6.0));
	return 0;
}

static int case_acyclic_graph() {
	const char* src = "float g(float n){ if(n<=0.0) return 1.0; return g(n-1.0)+1.0; }"
	                  "float h(float n){ if(n<=0.0) return 0.0; return h(n-1.0)+g(n); }"
	                  "float4 main():COLOR0{ return float4(h(2.0),0.0,0.0,1.0); }";
	Compiled c = Compile(src, 16);
	TASK_CHECK(c.translated);
	TASK_CHECK(AcyclicGraph(c.shader));
	return 0;
}

static int case_nonrecursive_compat() {
	const char* src = "uniform float gain; float shade(float x){return x*x+0.5;}"
	                  "float4 main():COLOR0{return float4(shade(gain),gain*2.0,0.25,1.0);}";
	Compiled a = Compile(src, 8);
	TASK_CHECK(a.translated);
	ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	TASK_CHECK(Hlsl2Glsl_Parse(h, src, ETargetGLSL_120, 0, 0));
	TASK_CHECK(Hlsl2Glsl_Translate(h, "main", ETargetGLSL_120, 0));
	TASK_CHECK(a.shader == std::string(Hlsl2Glsl_GetShader(h)));
	int n = Hlsl2Glsl_GetUniformCount(h);
	TASK_CHECK(n == 1);
	const ShUniformInfo* u = Hlsl2Glsl_GetUniformInfo(h);
	TASK_CHECK(u && std::string(u[0].name) == "gain" && u[0].type == EShTypeFloat && u[0].arraySize == 0);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

static int case_plain_recursion_diagnostic() {
	const char* src = "float sum(float n){ if(n<0.5) return 0.0; return n+sum(n-1.0); }"
	                  "float4 main():COLOR0{ return float4(sum(3.0),0.0,0.0,1.0); }";
	ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	TASK_CHECK(Hlsl2Glsl_Parse(h, src, ETargetGLSL_120, 0, 0));
	int tr = Hlsl2Glsl_Translate(h, "main", ETargetGLSL_120, 0);
	TASK_CHECK(tr == 0);
	std::string log = Hlsl2Glsl_GetInfoLog(h);
	TASK_CHECK(log.find("cycle") != std::string::npos || log.find("recursi") != std::string::npos);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

static int case_invalid_depth() {
	const char* src = "float4 main():COLOR0{return float4(1.0,0,0,1);}";
	ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	TASK_CHECK(Hlsl2Glsl_ParseBoundedRecursion(h, src, 0, ETargetGLSL_120, 0, 0) == 0);
	TASK_CHECK(Hlsl2Glsl_ParseBoundedRecursion(h, src, 65, ETargetGLSL_120, 0, 0) == 0);
	TASK_CHECK(Hlsl2Glsl_ParseBoundedRecursion(h, src, 1, ETargetGLSL_120, 0, 0) == 1);
	Hlsl2Glsl_DestructCompiler(h);
	return 0;
}

const struct task_case task_cases[] = {
	{ "lowering", "sum", case_sum },
	{ "lowering", "two_child_sibling", case_two_child_sibling },
	{ "lowering", "mutual", case_mutual },
	{ "lowering", "overloads", case_overloads },
	{ "lowering", "mod_builtin", case_mod_builtin },
	{ "continuations", "loop_restore", case_loop_restore },
	{ "continuations", "loop_condition", case_loop_condition },
	{ "continuations", "short_circuit", case_short_circuit },
	{ "continuations", "multiple_calls", case_multiple_calls },
	{ "limits", "exact_depth", case_exact_depth },
	{ "limits", "overflow_color", case_overflow_color },
	{ "limits", "two_invocations_no_leak", case_two_invocations_no_leak },
	{ "limits", "nested_components", case_nested_components },
	{ "limits", "depth_not_copied", case_depth_not_copied },
	{ "limits", "acyclic_graph", case_acyclic_graph },
	{ "limits", "repeated_fragment_reset", case_repeated_fragment_reset },
	{ "compat", "nonrecursive", case_nonrecursive_compat },
	{ "compat", "plain_recursion_diagnostic", case_plain_recursion_diagnostic },
	{ "compat", "invalid_depth", case_invalid_depth },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
