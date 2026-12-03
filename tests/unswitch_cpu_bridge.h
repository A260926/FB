// Small CPU bridge that really executes the GLSL text produced by the
// optimizer for the unswitch task samples. It is deliberately a tiny
// recursive-descent interpreter for the dialect subset emitted by the
// printers for those samples (scalar/vec2/vec4 int/float/bool arithmetic,
// for/if/break/continue/discard, vec constructors, float()/int() casts,
// texture() through a deterministic callback and one int SSBO array).
//
// It parses and executes the GENERATED program; it never evaluates the
// original sample source directly. Used by tests/unswitch_target.cpp and
// examples/unswitch.cpp.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace unswitch_bridge {

struct Vec4 {
   double x = 0, y = 0, z = 0, w = 0;
   Vec4() = default;
   Vec4(double a, double b = 0, double c = 0, double d = 0) : x(a), y(b), z(c), w(d) {}
};

struct WriteRec {
   int64_t index;
   int64_t value;
};

struct TexCall {
   double x, y;
};

struct BridgeData {
   bool flag = false;          // uniform bool switch (useTex / kill / glossy)
   int64_t iters = 0;          // uniform loop trip count (iters / n / count)
   int64_t breakAt = -1;        // -1 disables the early break
   int64_t continueAt = -1;     // -1 disables the continue skip
   Vec4 texScale{0.5, 0.25, 0, 0};
   Vec4 uv{0.25, 0.5, 0, 0};
   std::function<Vec4(double x, double y)> texture =
      [](double x, double y) { return Vec4(0.5 + 0.1 * x, 0.25 + 0.25 * y, 0.75, 1.0); };
};

struct BridgeResult {
   bool ok = false;
   bool discarded = false;
   Vec4 color;
   int64_t iterations = 0;       // for-loop body entries
   std::vector<WriteRec> writes;
   std::vector<TexCall> texCalls;
   std::string error;
};

namespace detail {

enum class Tag { Int, Float, Bool, Vec };

struct Value {
   Tag tag = Tag::Int;
   int comps = 1;
   double v[4] = {0, 0, 0, 0};
   bool is_int() const { return tag == Tag::Int || tag == Tag::Bool; }
   int64_t as_int() const { return (int64_t)std::llround(v[0]); }
   double as_float() const { return v[0]; }
   bool as_bool() const { return v[0] != 0.0; }
   Vec4 as_vec() const { return Vec4(v[0], v[1], v[2], v[3]); }

   static Value i(int64_t x) { Value r; r.tag = Tag::Int; r.comps = 1; r.v[0] = (double)x; return r; }
   static Value b(bool x) { Value r; r.tag = Tag::Bool; r.comps = 1; r.v[0] = x ? 1 : 0; return r; }
   static Value f(double x) { Value r; r.tag = Tag::Float; r.comps = 1; r.v[0] = x; return r; }
   static Value vec(const double* c, int n) {
      Value r; r.tag = Tag::Vec; r.comps = n;
      for (int k = 0; k < 4; ++k) r.v[k] = k < n ? c[k] : 0.0;
      return r;
   }
   static Value vec4(const Vec4& c) { double a[4] = {c.x, c.y, c.z, c.w}; return vec(a, 4); }
   static Value vec2(double x, double y) { double a[2] = {x, y}; return vec(a, 2); }
};

struct Token {
   enum Kind { Id, Num, Op } kind;
   std::string text;
   double num = 0;
   bool is_int = false;
};

class Lexer {
public:
   explicit Lexer(const std::string& src) : s_(src) {}
   std::vector<Token> tokenize() {
      std::vector<Token> out;
      while (pos_ < s_.size()) {
         char c = s_[pos_];
         if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++pos_; continue; }
         if (c == '/' && pos_ + 1 < s_.size() && s_[pos_ + 1] == '/') {
            while (pos_ < s_.size() && s_[pos_] != '\n') ++pos_;
            continue;
         }
         if (c == '/' && pos_ + 1 < s_.size() && s_[pos_ + 1] == '*') {
            pos_ += 2;
            while (pos_ + 1 < s_.size() && !(s_[pos_] == '*' && s_[pos_ + 1] == '/')) ++pos_;
            pos_ += 2;
            continue;
         }
         if (std::isalpha((unsigned char)c) || c == '_') {
            size_t st = pos_;
            while (pos_ < s_.size() && (std::isalnum((unsigned char)s_[pos_]) || s_[pos_] == '_')) ++pos_;
            Token t; t.kind = Token::Id; t.text = s_.substr(st, pos_ - st);
            out.push_back(t);
            continue;
         }
         if (std::isdigit((unsigned char)c) || (c == '.' && pos_ + 1 < s_.size() && std::isdigit((unsigned char)s_[pos_ + 1]))) {
            size_t st = pos_;
            bool hex = c == '0' && pos_ + 1 < s_.size() && (s_[pos_ + 1] == 'x' || s_[pos_ + 1] == 'X');
            if (hex) {
               pos_ += 2;
               while (pos_ < s_.size() && std::isxdigit((unsigned char)s_[pos_])) ++pos_;
               std::string h = s_.substr(st + 2, pos_ - st - 2);
               Token t; t.kind = Token::Num; t.is_int = true;
               t.num = (double)std::strtoll(h.c_str(), nullptr, 16);
               t.text = s_.substr(st, pos_ - st);
               out.push_back(t);
               continue;
            }
            bool dot = false, exp = false;
            while (pos_ < s_.size()) {
               char d = s_[pos_];
               if (std::isdigit((unsigned char)d)) { ++pos_; }
               else if (d == '.' && !dot && !exp) { dot = true; ++pos_; }
               else if ((d == 'e' || d == 'E') && !exp) { exp = true; ++pos_; if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_; }
               else break;
            }
            std::string num = s_.substr(st, pos_ - st);
            Token t; t.kind = Token::Num; t.text = num; t.is_int = !dot && !exp;
            t.num = std::strtod(num.c_str(), nullptr);
            out.push_back(t);
            continue;
         }
         static const char* ops[] = {"==", "!=", "<=", ">=", "&&", "||", "+=", "-=", "*=", "/=", "++", "--"};
         bool matched = false;
         for (const char* op : ops) {
            size_t n = std::strlen(op);
            if (s_.compare(pos_, n, op) == 0) {
               Token t; t.kind = Token::Op; t.text = op; out.push_back(t);
               pos_ += n; matched = true; break;
            }
         }
         if (matched) continue;
         Token t; t.kind = Token::Op; t.text.assign(1, c); out.push_back(t);
         ++pos_;
      }
      return out;
   }
private:
   const std::string& s_;
   size_t pos_ = 0;
};

struct DiscardSignal {};
struct BreakSignal {};
struct ContinueSignal {};

struct BridgeState {
   const BridgeData& data;
   BridgeResult& result;
   std::map<std::string, Value> env;
   std::vector<int64_t> seq;
   std::vector<WriteRec> writes;
   std::vector<TexCall> texCalls;
   int64_t iterations = 0;
   explicit BridgeState(const BridgeData& d, BridgeResult& r) : data(d), result(r), seq(4096, 0) {
      env["flag"] = Value::b(d.flag);
      env["useTex"] = Value::b(d.flag);
      env["kill"] = Value::b(d.flag);
      env["glossy"] = Value::b(d.flag);
      env["iters"] = Value::i(d.iters);
      env["n"] = Value::i(d.iters);
      env["count"] = Value::i(d.iters);
      env["breakAt"] = Value::i(d.breakAt);
      env["continueAt"] = Value::i(d.continueAt);
      double ts[2] = {d.texScale.x, d.texScale.y};
      env["texScale"] = Value::vec(ts, 2);
      env["stepUV"] = Value::vec(ts, 2);
      double uv[2] = {d.uv.x, d.uv.y};
      env["uv"] = Value::vec(uv, 2);
   }
};

class Interpreter {
public:
   Interpreter(const std::vector<Token>& toks, BridgeState& st) : tk_(toks), st_(st) {}

   void runMain() {
      while (p_ < tk_.size()) {
         if (tk_[p_].kind == Token::Id && tk_[p_].text == "main") {
            ++p_;
            expectOp("(");
            while (p_ < tk_.size() && !atOp(")")) ++p_;
            expectOp(")");
            while (p_ < tk_.size() && !atOp("{")) ++p_;
            ++p_; // consume {
            execBlockContents();
            return;
         }
         ++p_;
      }
      throw std::runtime_error("main not found");
   }

   Value evalExprRange(size_t begin, size_t end) {
      std::vector<Token> slice(tk_.begin() + begin, tk_.begin() + end);
      Interpreter sub(slice, st_);
      return sub.evalExpr();
   }

private:
   const std::vector<Token>& tk_;
   size_t p_ = 0;
   BridgeState& st_;

   const Token& peek(int off = 0) { return tk_[std::min(p_ + off, tk_.size() - 1)]; }
   bool atOp(const char* s) { return p_ < tk_.size() && tk_[p_].kind == Token::Op && tk_[p_].text == s; }
   bool atId(const std::string& s) { return p_ < tk_.size() && tk_[p_].kind == Token::Id && tk_[p_].text == s; }
   void expectOp(const char* s) {
      if (!atOp(s)) throw std::runtime_error(std::string("expected '") + s + "' got '" + peek().text + "'");
      ++p_;
   }
   void consumeSemi() { if (atOp(";")) ++p_; }

   static bool isType(const std::string& t) {
      return t == "int" || t == "float" || t == "bool" || t == "vec2" || t == "vec3" ||
             t == "vec4" || t == "ivec2" || t == "ivec4";
   }

   void execBlockContents() {
      while (p_ < tk_.size() && !atOp("}"))
         execStatement();
      if (atOp("}")) ++p_;
   }

   void execStatement() {
      if (atOp("{")) { ++p_; execBlockContents(); return; }
      if (atOp(";")) { ++p_; return; }
      if (atId("if")) { execIf(); return; }
      if (atId("for")) { execFor(); return; }
      if (atId("while")) { execWhile(); return; }
      if (atId("break")) { ++p_; consumeSemi(); throw BreakSignal{}; }
      if (atId("continue")) { ++p_; consumeSemi(); throw ContinueSignal{}; }
      if (atId("discard")) { ++p_; consumeSemi(); throw DiscardSignal{}; }
      if (atId("return")) {
         ++p_;
         if (!atOp(";")) evalExpr();
         consumeSemi();
         throw DiscardSignal{};
      }
      if (peek().kind == Token::Id && isType(peek().text) && p_ + 1 < tk_.size() &&
          tk_[p_ + 1].kind == Token::Id) {
         std::string type = tk_[p_].text;
         std::string name = tk_[p_ + 1].text;
         p_ += 2;
         Value v = defaultForType(type);
         if (atOp("=")) { ++p_; v = evalExpr(); }
         consumeSemi();
         st_.env[name] = coerceDecl(type, v);
         return;
      }
      evalExpr();
      consumeSemi();
   }

   Value defaultForType(const std::string& t) {
      if (t == "int" || t == "ivec2" || t == "ivec4") return Value::i(0);
      if (t == "bool") return Value::b(false);
      if (t == "vec2") return Value::vec2(0, 0);
      if (t == "vec3") { double z[3] = {0, 0, 0}; return Value::vec(z, 3); }
      if (t == "vec4") return Value::vec4(Vec4());
      return Value::f(0);
   }
   Value coerceDecl(const std::string& type, const Value& v) {
      if (type == "int") return Value::i(v.is_int() ? v.as_int() : (int64_t)v.as_float());
      if (type == "bool") return Value::b(v.as_bool());
      if (type == "float") return Value::f(v.as_float());
      return v;
   }

   void execIf() {
      ++p_;
      expectOp("(");
      Value cond = evalExpr();
      expectOp(")");
      bool take = cond.as_bool();
      if (take) execStatement();
      else skipStatement();
      if (atId("else")) {
         ++p_;
         if (take) skipStatement();
         else execStatement();
      }
   }

   void skipStatement() {
      if (atOp("{")) {
         int depth = 0;
         do {
            if (atOp("{")) ++depth;
            if (atOp("}")) --depth;
            ++p_;
         } while (p_ < tk_.size() && depth > 0);
         return;
      }
      int depth = 0;
      while (p_ < tk_.size()) {
         if (atOp("(")) ++depth;
         if (atOp(")")) --depth;
         if (atOp(";") && depth == 0) { ++p_; return; }
         ++p_;
      }
   }

   // Scan from p_ (inside a for header) to the next ';' at paren depth 0.
   size_t scanSemi() {
      int depth = 0;
      size_t q = p_;
      while (q < tk_.size()) {
         if (tk_[q].kind == Token::Op && tk_[q].text == "(") ++depth;
         if (tk_[q].kind == Token::Op && tk_[q].text == ")") --depth;
         if (tk_[q].kind == Token::Op && tk_[q].text == ";" && depth == 0) return q;
         ++q;
      }
      throw std::runtime_error("unterminated for header");
   }

   // End of the statement starting at p_ (block aware).
   size_t statementEnd() {
      if (atOp("{")) {
         int depth = 0;
         size_t q = p_;
         do {
            if (tk_[q].kind == Token::Op && tk_[q].text == "{") ++depth;
            if (tk_[q].kind == Token::Op && tk_[q].text == "}") --depth;
            ++q;
         } while (q < tk_.size() && depth > 0);
         return q;
      }
      int depth = 0;
      size_t q = p_;
      while (q < tk_.size()) {
         if (tk_[q].kind == Token::Op && tk_[q].text == "(") ++depth;
         if (tk_[q].kind == Token::Op && tk_[q].text == ")") --depth;
         if (tk_[q].kind == Token::Op && tk_[q].text == ";" && depth == 0) return q + 1;
         ++q;
      }
      return q;
   }

   void execFor() {
      ++p_; // for
      expectOp("(");
      // init
      if (!atOp(";")) {
         if (peek().kind == Token::Id && isType(peek().text) && p_ + 1 < tk_.size() &&
             tk_[p_ + 1].kind == Token::Id) {
            std::string type = tk_[p_].text;
            std::string name = tk_[p_ + 1].text;
            p_ += 2;
            Value v = defaultForType(type);
            if (atOp("=")) { ++p_; v = evalExpr(); }
            st_.env[name] = coerceDecl(type, v);
         } else {
            evalExpr();
         }
      }
      size_t semi1 = scanSemi();
      p_ = semi1 + 1;
      size_t condBegin = p_;
      size_t semi2 = scanSemi();
      size_t condEnd = semi2;
      p_ = semi2 + 1;
      size_t stepBegin = p_;
      // step ends at the closing ')' of the for header
      int depth = 1; // the '(' after for
      size_t q = p_;
      while (q < tk_.size() && depth > 0) {
         if (tk_[q].kind == Token::Op && tk_[q].text == "(") ++depth;
         if (tk_[q].kind == Token::Op && tk_[q].text == ")") --depth;
         if (depth == 0) break;
         ++q;
      }
      size_t stepEnd = q;
      p_ = q + 1; // consume ')'
      size_t bodyBegin = p_;
      size_t bodyEnd = statementEnd();
      p_ = bodyEnd;

      int64_t guard = 0;
      for (;;) {
         Value cond = evalExprRange(condBegin, condEnd);
         if (!cond.as_bool()) break;
         if (++guard > 1000000) throw std::runtime_error("loop iteration guard");
         ++st_.iterations;
         std::vector<Token> bodyTokens(tk_.begin() + bodyBegin, tk_.begin() + bodyEnd);
         Interpreter body(bodyTokens, st_);
         try {
            body.execStatement();
         } catch (const BreakSignal&) {
            break;
         } catch (const ContinueSignal&) {
            // run the step below
         } catch (const DiscardSignal&) {
            throw;
         }
         if (stepEnd > stepBegin)
            evalExprRange(stepBegin, stepEnd);
      }
   }

   void execWhile() {
      ++p_;
      expectOp("(");
      size_t condBegin = p_;
      int depth = 0;
      size_t q = p_;
      while (q < tk_.size()) {
         if (tk_[q].kind == Token::Op && tk_[q].text == "(") ++depth;
         if (tk_[q].kind == Token::Op && tk_[q].text == ")") { if (depth == 0) break; --depth; }
         ++q;
      }
      size_t condEnd = q;
      p_ = q + 1;
      size_t bodyBegin = p_;
      size_t bodyEnd = statementEnd();
      p_ = bodyEnd;
      int64_t guard = 0;
      for (;;) {
         if (!evalExprRange(condBegin, condEnd).as_bool()) break;
         if (++guard > 1000000) throw std::runtime_error("while guard");
         ++st_.iterations;
         std::vector<Token> bodyTokens(tk_.begin() + bodyBegin, tk_.begin() + bodyEnd);
         Interpreter body(bodyTokens, st_);
         try { body.execStatement(); }
         catch (const BreakSignal&) { break; }
         catch (const ContinueSignal&) {}
         catch (const DiscardSignal&) { throw; }
      }
   }

   // ---- expressions ------------------------------------------------------
   struct LValue {
      enum Kind { None, Var, Seq } kind = Kind::None;
      std::string name;
      int64_t seqIndex = 0;
   };
   LValue lvalue_;
   bool seqBase_ = false;

   Value evalExpr() { return parseAssign(); }

   Value parseAssign() {
      Value lhs = parseOr();
      if (atOp("=") || atOp("+=") || atOp("-=") || atOp("*=") || atOp("/=")) {
         std::string op = tk_[p_].text;
         LValue target = lvalue_;
         ++p_;
         Value rhs = parseAssign();
         if (op == "=") return assignTo(target, rhs);
         Value combined = binaryOp(op.substr(0, 1), lhs, rhs);
         return assignTo(target, combined);
      }
      return lhs;
   }

   Value assignTo(const LValue& lv, const Value& rhs) {
      if (lv.kind == LValue::Seq) {
         int64_t idx = lv.seqIndex;
         int64_t val = rhs.is_int() ? rhs.as_int() : (int64_t)rhs.as_float();
         if (idx < 0) idx = 0;
         if (idx >= (int64_t)st_.seq.size()) st_.seq.resize((size_t)(idx + 16), 0);
         st_.seq[(size_t)idx] = val;
         st_.writes.push_back({idx, val});
         return rhs;
      }
      if (lv.kind == LValue::Var) {
         Value nv = rhs;
         auto it = st_.env.find(lv.name);
         if (it != st_.env.end() && it->second.tag == Tag::Int &&
             (rhs.tag == Tag::Int || rhs.tag == Tag::Bool))
            nv = Value::i(rhs.as_int());
         st_.env[lv.name] = nv;
         return nv;
      }
      return rhs;
   }

   Value parseOr() {
      Value v = parseAnd();
      while (atOp("||")) { ++p_; Value r = parseAnd(); v = Value::b(v.as_bool() || r.as_bool()); }
      return v;
   }
   Value parseAnd() {
      Value v = parseEquality();
      while (atOp("&&")) { ++p_; Value r = parseEquality(); v = Value::b(v.as_bool() && r.as_bool()); }
      return v;
   }
   Value parseEquality() {
      Value v = parseRelational();
      while (atOp("==") || atOp("!=")) {
         std::string op = tk_[p_].text; ++p_;
         Value r = parseRelational();
         v = Value::b(compareOp(op, v, r));
      }
      return v;
   }
   Value parseRelational() {
      Value v = parseAdditive();
      while (atOp("<") || atOp(">") || atOp("<=") || atOp(">=")) {
         std::string op = tk_[p_].text; ++p_;
         Value r = parseAdditive();
         v = Value::b(compareOp(op, v, r));
      }
      return v;
   }
   Value parseAdditive() {
      Value v = parseMultiplicative();
      while (atOp("+") || atOp("-")) {
         std::string op = tk_[p_].text; ++p_;
         Value r = parseMultiplicative();
         v = binaryOp(op, v, r);
      }
      return v;
   }
   Value parseMultiplicative() {
      Value v = parseUnary();
      while (atOp("*") || atOp("/")) {
         std::string op = tk_[p_].text; ++p_;
         Value r = parseUnary();
         v = binaryOp(op, v, r);
      }
      return v;
   }
   Value parseUnary() {
      if (atOp("!")) { ++p_; return Value::b(!parseUnary().as_bool()); }
      if (atOp("-")) { ++p_; return neg(parseUnary()); }
      if (atOp("+")) { ++p_; return parseUnary(); }
      return parsePostfix();
   }

   Value parsePostfix() {
      Value v = parsePrimary();
      for (;;) {
         if (atOp("[")) {
            ++p_;
            // The base descriptor (seqBase_) is reset while parsing the index
            // expression, so remember whether this indexing is on the SSBO.
            bool baseIsSeq = seqBase_;
            Value idx = evalExpr();
            expectOp("]");
            int64_t i = idx.as_int();
            if (baseIsSeq) {
               if (i < 0) i = 0;
               if (i >= (int64_t)st_.seq.size()) st_.seq.resize((size_t)(i + 16), 0);
               v = Value::i(st_.seq[(size_t)i]);
               lvalue_.kind = LValue::Seq;
               lvalue_.seqIndex = i;
               seqBase_ = false;
            }
         } else if (p_ + 1 < tk_.size() && atOp(".") && tk_[p_ + 1].kind == Token::Id) {
            ++p_;
            std::string sw = tk_[p_].text; ++p_;
            v = swizzle(v, sw);
         } else if (atOp("++") || atOp("--")) {
            std::string op = tk_[p_].text; ++p_;
            if (lvalue_.kind == LValue::Var) {
               Value old = st_.env[lvalue_.name];
               int64_t x = old.is_int() ? old.as_int() : (int64_t)old.as_float();
               st_.env[lvalue_.name] = Value::i(op == "++" ? x + 1 : x - 1);
               v = old;
            }
         } else {
            break;
         }
      }
      return v;
   }

   Value parsePrimary() {
      lvalue_ = LValue{};
      seqBase_ = false;
      if (atOp("(")) {
         ++p_;
         Value v = evalExpr();
         expectOp(")");
         return v;
      }
      const Token& t = peek();
      if (t.kind == Token::Num) {
         ++p_;
         return t.is_int ? Value::i((int64_t)t.num) : Value::f(t.num);
      }
      if (t.kind == Token::Id && (t.text == "true" || t.text == "false")) {
         ++p_;
         return Value::b(t.text == "true");
      }
      if (t.kind == Token::Id) {
         std::string name = t.text;
         ++p_;
         if (atOp("("))
            return parseCall(name);
         if (name == "seq") {
            seqBase_ = true;
            return Value::i(0);
         }
         lvalue_.kind = LValue::Var;
         lvalue_.name = name;
         auto it = st_.env.find(name);
         if (it == st_.env.end())
            return Value::i(0);
         return it->second;
      }
      throw std::runtime_error("unexpected token '" + t.text + "'");
   }

   Value parseCall(const std::string& name) {
      expectOp("(");
      std::vector<Value> args;
      if (!atOp(")")) {
         args.push_back(evalExpr());
         while (atOp(",")) { ++p_; args.push_back(evalExpr()); }
      }
      expectOp(")");

      if (name == "texture" || name == "textureLod") {
         if (args.size() < 2) throw std::runtime_error("texture() needs sampler+coord");
         Value coord = args[1];
         double x = coord.comps >= 1 ? coord.v[0] : 0;
         double y = coord.comps >= 2 ? coord.v[1] : 0;
         st_.texCalls.push_back({x, y});
         if (st_.data.texture) return Value::vec4(st_.data.texture(x, y));
         return Value::vec4(Vec4(x, y, 0.5, 1.0));
      }
      if (name == "vec2") return makeVec(args, 2);
      if (name == "vec3") return makeVec(args, 3);
      if (name == "vec4") return makeVec(args, 4);
      if (name == "float") return Value::f(args.empty() ? 0 : args[0].as_float());
      if (name == "int") return Value::i(args.empty() ? 0 : args[0].as_int());
      if (name == "bool") return Value::b(args.empty() ? false : args[0].as_bool());
      throw std::runtime_error("unsupported function '" + name + "'");
   }

   Value makeVec(const std::vector<Value>& args, int n) {
      double c[4] = {0, 0, 0, 0};
      if (args.size() == 1 && args[0].tag != Tag::Vec) {
         double s = args[0].as_float();
         for (int k = 0; k < n; ++k) c[k] = s;
      } else {
         int filled = 0;
         for (const Value& a : args) {
            if (a.tag == Tag::Vec) {
               for (int k = 0; k < a.comps && filled < n; ++k) c[filled++] = a.v[k];
            } else if (filled < n) {
               c[filled++] = a.as_float();
            }
         }
      }
      return Value::vec(c, n);
   }

   Value swizzle(const Value& v, const std::string& sw) {
      double out[4] = {0, 0, 0, 0};
      const char* map = "xyzw";
      for (int i = 0; i < (int)sw.size() && i < 4; ++i) {
         const char* p = std::strchr(map, sw[i]);
         int idx = p ? (int)(p - map) : 0;
         out[i] = idx < v.comps ? v.v[idx] : v.v[0];
      }
      return Value::vec(out, (int)sw.size());
   }

   Value neg(const Value& v) {
      Value r = v;
      if (r.tag == Tag::Int) r.v[0] = -(double)v.as_int();
      else for (int k = 0; k < r.comps && k < 4; ++k) r.v[k] = -r.v[k];
      return r;
   }

   bool compareOp(const std::string& op, const Value& a, const Value& b) {
      if (a.tag == Tag::Vec || b.tag == Tag::Vec) {
         int n = std::max(a.comps, b.comps);
         for (int k = 0; k < n; ++k) {
            double x = k < a.comps ? a.v[k] : a.v[0];
            double y = k < b.comps ? b.v[k] : b.v[0];
            if (!scalarCompare(op, x, y)) return false;
         }
         return true;
      }
      if (a.tag == Tag::Int && b.tag == Tag::Int)
         return scalarCompare(op, (double)a.as_int(), (double)b.as_int());
      return scalarCompare(op, a.as_float(), b.as_float());
   }

   bool scalarCompare(const std::string& op, double x, double y) {
      if (op == "==") return x == y;
      if (op == "!=") return x != y;
      if (op == "<") return x < y;
      if (op == ">") return x > y;
      if (op == "<=") return x <= y;
      if (op == ">=") return x >= y;
      throw std::runtime_error("bad compare " + op);
   }

   Value binaryOp(const std::string& op, const Value& a, const Value& b) {
      if (a.tag == Tag::Vec || b.tag == Tag::Vec) {
         int n = std::max(a.comps, b.comps);
         double c[4] = {0, 0, 0, 0};
         for (int k = 0; k < n; ++k) {
            double x = k < a.comps ? a.v[k] : a.v[0];
            double y = k < b.comps ? b.v[k] : b.v[0];
            c[k] = scalarArith(op, x, y);
         }
         return Value::vec(c, n);
      }
      if (a.tag == Tag::Int && b.tag == Tag::Int &&
          (op == "+" || op == "-" || op == "*" || op == "/")) {
         int64_t x = a.as_int(), y = b.as_int();
         int64_t r = 0;
         if (op == "+") r = x + y;
         else if (op == "-") r = x - y;
         else if (op == "*") r = x * y;
         else r = y == 0 ? 0 : x / y;
         return Value::i(r);
      }
      return Value::f(scalarArith(op, a.as_float(), b.as_float()));
   }

   double scalarArith(const std::string& op, double x, double y) {
      if (op == "+") return x + y;
      if (op == "-") return x - y;
      if (op == "*") return x * y;
      if (op == "/") return y == 0 ? 0.0 : x / y;
      throw std::runtime_error("bad arith " + op);
   }
};

} // namespace detail

inline BridgeResult execute_glsl(const std::string& glsl, const BridgeData& data) {
   detail::Lexer lex(glsl);
   std::vector<detail::Token> tokens = lex.tokenize();
   BridgeResult result;
   detail::BridgeState state(data, result);
   try {
      detail::Interpreter interp(tokens, state);
      interp.runMain();
      auto it = state.env.find("color");
      if (it != state.env.end()) result.color = it->second.as_vec();
      result.ok = true;
   } catch (const detail::DiscardSignal&) {
      result.discarded = true;
      result.ok = true;
      auto it = state.env.find("color");
      if (it != state.env.end()) result.color = it->second.as_vec();
   } catch (const std::exception& e) {
      result.error = e.what();
      result.ok = false;
   }
   result.writes = std::move(state.writes);
   result.texCalls = std::move(state.texCalls);
   result.iterations = state.iterations;
   return result;
}

inline bool color_close(const Vec4& a, const Vec4& b) {
   for (int k = 0; k < 4; ++k) {
      double x = k == 0 ? a.x : k == 1 ? a.y : k == 2 ? a.z : a.w;
      double y = k == 0 ? b.x : k == 1 ? b.y : k == 2 ? b.z : b.w;
      double tol = 1e-5 + 1e-5 * std::fabs(y);
      if (std::fabs(x - y) > tol) return false;
   }
   return true;
}

} // namespace unswitch_bridge
