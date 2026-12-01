// A small, independent GLSL 120 interpreter used by the bounded-recursion
// tests to execute the actual production-generated shader source. It is not a
// second material compiler: it only evaluates the restricted GLSL subset that
// hlsl2glsl emits for the supported value types.
//
// Supported: float/int/bool scalars and 2..4 component vectors, arrays of
// those, functions (including calls between them), swizzles as rvalue and
// lvalue, indexing, constructors, arithmetic/comparison/logical operators,
// if/for/while/do/break/continue/return, uniforms and gl_FragData.
//
// It is deliberately self-contained (C++11, no external dependency).

#ifndef TASK_GLSL_EXEC_H
#define TASK_GLSL_EXEC_H

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace gex {

struct ExecError : public std::runtime_error
{
	explicit ExecError(const std::string& m) : std::runtime_error(m) { }
};

enum Base { BF, BI, BB };

struct Val
{
	Base base;
	int rows;
	double c[4];

	Val() : base(BF), rows(1) { c[0] = c[1] = c[2] = c[3] = 0.0; }
};

inline Val MakeVal(Base b, int r)
{
	Val v;
	v.base = b;
	v.rows = r;
	for (int i = 0; i < 4; ++i) v.c[i] = 0.0;
	return v;
}
inline Val MakeFloat(double x) { Val v; v.base = BF; v.rows = 1; v.c[0] = x; return v; }
inline Val MakeInt(int x) { Val v; v.base = BI; v.rows = 1; v.c[0] = (double)x; return v; }
inline Val MakeBool(bool x) { Val v; v.base = BB; v.rows = 1; v.c[0] = x ? 1.0 : 0.0; return v; }

inline bool Truthy(const Val& v)
{
	for (int i = 0; i < v.rows; ++i)
		if (v.c[i] != 0.0) return true;
	return false;
}
inline int AsInt(double x) { return (int)x; }

inline long long IntTrunc(double x) { return (long long)x; }

// ---------------------------------------------------------------------------
// Lexer
// ---------------------------------------------------------------------------

struct Token
{
	enum Kind { Ident, Number, Sym, End } kind;
	std::string text;
	double num;
	bool isInt;
	Token() : kind(End), num(0), isInt(false) { }
};

class Lexer
{
public:
	explicit Lexer(const std::string& s) : src(s), pos(0) { }

	Token next()
	{
		skipSpace();
		Token t;
		if (pos >= src.size()) { t.kind = Token::End; return t; }
		char c = src[pos];
		if (isIdentStart(c)) {
			size_t start = pos;
			while (pos < src.size() && isIdentChar(src[pos])) ++pos;
			t.kind = Token::Ident;
			t.text = src.substr(start, pos - start);
			return t;
		}
		if (isdigit((unsigned char)c) || (c == '.' && pos + 1 < src.size() && isdigit((unsigned char)src[pos + 1]))) {
			size_t start = pos;
			bool isInt = true;
			while (pos < src.size() && isdigit((unsigned char)src[pos])) ++pos;
			if (pos < src.size() && src[pos] == '.') {
				isInt = false;
				++pos;
				while (pos < src.size() && isdigit((unsigned char)src[pos])) ++pos;
			}
			if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
				isInt = false;
				++pos;
				if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) ++pos;
				while (pos < src.size() && isdigit((unsigned char)src[pos])) ++pos;
			}
			t.kind = Token::Number;
			t.text = src.substr(start, pos - start);
			t.num = atof(t.text.c_str());
			t.isInt = isInt;
			return t;
		}
		// operators
		static const char* twoChar[] = { "==", "!=", "<=", ">=", "&&", "||", "^^", "+=", "-=", "*=", "/=", "++", "--", "<<" };
		for (size_t i = 0; i < sizeof(twoChar) / sizeof(twoChar[0]); ++i) {
			if (src.compare(pos, 2, twoChar[i]) == 0) {
				t.kind = Token::Sym;
				t.text = twoChar[i];
				pos += 2;
				return t;
			}
		}
		t.kind = Token::Sym;
		t.text = std::string(1, c);
		++pos;
		return t;
	}

	void skipSpace()
	{
		for (;;) {
			while (pos < src.size() && isspace((unsigned char)src[pos])) ++pos;
			if (pos < src.size() && src[pos] == '#') {
				while (pos < src.size() && src[pos] != '\n') ++pos;
				continue;
			}
			if (src.compare(pos, 2, "//") == 0) {
				while (pos < src.size() && src[pos] != '\n') ++pos;
				continue;
			}
			if (src.compare(pos, 2, "/*") == 0) {
				pos += 2;
				while (pos + 1 < src.size() && !(src[pos] == '*' && src[pos + 1] == '/')) ++pos;
				pos += 2;
				continue;
			}
			break;
		}
	}

private:
	static bool isIdentStart(char c) { return isalpha((unsigned char)c) || c == '_'; }
	static bool isIdentChar(char c) { return isalnum((unsigned char)c) || c == '_'; }

	std::string src;
	size_t pos;
};

// ---------------------------------------------------------------------------
// Types
// ---------------------------------------------------------------------------

struct Type
{
	Base base;
	int rows;
	Type() : base(BF), rows(1) { }
	Type(Base b, int r) : base(b), rows(r) { }
	bool isVoid() const { return rows == 0; }
};

inline bool IsTypeName(const std::string& s)
{
	static const char* names[] = {
		"float", "int", "bool", "void",
		"vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4",
		"bvec2", "bvec3", "bvec4", "mat2", "mat3", "mat4"
	};
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
		if (s == names[i]) return true;
	return false;
}

inline Type ParseTypeName(const std::string& s)
{
	if (s == "void") return Type(BF, 0);
	if (s == "float") return Type(BF, 1);
	if (s == "int") return Type(BI, 1);
	if (s == "bool") return Type(BB, 1);
	if (s.size() >= 4 && s.compare(0, 3, "vec") == 0) return Type(BF, s[3] - '0');
	if (s.size() >= 5 && s.compare(0, 4, "ivec") == 0) return Type(BI, s[4] - '0');
	if (s.size() >= 5 && s.compare(0, 4, "bvec") == 0) return Type(BB, s[4] - '0');
	return Type(BF, 1);
}

// ---------------------------------------------------------------------------
// AST
// ---------------------------------------------------------------------------

struct Expr;
struct Stmt;
typedef std::shared_ptr<Expr> ExprPtr;
typedef std::shared_ptr<Stmt> StmtPtr;

struct Expr
{
	enum Kind { Literal, Var, Field, Index, Call, Unary, Binary, Ternary, Assign, Comma } kind;
	Val literal;
	std::string name;
	std::vector<std::string> fields;
	ExprPtr a, b, c;
	std::vector<ExprPtr> args;
	std::string op;

	Expr(Kind k) : kind(k) { }
};

struct Stmt
{
	enum Kind { Block, Decl, ExprStmt, If, For, While, DoWhile, Break, Continue, Return, Empty } kind;
	std::vector<StmtPtr> body;
	std::vector<StmtPtr> elseBody;
	// declaration
	Type declType;
	struct Declarator { std::string name; int arraySize; ExprPtr init; };
	std::vector<Declarator> declarators;
	// control
	ExprPtr cond;
	ExprPtr incr;
	StmtPtr init;
	ExprPtr expr;

	Stmt(Kind k) : kind(k), arraySize(0) { }
	int arraySize;
};

struct FunctionDef
{
	Type ret;
	std::string name;
	std::vector<std::pair<Type, std::string> > params;
	StmtPtr body;
	bool defined;
	FunctionDef() : defined(false) { }
};

// ---------------------------------------------------------------------------
// Parser
// ---------------------------------------------------------------------------

class Parser
{
public:
	explicit Parser(const std::string& src) : lex(src), curSet(false)
	{
		advance();
	}

	void parseProgram(std::map<std::string, FunctionDef>& funcs,
	                  std::vector<StmtPtr>& globals,
	                  std::map<std::string, Type>& uniformTypes,
	                  std::vector<std::string>& uniformOrder)
	{
		while (cur.kind != Token::End) {
			if (cur.kind == Token::Sym && cur.text == ";") { advance(); continue; }
			parseExternal(funcs, globals, uniformTypes, uniformOrder);
		}
	}

private:
	Lexer lex;
	Token cur;
	bool curSet;

	void advance() { cur = lex.next(); curSet = true; }

	bool isSym(const char* s) const { return cur.kind == Token::Sym && cur.text == s; }
	bool isIdent(const char* s) const { return cur.kind == Token::Ident && cur.text == s; }

	void expectSym(const char* s)
	{
		if (!isSym(s)) throw ExecError(std::string("expected '") + s + "' but got '" + cur.text + "'");
		advance();
	}
	void expectIdent(std::string& out)
	{
		if (cur.kind != Token::Ident) throw ExecError("expected identifier");
		out = cur.text;
		advance();
	}

	void skipQualifiers()
	{
		for (;;) {
			if (cur.kind == Token::Ident && (cur.text == "const" || cur.text == "uniform" ||
			    cur.text == "in" || cur.text == "out" || cur.text == "inout" ||
			    cur.text == "highp" || cur.text == "mediump" || cur.text == "lowp" ||
			    cur.text == "invariant" || cur.text == "attribute" || cur.text == "varying")) {
				advance();
				continue;
			}
			break;
		}
	}

	Type parseTypeTok()
	{
		if (cur.kind != Token::Ident || !IsTypeName(cur.text))
			throw ExecError("expected type, got '" + cur.text + "'");
		std::string t = cur.text;
		advance();
		return ParseTypeName(t);
	}

	void parseExternal(std::map<std::string, FunctionDef>& funcs,
	                   std::vector<StmtPtr>& globals,
	                   std::map<std::string, Type>& uniformTypes,
	                   std::vector<std::string>& uniformOrder)
	{
		bool isUniform = false;
		while (cur.kind == Token::Ident && (cur.text == "const" || cur.text == "uniform" ||
		       cur.text == "highp" || cur.text == "mediump" || cur.text == "lowp" ||
		       cur.text == "attribute" || cur.text == "varying")) {
			if (cur.text == "uniform") isUniform = true;
			advance();
		}

		Type t = parseTypeTok();
		if (cur.kind != Token::Ident)
			throw ExecError("expected name after type, got '" + cur.text + "'");
		std::string name = cur.text;
		advance();

		if (isSym("(")) {
			FunctionDef fn;
			fn.ret = t;
			fn.name = name;
			advance();
			if (!isSym(")")) {
				for (;;) {
					skipQualifiers();
					Type pt = parseTypeTok();
					std::string pn;
					expectIdent(pn);
					fn.params.push_back(std::make_pair(pt, pn));
					if (isSym(",")) { advance(); continue; }
					break;
				}
			}
			expectSym(")");
			if (isSym(";")) { advance(); funcs[name] = fn; return; }
			if (!isSym("{")) throw ExecError("expected function body");
			fn.body = parseBlock();
			fn.defined = true;
			funcs[name] = fn;
			return;
		}

		// Global variable declaration(s).
		for (;;) {
			StmtPtr decl(new Stmt(Stmt::Decl));
			decl->declType = t;
			Stmt::Declarator d;
			d.name = name;
			d.arraySize = 0;
			if (isSym("[")) {
				advance();
				if (cur.kind != Token::Number) throw ExecError("array size must be a literal");
				d.arraySize = (int)cur.num;
				advance();
				expectSym("]");
			}
			if (isSym("=")) { advance(); d.init = parseAssign(); }
			decl->declarators.push_back(d);
			globals.push_back(decl);
			if (isUniform) {
				uniformTypes[name] = t;
				uniformOrder.push_back(name);
			}
			if (isSym(",")) {
				advance();
				if (cur.kind != Token::Ident) throw ExecError("expected declaration name");
				name = cur.text;
				advance();
				continue;
			}
			break;
		}
		expectSym(";");
	}

	StmtPtr parseBlock()
	{
		expectSym("{");
		StmtPtr s(new Stmt(Stmt::Block));
		while (!isSym("}")) {
			if (cur.kind == Token::End) throw ExecError("unterminated block");
			s->body.push_back(parseStmt());
		}
		expectSym("}");
		return s;
	}

	StmtPtr parseStmt()
	{
		if (isSym("{")) return parseBlock();
		if (isSym(";")) { advance(); return StmtPtr(new Stmt(Stmt::Empty)); }
		if (isIdent("if")) return parseIf();
		if (isIdent("for")) return parseFor();
		if (isIdent("while")) return parseWhile();
		if (isIdent("do")) return parseDoWhile();
		if (isIdent("break")) { advance(); expectSym(";"); return StmtPtr(new Stmt(Stmt::Break)); }
		if (isIdent("continue")) { advance(); expectSym(";"); return StmtPtr(new Stmt(Stmt::Continue)); }
		if (isIdent("return")) {
			advance();
			StmtPtr s(new Stmt(Stmt::Return));
			if (!isSym(";")) s->expr = parseExpr();
			expectSym(";");
			return s;
		}
		if (isIdent("discard")) { advance(); expectSym(";"); throw ExecError("discard is not supported"); }

		// Declaration?
		{
			size_t save = 0; (void)save;
			if (cur.kind == Token::Ident) {
				std::string t = cur.text;
				if (t == "const") {
					// peek: it is a declaration if a type follows
					// handle const type name
					advance();
					Type ty = parseTypeTok();
					return parseLocalDecl(ty);
				}
				if (IsTypeName(t) && t != "void")
					return parseLocalDecl(parseTypeTok());
			}
		}

		StmtPtr s(new Stmt(Stmt::ExprStmt));
		s->expr = parseExpr();
		expectSym(";");
		return s;
	}

	StmtPtr parseLocalDecl(Type t)
	{
		StmtPtr s(new Stmt(Stmt::Decl));
		s->declType = t;
		for (;;) {
			Stmt::Declarator d;
			expectIdent(d.name);
			d.arraySize = 0;
			if (isSym("[")) {
				advance();
				if (cur.kind != Token::Number) throw ExecError("array size must be a literal");
				d.arraySize = (int)cur.num;
				advance();
				expectSym("]");
			}
			if (isSym("=")) { advance(); d.init = parseAssign(); }
			s->declarators.push_back(d);
			if (isSym(",")) { advance(); continue; }
			break;
		}
		expectSym(";");
		return s;
	}

	StmtPtr parseIf()
	{
		advance();
		expectSym("(");
		StmtPtr s(new Stmt(Stmt::If));
		s->cond = parseExpr();
		expectSym(")");
		s->body.push_back(parseStmt());
		if (isIdent("else")) {
			advance();
			s->elseBody.push_back(parseStmt());
		}
		return s;
	}

	StmtPtr parseFor()
	{
		advance();
		expectSym("(");
		StmtPtr s(new Stmt(Stmt::For));
		// init
		if (isSym(";")) {
			advance();
		} else if (cur.kind == Token::Ident && (cur.text == "const" || IsTypeName(cur.text))) {
			if (cur.text == "const") { advance(); }
			Type t = parseTypeTok();
			s->init = parseLocalDecl(t);
		} else {
			StmtPtr init(new Stmt(Stmt::ExprStmt));
			init->expr = parseExpr();
			expectSym(";");
			s->init = init;
		}
		if (!isSym(";")) s->cond = parseExpr();
		expectSym(";");
		if (!isSym(")")) s->incr = parseExpr();
		expectSym(")");
		s->body.push_back(parseStmt());
		return s;
	}

	StmtPtr parseWhile()
	{
		advance();
		expectSym("(");
		StmtPtr s(new Stmt(Stmt::While));
		s->cond = parseExpr();
		expectSym(")");
		s->body.push_back(parseStmt());
		return s;
	}

	StmtPtr parseDoWhile()
	{
		advance();
		StmtPtr s(new Stmt(Stmt::DoWhile));
		s->body.push_back(parseStmt());
		if (!isIdent("while")) throw ExecError("expected while after do body");
		advance();
		expectSym("(");
		s->cond = parseExpr();
		expectSym(")");
		expectSym(";");
		return s;
	}

	// --- expressions ---------------------------------------------------
	ExprPtr parseExpr()
	{
		ExprPtr e = parseAssign();
		while (isSym(",")) {
			advance();
			ExprPtr n(new Expr(Expr::Comma));
			n->a = e;
			n->b = parseAssign();
			e = n;
		}
		return e;
	}

	ExprPtr parseAssign()
	{
		ExprPtr lhs = parseTernary();
		static const char* ops[] = { "=", "+=", "-=", "*=", "/=", "%=" };
		for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); ++i) {
			if (isSym(ops[i])) {
				advance();
				ExprPtr n(new Expr(Expr::Assign));
				n->op = ops[i];
				n->a = lhs;
				n->b = parseAssign();
				return n;
			}
		}
		return lhs;
	}

	ExprPtr parseTernary()
	{
		ExprPtr cond = parseBinary(0);
		if (isSym("?")) {
			advance();
			ExprPtr n(new Expr(Expr::Ternary));
			n->a = cond;
			n->b = parseAssign();
			expectSym(":");
			n->c = parseAssign();
			return n;
		}
		return cond;
	}

	static int Prec(const std::string& op)
	{
		if (op == "||") return 1;
		if (op == "^^") return 2;
		if (op == "&&") return 3;
		if (op == "|") return 4;
		if (op == "^") return 5;
		if (op == "&") return 6;
		if (op == "==" || op == "!=") return 7;
		if (op == "<" || op == ">" || op == "<=" || op == ">=") return 8;
		if (op == "+" || op == "-") return 9;
		if (op == "*" || op == "/" || op == "%") return 10;
		return -1;
	}

	ExprPtr parseBinary(int minPrec)
	{
		ExprPtr lhs = parseUnary();
		for (;;) {
			if (cur.kind != Token::Sym) break;
			int prec = Prec(cur.text);
			if (prec < minPrec) break;
			std::string op = cur.text;
			advance();
			ExprPtr rhs = parseBinary(prec + 1);
			ExprPtr n(new Expr(Expr::Binary));
			n->op = op;
			n->a = lhs;
			n->b = rhs;
			lhs = n;
		}
		return lhs;
	}

	ExprPtr parseUnary()
	{
		if (isSym("-") || isSym("!") || isSym("+") || isSym("++") || isSym("--") || isSym("~")) {
			std::string op = cur.text;
			advance();
			ExprPtr n(new Expr(Expr::Unary));
			n->op = op;
			n->a = parseUnary();
			return n;
		}
		return parsePostfix();
	}

	ExprPtr parsePostfix()
	{
		ExprPtr e = parsePrimary();
		for (;;) {
			if (isSym(".")) {
				advance();
				if (cur.kind != Token::Ident) throw ExecError("expected field after '.'");
				ExprPtr n(new Expr(Expr::Field));
				n->a = e;
				std::string f = cur.text;
				advance();
				for (size_t i = 0; i < f.size(); ++i)
					n->fields.push_back(std::string(1, f[i]));
				e = n;
				continue;
			}
			if (isSym("[")) {
				advance();
				ExprPtr n(new Expr(Expr::Index));
				n->a = e;
				n->b = parseExpr();
				expectSym("]");
				e = n;
				continue;
			}
			if (isSym("++") || isSym("--")) {
				std::string op = cur.text;
				advance();
				ExprPtr n(new Expr(Expr::Unary));
				n->op = "post" + op;
				n->a = e;
				e = n;
				continue;
			}
			break;
		}
		return e;
	}

	ExprPtr parsePrimary()
	{
		if (cur.kind == Token::Number) {
			ExprPtr n(new Expr(Expr::Literal));
			if (cur.isInt) n->literal = MakeInt((int)cur.num);
			else n->literal = MakeFloat(cur.num);
			advance();
			return n;
		}
		if (isSym("(")) {
			advance();
			ExprPtr e = parseExpr();
			expectSym(")");
			return e;
		}
		if (cur.kind == Token::Ident) {
			std::string name = cur.text;
			if (name == "true" || name == "false") {
				ExprPtr n(new Expr(Expr::Literal));
				n->literal = MakeBool(name == "true");
				advance();
				return n;
			}
			advance();
			if (isSym("(")) {
				advance();
				ExprPtr n(new Expr(Expr::Call));
				n->name = name;
				if (!isSym(")")) {
					for (;;) {
						n->args.push_back(parseAssign());
						if (isSym(",")) { advance(); continue; }
						break;
					}
				}
				expectSym(")");
				return n;
			}
			ExprPtr n(new Expr(Expr::Var));
			n->name = name;
			return n;
		}
		throw ExecError("unexpected token '" + cur.text + "' in expression");
	}
};

// ---------------------------------------------------------------------------
// Runtime values / environment
// ---------------------------------------------------------------------------

struct Var
{
	Type type;
	bool isArray;
	int arraySize;
	std::vector<Val> elems;

	Var() : isArray(false), arraySize(0) { }
};

struct Ref
{
	bool valid;
	Var* var;
	int elem;
	bool whole;
	bool arrayLevel;   // true until the array element has been selected
	int comps[4];
	int ncomp;
	Ref() : valid(false), var(0), elem(0), whole(true), arrayLevel(false), ncomp(0) { }
};

struct Frame
{
	std::vector<std::map<std::string, Var> > scopes;
};

class Interpreter
{
public:
	Interpreter() : globalsInitialized(false), steps(0), stepLimit(4000000), depth(0) { }
	void setStepLimit(long n) { stepLimit = n; }

	void parse(const std::string& src)
	{
		Parser p(src);
		p.parseProgram(functions, globalDecls, uniformTypes, uniformOrder);
	}

	bool isUniform(const std::string& name) const { return uniformTypes.count(name) != 0; }
	Type uniformType(const std::string& name) const
	{
		std::map<std::string, Type>::const_iterator it = uniformTypes.find(name);
		return it == uniformTypes.end() ? Type() : it->second;
	}

	void setUniform(const std::string& name, const Val& v)
	{
		Var var;
		var.type.base = v.base;
		var.type.rows = v.rows;
		var.isArray = false;
		var.elems.push_back(v);
		globals[name] = var;
	}

	// Execute global initializers (if not already), then main().
	void run()
	{
		if (!globalsInitialized) {
			declareGlobals();
			globalsInitialized = true;
			runGlobalInitializers();
		}
		std::map<std::string, FunctionDef>::iterator it = functions.find("main");
		if (it == functions.end() || !it->second.defined)
			throw ExecError("no main() in generated shader");
		FunctionDef& mainFn = it->second;
		if (!mainFn.params.empty()) throw ExecError("main() takes parameters");
		pushScope();
		execStmt(mainFn.body.get());
		popScope();
		if (!globals.count("gl_FragData"))
			throw ExecError("shader did not write gl_FragData");
	}

	Val fragColor(int index = 0)
	{
		std::map<std::string, Var>::iterator it = globals.find("gl_FragData");
		if (it == globals.end() || it->second.arraySize <= index)
			return MakeVal(BF, 4);
		return it->second.elems[index];
	}

private:
	std::map<std::string, FunctionDef> functions;
	std::vector<StmtPtr> globalDecls;
	std::map<std::string, Type> uniformTypes;
	std::vector<std::string> uniformOrder;

	std::map<std::string, Var> globals;
	std::vector<std::map<std::string, Var> > scopes;
	std::vector<std::pair<std::string, ExprPtr> > globalInits;
	bool globalsInitialized;
	long steps;
	long stepLimit;
	int depth;

	void tick()
	{
		if (++steps > stepLimit)
			throw ExecError("execution step limit exceeded (non-terminating shader?)");
	}

	void declareGlobals()
	{
		// gl_FragData is an implicit vec4[4] output.
		Var fd;
		fd.type = Type(BF, 4);
		fd.isArray = true;
		fd.arraySize = 4;
		fd.elems.assign(4, MakeVal(BF, 4));
		globals["gl_FragData"] = fd;

		// Keep host-set uniforms, but make sure every declared uniform exists.
		for (std::map<std::string, Type>::iterator it = uniformTypes.begin(); it != uniformTypes.end(); ++it) {
			if (!globals.count(it->first)) {
				Var v;
				v.type = it->second;
				v.isArray = false;
				Val zero = MakeVal(it->second.base, it->second.rows);
				v.elems.push_back(zero);
				globals[it->first] = v;
			}
		}
	}

	void runGlobalInitializers()
	{
		for (size_t i = 0; i < globalDecls.size(); ++i) {
			Stmt* d = globalDecls[i].get();
			for (size_t k = 0; k < d->declarators.size(); ++k) {
				const Stmt::Declarator& dec = d->declarators[k];
				if (uniformTypes.count(dec.name))
					continue; // host-provided uniform keeps its value (or 0 default)
				Var v;
				v.type = d->declType;
				v.isArray = dec.arraySize > 0;
				v.arraySize = dec.arraySize;
				v.elems.assign(dec.arraySize > 0 ? dec.arraySize : 1, MakeVal(d->declType.base, d->declType.rows));
				if (dec.init) {
					Val val = eval(dec.init.get());
					if (v.isArray) {
						// Array initializer as a constructor is not expected here.
						v.elems[0] = val;
					} else {
						v.elems[0] = convertTo(val, d->declType);
					}
				}
				globals[dec.name] = v;
			}
		}
	}

	void pushScope() { scopes.push_back(std::map<std::string, Var>()); }
	void popScope() { scopes.pop_back(); }
	struct ScopeGuard {
		explicit ScopeGuard(Interpreter* i) : interp(i) { }
		~ScopeGuard() { interp->popScope(); }
		Interpreter* interp;
	};

	Var* lookup(const std::string& name)
	{
		for (size_t i = scopes.size(); i > 0; --i) {
			std::map<std::string, Var>::iterator it = scopes[i - 1].find(name);
			if (it != scopes[i - 1].end()) return &it->second;
		}
		std::map<std::string, Var>::iterator git = globals.find(name);
		if (git != globals.end()) return &git->second;
		return 0;
	}

	static Val convertTo(const Val& v, const Type& t)
	{
		Val r = MakeVal(t.base, t.rows);
		if (v.rows == 1 && t.rows > 1) {
			for (int i = 0; i < t.rows; ++i) r.c[i] = convertComp(v.base, v.c[0], t.base);
		} else {
			for (int i = 0; i < t.rows; ++i)
				r.c[i] = convertComp(v.base, v.c[std::min(i, v.rows - 1)], t.base);
		}
		return r;
	}

	static double convertComp(Base from, double x, Base to)
	{
		if (to == BB) return x != 0.0 ? 1.0 : 0.0;
		if (to == BI) return (double)IntTrunc(x);
		return x;
	}

	// --- lvalues -------------------------------------------------------
	bool resolveRef(Expr* e, Ref& ref)
	{
		if (!e) return false;
		if (e->kind == Expr::Var) {
			Var* v = lookup(e->name);
			if (!v) throw ExecError("unknown variable '" + e->name + "'");
			ref.valid = true;
			ref.var = v;
			ref.elem = 0;
			ref.whole = true;
			ref.arrayLevel = v->isArray;
			ref.ncomp = 0;
			return true;
		}
		if (e->kind == Expr::Index) {
			Ref base;
			if (!resolveRef(e->a.get(), base)) return false;
			Val idxv = eval(e->b.get());
			int idx = AsInt(idxv.c[0]);
			if (base.arrayLevel) {
				if (idx < 0 || idx >= base.var->arraySize) throw ExecError("array index out of range");
				ref.valid = true;
				ref.var = base.var;
				ref.elem = idx;
				ref.whole = true;
				ref.arrayLevel = false;
				ref.ncomp = 0;
				return true;
			}
			// vector component
			if (!base.whole || base.arrayLevel) return false;
			if (idx < 0 || idx >= base.var->type.rows) throw ExecError("vector index out of range");
			ref = base;
			ref.whole = false;
			ref.ncomp = 1;
			ref.comps[0] = idx;
			return true;
		}
		if (e->kind == Expr::Field) {
			Ref base;
			if (!resolveRef(e->a.get(), base)) return false;
			if (!base.whole) return false;
			int comps[4];
			int n = fieldComps(e->fields, comps);
			if (n <= 0) throw ExecError("bad swizzle");
			ref = base;
			ref.whole = false;
			ref.ncomp = n;
			for (int i = 0; i < n; ++i) ref.comps[i] = comps[i];
			return true;
		}
		return false;
	}

	static int fieldIndex(const std::string& f)
	{
		if (f.size() != 1) return -1;
		char c = f[0];
		if (c == 'x' || c == 'r' || c == 's') return 0;
		if (c == 'y' || c == 'g' || c == 't') return 1;
		if (c == 'z' || c == 'b' || c == 'p') return 2;
		if (c == 'w' || c == 'a' || c == 'q') return 3;
		return -1;
	}

	static int fieldComps(const std::vector<std::string>& fields, int out[4])
	{
		for (size_t i = 0; i < fields.size() && i < 4; ++i) {
			int idx = fieldIndex(fields[i]);
			if (idx < 0) return -1;
			out[i] = idx;
		}
		return (int)std::min<size_t>(fields.size(), 4);
	}

	Val readRef(const Ref& ref)
	{
		if (!ref.var) throw ExecError("invalid lvalue read");
		Val base = ref.var->elems[ref.elem];
		if (ref.whole) return base;
		Val r = MakeVal(ref.var->type.base, ref.ncomp);
		for (int i = 0; i < ref.ncomp; ++i) {
			int idx = ref.comps[i];
			if (idx < 0 || idx >= base.rows) throw ExecError("swizzle out of range");
			r.c[i] = base.c[idx];
		}
		return r;
	}

	void writeRef(const Ref& ref, const Val& value)
	{
		if (!ref.var) throw ExecError("invalid lvalue write");
		Val v = value;
		if (!ref.whole) {
			if (v.rows == 1 && ref.ncomp > 1) {
				Val b = MakeVal(v.base, ref.ncomp);
				for (int i = 0; i < ref.ncomp; ++i) b.c[i] = v.c[0];
				v = b;
			}
			if (v.rows != ref.ncomp)
				throw ExecError("swizzle assignment size mismatch");
			// Detect duplicate components: assign left to right from a snapshot.
			Val base = ref.var->elems[ref.elem];
			for (int i = 0; i < ref.ncomp; ++i) {
				int idx = ref.comps[i];
				if (idx < 0 || idx >= base.rows) throw ExecError("swizzle out of range");
				base.c[idx] = v.c[i];
			}
			ref.var->elems[ref.elem] = base;
			return;
		}
		ref.var->elems[ref.elem] = convertTo(v, ref.var->type);
	}

	// --- expression evaluation ----------------------------------------
	Val eval(Expr* e)
	{
		tick();
		switch (e->kind) {
		case Expr::Literal: return e->literal;
		case Expr::Var: {
			Ref ref;
			if (resolveRef(e, ref)) return readRef(ref);
			throw ExecError("unknown variable '" + e->name + "'");
		}
		case Expr::Field: {
			Val base = eval(e->a.get());
			int comps[4];
			int n = fieldComps(e->fields, comps);
			if (n <= 0) throw ExecError("bad swizzle");
			Val r = MakeVal(base.base, n);
			for (int i = 0; i < n; ++i) {
				if (comps[i] >= base.rows) throw ExecError("swizzle out of range");
				r.c[i] = base.c[comps[i]];
			}
			return r;
		}
		case Expr::Index: {
			Ref ref;
			if (resolveRef(e, ref)) return readRef(ref);
			throw ExecError("bad index expression");
		}
		case Expr::Unary: return evalUnary(e);
		case Expr::Binary: return evalBinary(e);
		case Expr::Ternary: {
			Val c = eval(e->a.get());
			return Truthy(c) ? eval(e->b.get()) : eval(e->c.get());
		}
		case Expr::Assign: return evalAssign(e);
		case Expr::Comma: {
			eval(e->a.get());
			return eval(e->b.get());
		}
		case Expr::Call: return evalCall(e);
		}
		throw ExecError("unsupported expression");
	}

	Val evalUnary(Expr* e)
	{
		const std::string& op = e->op;
		if (op == "++" || op == "--" || op == "post++" || op == "post--") {
			Ref ref;
			if (!resolveRef(e->a.get(), ref)) throw ExecError("increment of non-lvalue");
			Val old = readRef(ref);
			Val delta = MakeVal(old.base, old.rows);
			for (int i = 0; i < old.rows; ++i) delta.c[i] = 1.0;
			Val nv = binop(op.find("++") != std::string::npos ? "+" : "-", old, delta);
			writeRef(ref, nv);
			return (op[0] == 'p') ? old : nv;
		}
		if (op == "-") {
			Val a = eval(e->a.get());
			Val r = a;
			for (int i = 0; i < a.rows; ++i) r.c[i] = -a.c[i];
			return r;
		}
		if (op == "+") return eval(e->a.get());
		if (op == "!") {
			Val a = eval(e->a.get());
			Val r = MakeVal(a.base == BB ? BB : BB, a.rows);
			for (int i = 0; i < a.rows; ++i) r.c[i] = a.c[i] == 0.0 ? 1.0 : 0.0;
			return r;
		}
		if (op == "~") {
			Val a = eval(e->a.get());
			Val r = MakeVal(BI, a.rows);
			for (int i = 0; i < a.rows; ++i) r.c[i] = (double)(~AsInt(a.c[i]));
			return r;
		}
		throw ExecError("unsupported unary operator " + op);
	}

	Val evalBinary(Expr* e)
	{
		const std::string& op = e->op;
		if (op == "&&") {
			Val a = eval(e->a.get());
			if (!Truthy(a)) return MakeBool(false);
			return MakeBool(Truthy(eval(e->b.get())));
		}
		if (op == "||") {
			Val a = eval(e->a.get());
			if (Truthy(a)) return MakeBool(true);
			return MakeBool(Truthy(eval(e->b.get())));
		}
		Val a = eval(e->a.get());
		Val b = eval(e->b.get());
		return binop(op, a, b);
	}

	Val binop(const std::string& op, const Val& a0, const Val& b0)
	{
		Val a = a0, b = b0;
		if (op == "==" || op == "!=" || op == "<" || op == ">" || op == "<=" || op == ">=") {
			if (a.rows == 1 && b.rows == 1) {
				bool r = false;
				if (op == "==") r = a.c[0] == b.c[0];
				else if (op == "!=") r = a.c[0] != b.c[0];
				else if (op == "<") r = a.c[0] < b.c[0];
				else if (op == ">") r = a.c[0] > b.c[0];
				else if (op == "<=") r = a.c[0] <= b.c[0];
				else if (op == ">=") r = a.c[0] >= b.c[0];
				return MakeBool(r);
			}
			int rows = std::max(a.rows, b.rows);
			Val r = MakeVal(BB, rows);
			for (int i = 0; i < rows; ++i) {
				double x = a.c[std::min(i, a.rows - 1)];
				double y = b.c[std::min(i, b.rows - 1)];
				bool t = false;
				if (op == "==") t = x == y;
				else if (op == "!=") t = x != y;
				else if (op == "<") t = x < y;
				else if (op == ">") t = x > y;
				else if (op == "<=") t = x <= y;
				else if (op == ">=") t = x >= y;
				r.c[i] = t ? 1.0 : 0.0;
			}
			return r;
		}
		if (op == "^^") {
			int rows = std::max(a.rows, b.rows);
			Val r = MakeVal(BB, rows);
			for (int i = 0; i < rows; ++i)
				r.c[i] = (Truthy(a) != Truthy(b)) ? 1.0 : 0.0;
			return r;
		}

		Base rb;
		if (a.base == BF || b.base == BF) rb = BF;
		else if (a.base == BI || b.base == BI) rb = BI;
		else rb = BB;
		int rows = std::max(a.rows, b.rows);
		if (a.rows != 1 && b.rows != 1 && a.rows != b.rows)
			throw ExecError("vector size mismatch in binary op");
		Val r = MakeVal(rb, rows);
		for (int i = 0; i < rows; ++i) {
			double x = a.c[std::min(i, a.rows - 1)];
			double y = b.c[std::min(i, b.rows - 1)];
			double v = 0;
			if (op == "+") v = x + y;
			else if (op == "-") v = x - y;
			else if (op == "*") v = x * y;
			else if (op == "/") {
				if (rb == BI) v = (y == 0) ? 0 : (double)(IntTrunc(x) / IntTrunc(y));
				else v = x / y;
			} else if (op == "%") {
				long long xi = (long long)x, yi = (long long)y;
				v = (yi == 0) ? 0 : (double)(xi % yi);
			} else throw ExecError("unsupported binary operator " + op);
			if (rb == BI) v = (double)IntTrunc(v);
			r.c[i] = v;
		}
		return r;
	}

	Val evalAssign(Expr* e)
	{
		Ref ref;
		if (!resolveRef(e->a.get(), ref)) throw ExecError("assignment to non-lvalue");
		Val rhs = eval(e->b.get());
		if (e->op == "=") {
			writeRef(ref, rhs);
			return readRef(ref);
		}
		Val old = readRef(ref);
		Val combined = binop(e->op.substr(0, e->op.size() - 1), old, rhs);
		writeRef(ref, combined);
		return readRef(ref);
	}

	Val evalCall(Expr* e)
	{
		const std::string& name = e->name;
		std::vector<Val> args;
		for (size_t i = 0; i < e->args.size(); ++i)
			args.push_back(eval(e->args[i].get()));

		if (IsTypeName(name)) return construct(name, args);

		std::map<std::string, FunctionDef>::iterator fit = functions.find(name);
		if (fit != functions.end()) {
			FunctionDef& fn = fit->second;
			if (fn.params.size() != args.size())
				throw ExecError("argument count mismatch calling " + name);
			if (++depth > 800) throw ExecError("call depth exceeded");
			pushScope();
			ScopeGuard guard(this);
			for (size_t i = 0; i < args.size(); ++i) {
				Var v;
				v.type = fn.params[i].first;
				v.isArray = false;
				v.elems.push_back(convertTo(args[i], v.type));
				scopes.back()[fn.params[i].second] = v;
			}
			Val result;
			try {
				execStmt(fn.body.get());
			} catch (ReturnSignal& rs) {
				result = rs.value;
			}
			--depth;
			if (fn.ret.isVoid()) return MakeVal(BF, 1);
			return convertTo(result, fn.ret);
		}

		return builtin(name, args);
	}

	Val construct(const std::string& name, const std::vector<Val>& args)
	{
		Type t = ParseTypeName(name);
		Val r = MakeVal(t.base, t.rows);
		if (t.rows == 0) return r;
		// Flatten all arguments.
		std::vector<double> flat;
		Base srcBase = args.empty() ? BF : args[0].base;
		for (size_t i = 0; i < args.size(); ++i) {
			for (int k = 0; k < args[i].rows; ++k) {
				flat.push_back(args[i].c[k]);
				if (args[i].base == BF) srcBase = BF;
			}
		}
		if (flat.empty()) return r;
		if (args.size() == 1 && args[0].rows == 1) {
			for (int i = 0; i < t.rows; ++i) r.c[i] = convertComp(args[0].base, flat[0], t.base);
			return r;
		}
		for (int i = 0; i < t.rows; ++i) {
			double x = flat[std::min<size_t>(i, flat.size() - 1)];
			r.c[i] = convertComp(srcBase, x, t.base);
		}
		return r;
	}

	Val builtin(const std::string& name, const std::vector<Val>& a)
	{
		#define ARG(i) (a.size() > (size_t)(i) ? a[i] : MakeVal(BF,1))
		if (name == "mod") return map2(ARG(0), ARG(1), [](double x, double y) {
			if (y == 0) return 0.0;
			return x - y * std::floor(x / y);
		});
		if (name == "equal") return cmp2(ARG(0), ARG(1), 0);
		if (name == "notEqual") return cmp2(ARG(0), ARG(1), 1);
		if (name == "lessThan") return cmp2(ARG(0), ARG(1), 2);
		if (name == "greaterThan") return cmp2(ARG(0), ARG(1), 3);
		if (name == "lessThanEqual") return cmp2(ARG(0), ARG(1), 4);
		if (name == "greaterThanEqual") return cmp2(ARG(0), ARG(1), 5);
		if (name == "not") {
			Val x = ARG(0);
			Val r = MakeVal(BB, x.rows);
			for (int i = 0; i < x.rows; ++i) r.c[i] = x.c[i] == 0.0 ? 1.0 : 0.0;
			return r;
		}
		if (name == "any") {
			Val x = ARG(0);
			bool t = false;
			for (int i = 0; i < x.rows; ++i) t = t || (x.c[i] != 0.0);
			return MakeBool(t);
		}
		if (name == "all") {
			Val x = ARG(0);
			bool t = true;
			for (int i = 0; i < x.rows; ++i) t = t && (x.c[i] != 0.0);
			return MakeBool(t);
		}
		if (name == "abs") return map1(ARG(0), [](double x) { return std::fabs(x); });
		if (name == "sign") return map1(ARG(0), [](double x) { return x > 0 ? 1.0 : (x < 0 ? -1.0 : 0.0); });
		if (name == "floor") return map1(ARG(0), [](double x) { return std::floor(x); });
		if (name == "ceil") return map1(ARG(0), [](double x) { return std::ceil(x); });
		if (name == "fract") return map1(ARG(0), [](double x) { return x - std::floor(x); });
		if (name == "trunc") return map1(ARG(0), [](double x) { return (double)(long long)x; });
		if (name == "round") return map1(ARG(0), [](double x) { return std::floor(x + 0.5); });
		if (name == "sqrt") return map1(ARG(0), [](double x) { return std::sqrt(x); });
		if (name == "inversesqrt") return map1(ARG(0), [](double x) { return 1.0 / std::sqrt(x); });
		if (name == "exp") return map1(ARG(0), [](double x) { return std::exp(x); });
		if (name == "log") return map1(ARG(0), [](double x) { return std::log(x); });
		if (name == "exp2") return map1(ARG(0), [](double x) { return std::pow(2.0, x); });
		if (name == "log2") return map1(ARG(0), [](double x) { return std::log(x) / std::log(2.0); });
		if (name == "sin") return map1(ARG(0), [](double x) { return std::sin(x); });
		if (name == "cos") return map1(ARG(0), [](double x) { return std::cos(x); });
		if (name == "tan") return map1(ARG(0), [](double x) { return std::tan(x); });
		if (name == "asin") return map1(ARG(0), [](double x) { return std::asin(x); });
		if (name == "acos") return map1(ARG(0), [](double x) { return std::acos(x); });
		if (name == "atan") {
			if (a.size() >= 2) return map2st(ARG(0), ARG(1), [](double y, double x) { return std::atan2(y, x); });
			return map1(ARG(0), [](double x) { return std::atan(x); });
		}
		if (name == "radians") return map1(ARG(0), [](double x) { return x * 3.14159265358979323846 / 180.0; });
		if (name == "degrees") return map1(ARG(0), [](double x) { return x * 180.0 / 3.14159265358979323846; });
		if (name == "pow") return map2(ARG(0), ARG(1), [](double x, double y) { return std::pow(x, y); });
		if (name == "min") return map2(ARG(0), ARG(1), [](double x, double y) { return std::min(x, y); });
		if (name == "max") return map2(ARG(0), ARG(1), [](double x, double y) { return std::max(x, y); });
		if (name == "clamp") return map3(ARG(0), ARG(1), ARG(2), [](double x, double lo, double hi) { return std::min(std::max(x, lo), hi); });
		if (name == "mix") return map3(ARG(0), ARG(1), ARG(2), [](double x, double y, double t) { return x * (1 - t) + y * t; });
		if (name == "step") return map2st(ARG(0), ARG(1), [](double edge, double x) { return x < edge ? 0.0 : 1.0; });
		if (name == "smoothstep") return map3(ARG(0), ARG(1), ARG(2), [](double e0, double e1, double x) {
			double t = (x - e0) / (e1 - e0);
			if (t < 0) t = 0; if (t > 1) t = 1;
			return t * t * (3 - 2 * t);
		});
		if (name == "length") {
			Val x = ARG(0);
			double s = 0;
			for (int i = 0; i < x.rows; ++i) s += x.c[i] * x.c[i];
			return MakeFloat(std::sqrt(s));
		}
		if (name == "distance") {
			Val x = ARG(0), y = ARG(1);
			double s = 0;
			for (int i = 0; i < x.rows; ++i) { double d = x.c[i] - y.c[i]; s += d * d; }
			return MakeFloat(std::sqrt(s));
		}
		if (name == "dot") {
			Val x = ARG(0), y = ARG(1);
			double s = 0;
			for (int i = 0; i < x.rows; ++i) s += x.c[i] * y.c[i];
			return MakeFloat(s);
		}
		if (name == "cross") {
			Val x = ARG(0), y = ARG(1);
			Val r = MakeVal(BF, 3);
			r.c[0] = x.c[1] * y.c[2] - x.c[2] * y.c[1];
			r.c[1] = x.c[2] * y.c[0] - x.c[0] * y.c[2];
			r.c[2] = x.c[0] * y.c[1] - x.c[1] * y.c[0];
			return r;
		}
		if (name == "normalize") {
			Val x = ARG(0);
			double s = 0;
			for (int i = 0; i < x.rows; ++i) s += x.c[i] * x.c[i];
			s = std::sqrt(s);
			Val r = x;
			for (int i = 0; i < x.rows; ++i) r.c[i] = s == 0 ? 0 : x.c[i] / s;
			return r;
		}
		if (name == "dot") return MakeFloat(0);
		throw ExecError("unsupported builtin function '" + name + "'");
		#undef ARG
	}

	template <typename F>
	Val map1(const Val& a, F f)
	{
		Val r = MakeVal(a.base, a.rows);
		for (int i = 0; i < a.rows; ++i) r.c[i] = f(a.c[i]);
		return r;
	}
	template <typename F>
	Val map2(const Val& a, const Val& b, F f)
	{
		int rows = std::max(a.rows, b.rows);
		Val r = MakeVal(a.base == BF || b.base == BF ? BF : a.base, rows);
		for (int i = 0; i < rows; ++i)
			r.c[i] = f(a.c[std::min(i, a.rows - 1)], b.c[std::min(i, b.rows - 1)]);
		return r;
	}
	template <typename F>
	Val map2st(const Val& a, const Val& b, F f)
	{
		int rows = std::max(a.rows, b.rows);
		Val r = MakeVal(BF, rows);
		for (int i = 0; i < rows; ++i)
			r.c[i] = f(a.c[std::min(i, a.rows - 1)], b.c[std::min(i, b.rows - 1)]);
		return r;
	}
	template <typename F>
	Val map3(const Val& a, const Val& b, const Val& c, F f)
	{
		int rows = std::max(a.rows, std::max(b.rows, c.rows));
		Val r = MakeVal(BF, rows);
		for (int i = 0; i < rows; ++i)
			r.c[i] = f(a.c[std::min(i, a.rows - 1)], b.c[std::min(i, b.rows - 1)], c.c[std::min(i, c.rows - 1)]);
		return r;
	}
	Val cmp2(const Val& a, const Val& b, int code)
	{
		int rows = std::max(a.rows, b.rows);
		Val r = MakeVal(BB, rows);
		for (int i = 0; i < rows; ++i) {
			double x = a.c[std::min(i, a.rows - 1)];
			double y = b.c[std::min(i, b.rows - 1)];
			bool t = false;
			switch (code) {
			case 0: t = x == y; break;
			case 1: t = x != y; break;
			case 2: t = x < y; break;
			case 3: t = x > y; break;
			case 4: t = x <= y; break;
			case 5: t = x >= y; break;
			}
			r.c[i] = t ? 1.0 : 0.0;
		}
		return r;
	}

	// --- statements ----------------------------------------------------
	struct ReturnSignal { Val value; };

	void execStmt(Stmt* s)
	{
		tick();
		switch (s->kind) {
		case Stmt::Block: {
			pushScope();
			ScopeGuard guard(this);
			for (size_t i = 0; i < s->body.size(); ++i)
				execStmt(s->body[i].get());
			return;
		}
		case Stmt::Decl:
			execDecl(s);
			return;
		case Stmt::ExprStmt:
			if (s->expr) eval(s->expr.get());
			return;
		case Stmt::If:
			if (Truthy(eval(s->cond.get())))
				execStmt(s->body[0].get());
			else if (!s->elseBody.empty())
				execStmt(s->elseBody[0].get());
			return;
		case Stmt::For: {
			pushScope();
			ScopeGuard guard(this);
			if (s->init) execStmt(s->init.get());
			for (;;) {
				tick();
				if (s->cond && !Truthy(eval(s->cond.get()))) break;
				try {
					execStmt(s->body[0].get());
				} catch (BreakSignal&) { break; }
				catch (ContinueSignal&) { }
				if (s->incr) eval(s->incr.get());
			}
			return;
		}
		case Stmt::While: {
			for (;;) {
				tick();
				if (!Truthy(eval(s->cond.get()))) break;
				try { execStmt(s->body[0].get()); }
				catch (BreakSignal&) { break; }
				catch (ContinueSignal&) { }
			}
			return;
		}
		case Stmt::DoWhile: {
			for (;;) {
				tick();
				bool brk = false;
				try { execStmt(s->body[0].get()); }
				catch (BreakSignal&) { brk = true; }
				catch (ContinueSignal&) { }
				if (brk) break;
				if (!Truthy(eval(s->cond.get()))) break;
			}
			return;
		}
		case Stmt::Break: throw BreakSignal();
		case Stmt::Continue: throw ContinueSignal();
		case Stmt::Return: {
			ReturnSignal rs;
			if (s->expr) rs.value = eval(s->expr.get());
			throw rs;
		}
		case Stmt::Empty:
			return;
		}
	}

	struct BreakSignal { };
	struct ContinueSignal { };

	void execDecl(Stmt* s)
	{
		for (size_t i = 0; i < s->declarators.size(); ++i) {
			const Stmt::Declarator& d = s->declarators[i];
			Var v;
			v.type = s->declType;
			v.isArray = d.arraySize > 0;
			v.arraySize = d.arraySize;
			v.elems.assign(d.arraySize > 0 ? d.arraySize : 1, MakeVal(s->declType.base, s->declType.rows));
			if (d.init) {
				Val val = eval(d.init.get());
				if (v.isArray)
					v.elems[0] = val;
				else
					v.elems[0] = convertTo(val, v.type);
			}
			scopes.back()[d.name] = v;
		}
	}
};

} // namespace gex

#endif // TASK_GLSL_EXEC_H
