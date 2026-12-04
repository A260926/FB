// Bounded recursion task tests.
//
// Registers the four required groups (lowering, continuations, limits, compat)
// against task_support/driver.c.  Every execution case actually compiles the
// production-generated GLSL (via Hlsl2Glsl_ParseBoundedRecursion + Translate +
// GetShader) with a small C++ execution adapter (vector shims + swizzle
// rewrite) and runs it as a native subprocess; the numbers are compared with
// independent CPU recursive references written in this file.

#include "task_support/check.h"
#include "hlsl2glsl.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>
#include <sys/stat.h>

// ---------------------------------------------------------------------------
// Small utilities
// ---------------------------------------------------------------------------

static std::string ReadFile(const std::string& path)
{
   std::ifstream f(path.c_str(), std::ios::binary);
   std::ostringstream ss;
   ss << f.rdbuf();
   return ss.str();
}

static bool WriteFile(const std::string& path, const std::string& data)
{
   std::ofstream f(path.c_str(), std::ios::binary | std::ios::trunc);
   if (!f) return false;
   f.write(data.data(), (std::streamsize)data.size());
   return !!f;
}

static std::string ToLower(std::string s)
{
   for (size_t i = 0; i < s.size(); ++i) s[i] = (char)std::tolower((unsigned char)s[i]);
   return s;
}

static bool ContainsCI(const std::string& hay, const std::string& needle)
{
   return ToLower(hay).find(ToLower(needle)) != std::string::npos;
}

static bool Nearly(double a, double b, double eps)
{
   double d = std::fabs(a - b);
   double scale = std::max(1.0, std::fabs(b));
   return d <= eps * scale + 1e-9;
}

// ---------------------------------------------------------------------------
// Production API wrappers
// ---------------------------------------------------------------------------

static bool g_hlslInit = false;

static void EnsureHlslInit()
{
   if (!g_hlslInit)
   {
      Hlsl2Glsl_Initialize();
      g_hlslInit = true;
   }
}

struct CompileResult
{
   bool ok;
   std::string glsl;
   std::string log;
   int uniformCount;
   std::vector<std::string> uniformNames;
};

static void CaptureUniforms(CompileResult& r, ShHandle h)
{
   r.uniformCount = Hlsl2Glsl_GetUniformCount(h);
   const ShUniformInfo* ui = Hlsl2Glsl_GetUniformInfo(h);
   r.uniformNames.clear();
   for (int i = 0; i < r.uniformCount && ui; ++i)
      r.uniformNames.push_back(ui[i].name ? ui[i].name : "");
}

static CompileResult CompileBounded(const std::string& src, int maxDepth,
                                    ETargetVersion ver = ETargetGLSL_120)
{
   CompileResult r;
   r.ok = false; r.uniformCount = -1;
   EnsureHlslInit();
   ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
   if (!h) { r.log = "ConstructCompiler returned null"; return r; }

   int parsed = Hlsl2Glsl_ParseBoundedRecursion(h, src.c_str(), maxDepth, ver, 0, 0);
   if (!parsed)
   {
      const char* log = Hlsl2Glsl_GetInfoLog(h);
      r.log = log ? log : "(no info log)";
      Hlsl2Glsl_DestructCompiler(h);
      return r;
   }
   int translated = Hlsl2Glsl_Translate(h, "main", ver, 0);
   if (!translated)
   {
      const char* log = Hlsl2Glsl_GetInfoLog(h);
      r.log = log ? log : "(no info log)";
      Hlsl2Glsl_DestructCompiler(h);
      return r;
   }
   const char* g = Hlsl2Glsl_GetShader(h);
   r.glsl = g ? g : "";
   CaptureUniforms(r, h);
   r.ok = !r.glsl.empty();
   Hlsl2Glsl_DestructCompiler(h);
   return r;
}

static CompileResult CompilePlain(const std::string& src,
                                  ETargetVersion ver = ETargetGLSL_120)
{
   CompileResult r;
   r.ok = false; r.uniformCount = -1;
   EnsureHlslInit();
   ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
   if (!h) { r.log = "ConstructCompiler returned null"; return r; }

   int parsed = Hlsl2Glsl_Parse(h, src.c_str(), ver, 0, 0);
   if (!parsed)
   {
      const char* log = Hlsl2Glsl_GetInfoLog(h);
      r.log = log ? log : "(no info log)";
      Hlsl2Glsl_DestructCompiler(h);
      return r;
   }
   int translated = Hlsl2Glsl_Translate(h, "main", ver, 0);
   if (!translated)
   {
      const char* log = Hlsl2Glsl_GetInfoLog(h);
      r.log = log ? log : "(no info log)";
      Hlsl2Glsl_DestructCompiler(h);
      return r;
   }
   const char* g = Hlsl2Glsl_GetShader(h);
   r.glsl = g ? g : "";
   CaptureUniforms(r, h);
   r.ok = !r.glsl.empty();
   Hlsl2Glsl_DestructCompiler(h);
   return r;
}

// ---------------------------------------------------------------------------
// GLSL call-graph cycle check (operates on the production shader text)
// ---------------------------------------------------------------------------

static bool IsIdentChar(char c)
{
   return std::isalnum((unsigned char)c) || c == '_';
}

// Find function definitions in GLSL text and their body spans via brace match.
// Returns map name -> body text.
static std::map<std::string,std::string> ExtractFunctionBodies(const std::string& glsl)
{
   std::map<std::string,std::string> bodies;
   size_t i = 0;
   while (i < glsl.size())
   {
      // Skip comments and preprocessor lines crudely.
      if (glsl[i] == '/' && i + 1 < glsl.size() && glsl[i+1] == '/')
      {
         size_t nl = glsl.find('\n', i);
         if (nl == std::string::npos) break;
         i = nl + 1; continue;
      }
      if (glsl[i] == '#')
      {
         size_t nl = glsl.find('\n', i);
         if (nl == std::string::npos) break;
         i = nl + 1; continue;
      }
      if (!std::isalpha((unsigned char)glsl[i]) && glsl[i] != '_') { ++i; continue; }

      // Read a candidate signature start: type name(s) then function name then '('.
      // We scan forward from i over a plausible declaration prefix.
      size_t start = i;
      // skip a leading qualifier/type tokens until we find "name(" pattern at line start
      size_t p = i;
      // Detect pattern: [qualifiers/type words ] name '('
      // Simplest: find next '(' on the same logical line and check token before it.
      size_t lineEnd = glsl.find('\n', p);
      if (lineEnd == std::string::npos) lineEnd = glsl.size();
      size_t paren = glsl.find('(', p);
      if (paren == std::string::npos || paren > lineEnd) { i = start + 1; continue; }
      // token immediately before '('
      size_t q = paren;
      while (q > start && (glsl[q-1] == ' ' || glsl[q-1] == '\t')) --q;
      size_t nameEnd = q;
      while (q > start && IsIdentChar(glsl[q-1])) --q;
      std::string fname = glsl.substr(q, nameEnd - q);
      // The token before the function name must be a type/qualifier word.
      size_t t = q;
      while (t > start && (glsl[t-1] == ' ' || glsl[t-1] == '\t')) --t;
      size_t typeEnd = t;
      while (t > start && IsIdentChar(glsl[t-1])) --t;
      std::string typeWord = glsl.substr(t, typeEnd - t);
      static const char* kTypes[] = {
         "void","float","int","bool","vec2","vec3","vec4","ivec2","ivec3","ivec4",
         "bvec2","bvec3","bvec4","mat2","mat3","mat4","brFr0","brFr1","brFr2",
         "brFr3","brFr4","brFr5","brFr6","brFr7","brFr8","brFr9" };
      bool looksDef = false;
      for (size_t k = 0; k < sizeof(kTypes)/sizeof(kTypes[0]); ++k)
         if (typeWord == kTypes[k]) { looksDef = true; break; }
      // Our frame struct types are brFr<N>; accept any brFr prefix too.
      if (typeWord.compare(0, 4, "brFr") == 0) looksDef = true;

      if (!looksDef || fname.empty() || fname == "if" || fname == "for" ||
          fname == "while" || fname == "switch" || fname == "return")
      {
         i = start + 1; continue;
      }

      // Find the opening brace after the signature (definitions only; prototypes
      // end with ';' before any brace).
      size_t semi = glsl.find(';', paren);
      size_t brace = glsl.find('{', paren);
      if (brace == std::string::npos || (semi != std::string::npos && semi < brace) ||
          brace > lineEnd + 2000)
      {
         i = paren + 1; continue;
      }
      int depth = 0;
      size_t j = brace;
      bool closed = false;
      for (; j < glsl.size(); ++j)
      {
         if (glsl[j] == '{') ++depth;
         else if (glsl[j] == '}') { --depth; if (depth == 0) { closed = true; ++j; break; } }
      }
      if (!closed) { i = brace + 1; continue; }
      bodies[fname] = glsl.substr(brace, j - brace);
      i = j;
   }
   return bodies;
}

// Return a cycle description if the defined-function call graph has a cycle.
static std::string CallGraphCycle(const std::string& glsl)
{
   std::map<std::string,std::string> bodies = ExtractFunctionBodies(glsl);
   std::map<std::string, std::vector<std::string> > edges;
   std::set<std::string> defined;
   for (std::map<std::string,std::string>::iterator it = bodies.begin(); it != bodies.end(); ++it)
      defined.insert(it->first);

   static const char* kControl[] = { "if","for","while","switch","return","sizeof","catch","assert" };
   for (std::map<std::string,std::string>::iterator it = bodies.begin(); it != bodies.end(); ++it)
   {
      const std::string& body = it->second;
      for (size_t p = 0; p + 1 < body.size(); ++p)
      {
         if (!IsIdentChar(body[p]) && body[p] != '_') continue;
         size_t e = p;
         while (e < body.size() && IsIdentChar(body[e])) ++e;
         std::string tok = body.substr(p, e - p);
         size_t q = e;
         while (q < body.size() && (body[q] == ' ' || body[q] == '\t' || body[q] == '\n' || body[q] == '\r')) ++q;
         if (q >= body.size() || body[q] != '(') { p = e; continue; }
         bool control = false;
         for (size_t k = 0; k < sizeof(kControl)/sizeof(kControl[0]); ++k)
            if (tok == kControl[k]) control = true;
         if (!control && defined.count(tok))
            edges[it->first].push_back(tok);
         p = e;
      }
   }

   // DFS cycle detection.
   std::map<std::string,int> color;
   std::vector<std::string> stack;
   std::string cycle;
   struct Dfs
   {
      const std::map<std::string,std::vector<std::string> >& edges;
      std::map<std::string,int>& color;
      std::vector<std::string>& stack;
      std::string& cycle;
      bool go(const std::string& v)
      {
         color[v] = 1; stack.push_back(v);
         std::map<std::string,std::vector<std::string> >::const_iterator it = edges.find(v);
         if (it != edges.end())
         {
            for (size_t i = 0; i < it->second.size(); ++i)
            {
               const std::string& w = it->second[i];
               if (color[w] == 0) { if (go(w)) return true; }
               else if (color[w] == 1)
               {
                  std::vector<std::string>::iterator s = std::find(stack.begin(), stack.end(), w);
                  if (s != stack.end())
                  {
                     std::ostringstream os;
                     for (std::vector<std::string>::iterator t = s; t != stack.end(); ++t)
                        os << *t << " -> ";
                     os << w;
                     cycle = os.str();
                     return true;
                  }
               }
            }
         }
         stack.pop_back(); color[v] = 2;
         return false;
      }
   };
   Dfs d{ edges, color, stack, cycle };
   for (std::set<std::string>::iterator it = defined.begin(); it != defined.end(); ++it)
      if (color[*it] == 0 && d.go(*it)) return cycle;
   return std::string();
}

// Count dispatcher states: one `topFrame._pc == <id>` branch per basic block.
static int CountDispatchBlocks(const std::string& glsl)
{
   int n = 0;
   size_t p = 0;
   while ((p = glsl.find("._pc ==", p)) != std::string::npos) { ++n; p += 6; }
   return n;
}

// ---------------------------------------------------------------------------
// C++ execution adapter: turn production GLSL 120 into a compilable C++ runner
// ---------------------------------------------------------------------------

static bool IsSwizChar(char c)
{
   return c == 'x' || c == 'y' || c == 'z' || c == 'w';
}
static int SwizIndex(char c)
{
   switch (c) { case 'x': return 0; case 'y': return 1; case 'z': return 2; default: return 3; }
}
static bool IsIdentStart(char c) { return std::isalpha((unsigned char)c) || c == '_'; }

// Rewrite receiver.swizzle reads into br_sN(receiver, i, ...) calls so the
// GLSL can be compiled by the host C++ toolchain with the vector shim below.
// Innermost swizzles are rewritten first so chained swizzles keep working.
static std::string RewriteSwizzles(const std::string& input)
{
   std::string s = input;
   for (int guard = 0; guard < 4096; ++guard)
   {
      size_t dot = std::string::npos;
      std::string sel;
      size_t selEnd = 0;
      for (size_t i = 0; i < s.size();)
      {
         char c = s[i];
         if (c == '#') { size_t nl = s.find('\n', i); i = (nl == std::string::npos ? s.size() : nl + 1); continue; }
         if (c == '/' && i + 1 < s.size() && s[i+1] == '/') { size_t nl = s.find('\n', i); i = (nl==std::string::npos?s.size():nl+1); continue; }
         if (std::isdigit((unsigned char)c) || (c == '.' && i + 1 < s.size() && std::isdigit((unsigned char)s[i+1])))
         {
            size_t j = i;
            while (j < s.size() && (std::isalnum((unsigned char)s[j]) || s[j] == '.' || s[j] == '+' || s[j] == '-'))
            {
               if ((s[j] == '+' || s[j] == '-') && j > i && s[j-1] != 'e' && s[j-1] != 'E') break;
               ++j;
            }
            i = j; continue;
         }
         if (c == '.')
         {
            size_t j = i + 1;
            while (j < s.size() && IsSwizChar(s[j])) ++j;
            if (j > i + 1 && (j - (i + 1)) <= 4)
            {
               char after = j < s.size() ? s[j] : ';';
               if (!IsIdentChar(after))
               {
                  // Reject dots that are part of a number (previous char digit).
                  if (i > 0 && std::isdigit((unsigned char)s[i-1])) { ++i; continue; }
                  dot = i; sel = s.substr(i + 1, j - i - 1); selEnd = j;
                  break;
               }
            }
         }
         ++i;
      }
      if (dot == std::string::npos) break;

      // Find the start of the receiver postfix expression.
      size_t i = dot;
      while (i > 0 && (s[i-1] == ' ' || s[i-1] == '\t' || s[i-1] == '\n' || s[i-1] == '\r')) --i;
      size_t recvStart = 0;
      if (i > 0 && s[i-1] == ')')
      {
         int depth = 0; size_t j = i - 1;
         for (;;)
         {
            if (s[j] == ')') ++depth;
            else if (s[j] == '(') { --depth; if (depth == 0) break; }
            if (j == 0) break;
            --j;
         }
         size_t open = j;
         size_t q = open;
         if (q > 0)
         {
            --q;
            while (q > 0 && IsIdentChar(s[q])) --q;
            recvStart = IsIdentChar(s[q]) ? q + 1 : open;
         }
         else recvStart = open;
      }
      else if (i > 0 && s[i-1] == ']')
      {
         int depth = 0; size_t j = i - 1;
         for (;;)
         {
            if (s[j] == ']') ++depth;
            else if (s[j] == '[') { --depth; if (depth == 0) break; }
            if (j == 0) break;
            --j;
         }
         size_t open = j;
         size_t q = open;
         if (q > 0) { --q; while (q > 0 && IsIdentChar(s[q])) --q; recvStart = IsIdentChar(s[q]) ? q + 1 : open; }
         else recvStart = open;
      }
      else if (i > 0 && IsIdentChar(s[i-1]))
      {
         size_t q = i - 1;
         while (q > 0 && IsIdentChar(s[q-1])) --q;
         recvStart = q;
      }
      else
      {
         recvStart = dot;
      }

      std::string receiver = s.substr(recvStart, dot - recvStart);
      std::ostringstream rep;
      rep << "br_s" << sel.size() << "(" << receiver;
      for (size_t k = 0; k < sel.size(); ++k) rep << ", " << SwizIndex(sel[k]);
      rep << ")";
      s = s.substr(0, recvStart) + rep.str() + s.substr(selEnd);
   }
   return s;
}

static const char* kShimHeader =
"#include <cmath>\n"
"#include <cstdio>\n"
"#include <cstdlib>\n"
"#include <cstring>\n"
"#include <algorithm>\n"
"using std::max; using std::min;\n"
"struct vec2 { float x,y; vec2():x(0.f),y(0.f){} vec2(double a):x((float)a),y((float)a){} vec2(double a,double b):x((float)a),y((float)b){} vec2(int a,int b):x((float)a),y((float)b){} float& operator[](int i){return i==0?x:y;} float operator[](int i) const {return i==0?x:y;} };\n"
"struct vec3 { float x,y,z; vec3():x(0.f),y(0.f),z(0.f){} vec3(double a):x((float)a),y((float)a),z((float)a){} vec3(double a,double b,double c):x((float)a),y((float)b),z((float)c){} vec3(int a,int b,int c):x((float)a),y((float)b),z((float)c){} vec3(const vec2&a,double b):x(a.x),y(a.y),z((float)b){} float& operator[](int i){return i==0?x:i==1?y:z;} float operator[](int i) const {return i==0?x:i==1?y:z;} };\n"
"struct vec4 { float x,y,z,w; vec4():x(0.f),y(0.f),z(0.f),w(0.f){} vec4(double a):x((float)a),y((float)a),z((float)a),w((float)a){} vec4(double a,double b,double c,double d):x((float)a),y((float)b),z((float)c),w((float)d){} vec4(int a,int b,int c,int d):x((float)a),y((float)b),z((float)c),w((float)d){} vec4(const vec2&a,double b,double c):x(a.x),y(a.y),z((float)b),w((float)c){} vec4(const vec3&a,double b):x(a.x),y(a.y),z(a.z),w((float)b){} float& operator[](int i){return i==0?x:i==1?y:i==2?z:w;} float operator[](int i) const {return i==0?x:i==1?y:i==2?z:w;} };\n"
"struct bvec2 { bool x,y; bvec2():x(false),y(false){} bvec2(bool a,bool b):x(a),y(b){} };\n"
"struct bvec3 { bool x,y,z; bvec3():x(false),y(false),z(false){} bvec3(bool a,bool b,bool c):x(a),y(b),z(c){} };\n"
"struct bvec4 { bool x,y,z,w; bvec4():x(false),y(false),z(false),w(false){} bvec4(bool a,bool b,bool c,bool d):x(a),y(b),z(c),w(d){} };\n"
"vec4 gl_FragData[4];\n"
"inline float br_s1(const vec2&v,int a){return v[a];} inline float br_s1(const vec3&v,int a){return v[a];} inline float br_s1(const vec4&v,int a){return v[a];}\n"
"inline vec2 br_s2(const vec2&v,int a,int b){return vec2(v[a],v[b]);} inline vec2 br_s2(const vec3&v,int a,int b){return vec2(v[a],v[b]);} inline vec2 br_s2(const vec4&v,int a,int b){return vec2(v[a],v[b]);}\n"
"inline vec3 br_s3(const vec3&v,int a,int b,int c){return vec3(v[a],v[b],v[c]);} inline vec3 br_s3(const vec4&v,int a,int b,int c){return vec3(v[a],v[b],v[c]);}\n"
"inline vec4 br_s4(const vec4&v,int a,int b,int c,int d){return vec4(v[a],v[b],v[c],v[d]);}\n"
"inline float fract(float x){return x-std::floor(x);} inline float br_abs(float x){return std::fabs(x);}\n"
"inline float sign(float x){return x<0.f?-1.f:(x>0.f?1.f:0.f);}\n"
"inline float roundf_(float x){return std::round(x);}\n"
"inline vec2 operator+(const vec2&a,const vec2&b){return vec2(a.x+b.x,a.y+b.y);}\n"
"inline vec3 operator+(const vec3&a,const vec3&b){return vec3(a.x+b.x,a.y+b.y,a.z+b.z);}\n"
"inline vec4 operator+(const vec4&a,const vec4&b){return vec4(a.x+b.x,a.y+b.y,a.z+b.z,a.w+b.w);}\n"
"inline vec2 operator-(const vec2&a,const vec2&b){return vec2(a.x-b.x,a.y-b.y);}\n"
"inline vec3 operator-(const vec3&a,const vec3&b){return vec3(a.x-b.x,a.y-b.y,a.z-b.z);}\n"
"inline vec4 operator-(const vec4&a,const vec4&b){return vec4(a.x-b.x,a.y-b.y,a.z-b.z,a.w-b.w);}\n"
"inline vec2 operator*(const vec2&a,const vec2&b){return vec2(a.x*b.x,a.y*b.y);}\n"
"inline vec3 operator*(const vec3&a,const vec3&b){return vec3(a.x*b.x,a.y*b.y,a.z*b.z);}\n"
"inline vec4 operator*(const vec4&a,const vec4&b){return vec4(a.x*b.x,a.y*b.y,a.z*b.z,a.w*b.w);}\n"
"inline vec2 operator/(const vec2&a,const vec2&b){return vec2(a.x/b.x,a.y/b.y);}\n"
"inline vec3 operator/(const vec3&a,const vec3&b){return vec3(a.x/b.x,a.y/b.y,a.z/b.z);}\n"
"inline vec4 operator/(const vec4&a,const vec4&b){return vec4(a.x/b.x,a.y/b.y,a.z/b.z,a.w/b.w);}\n"
"inline vec2 operator*(const vec2&a,float s){return vec2(a.x*s,a.y*s);} inline vec2 operator*(float s,const vec2&a){return a*s;}\n"
"inline vec3 operator*(const vec3&a,float s){return vec3(a.x*s,a.y*s,a.z*s);} inline vec3 operator*(float s,const vec3&a){return a*s;}\n"
"inline vec4 operator*(const vec4&a,float s){return vec4(a.x*s,a.y*s,a.z*s,a.w*s);} inline vec4 operator*(float s,const vec4&a){return a*s;}\n"
"inline vec2 operator/(const vec2&a,float s){return vec2(a.x/s,a.y/s);} inline vec3 operator/(const vec3&a,float s){return vec3(a.x/s,a.y/s,a.z/s);} inline vec4 operator/(const vec4&a,float s){return vec4(a.x/s,a.y/s,a.z/s,a.w/s);}\n"
"inline vec2 operator-(const vec2&a){return vec2(-a.x,-a.y);} inline vec3 operator-(const vec3&a){return vec3(-a.x,-a.y,-a.z);} inline vec4 operator-(const vec4&a){return vec4(-a.x,-a.y,-a.z,-a.w);}\n"
"inline float min_(float a,float b){return std::min(a,b);} inline float max_(float a,float b){return std::max(a,b);}\n"
"inline float clamp_(float x,float lo,float hi){return std::max(lo,std::min(x,hi));}\n"
"inline float mix_(float a,float b,float t){return a+(b-a)*t;}\n"
"inline float step_(float e,float x){return x<e?0.f:1.f;}\n"
"inline float smoothstep_(float e0,float e1,float x){float t=clamp_((x-e0)/(e1-e0),0.f,1.f);return t*t*(3.f-2.f*t);}\n"
"inline float dot_(const vec2&a,const vec2&b){return a.x*b.x+a.y*b.y;} inline float dot_(const vec3&a,const vec3&b){return a.x*b.x+a.y*b.y+a.z*b.z;} inline float dot_(const vec4&a,const vec4&b){return a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w;}\n"
"inline float length_(const vec2&a){return std::sqrt(dot_(a,a));} inline float length_(const vec3&a){return std::sqrt(dot_(a,a));} inline float length_(const vec4&a){return std::sqrt(dot_(a,a));}\n"
"inline vec2 normalize_(const vec2&a){float l=length_(a);return l>0.f?a*(1.f/l):a;} inline vec3 normalize_(const vec3&a){float l=length_(a);return l>0.f?a*(1.f/l):a;} inline vec4 normalize_(const vec4&a){float l=length_(a);return l>0.f?a*(1.f/l):a;}\n"
"inline float pow_(float a,float b){return std::pow(a,b);} inline float sqrt_(float x){return std::sqrt(x);} inline float floor_(float x){return std::floor(x);} inline float ceil_(float x){return std::ceil(x);}\n"
"inline float sin_(float x){return std::sin(x);} inline float cos_(float x){return std::cos(x);} inline float atan_(float y,float x){return std::atan2(y,x);}\n"
"#define min min_\n#define max max_\n#define clamp clamp_\n#define mix mix_\n#define step step_\n#define smoothstep smoothstep_\n#define dot dot_\n#define length length_\n#define normalize normalize_\n#define pow pow_\n#define sqrt sqrt_\n#define floor floor_\n#define ceil ceil_\n#define sin sin_\n#define cos cos_\n#define atan atan_\n#define round roundf_\n#define abs br_abs\n"
;

struct ExecOut
{
   bool built;
   bool ran;
   std::vector<std::vector<double> > frames;
   std::string compileLog;
   std::string runLog;
   std::string dir;
};

static std::string ResolveCxx()
{
   const char* env = getenv("BR_TEST_CXX");
   if (env && *env) return env;
   env = getenv("CXX");
   if (env && *env) return env;
   return "c++";
}

static ExecOut ExecuteGlsl(const std::string& glslIn,
                          const std::map<std::string,double>& uniforms,
                          int repeats, bool sanitize)
{
   ExecOut out;
   out.built = false; out.ran = false;

   const char* tmp = getenv("TMPDIR");
   if (!tmp || !*tmp) tmp = "/tmp";
   std::string tmpl = std::string(tmp) + "/brtest-XXXXXX";
   std::vector<char> buf(tmpl.begin(), tmpl.end());
   buf.push_back(0);
   char* dir = mkdtemp(&buf[0]);
   if (!dir) { out.compileLog = "mkdtemp failed"; return out; }
   out.dir = dir;

   // Strip version/line directives and rewrite swizzles for the C++ backend.
   std::string glsl;
   {
      std::istringstream in(glslIn);
      std::string line;
      auto startsWith = [](const std::string& s, const char* pfx) {
         size_t n = std::strlen(pfx);
         return s.size() >= n && s.compare(0, n, pfx) == 0;
      };
      while (std::getline(in, line))
      {
         std::string t = line;
         while (!t.empty() && (t[t.size()-1] == '\r' || t[t.size()-1] == '\n')) t.erase(t.size()-1);
         std::string trimmed = t;
         size_t p = trimmed.find_first_not_of(" \t");
         if (p != std::string::npos) trimmed = trimmed.substr(p);
         if (startsWith(trimmed, "#version")) continue;
         if (startsWith(trimmed, "#line")) continue;
         glsl += t + "\n";
      }
   }
   glsl = RewriteSwizzles(glsl);

   std::ostringstream runner;
   runner << kShimHeader << "\n";
   runner << "#define uniform\n";
   runner << "#define in\n";
   runner << "#define main br_generated_main\n";
   runner << glsl << "\n";
   runner << "#undef main\n";
   runner << "#undef uniform\n";
   runner << "#undef in\n";
   runner << "int main() {\n";
   for (std::map<std::string,double>::const_iterator u = uniforms.begin(); u != uniforms.end(); ++u)
      runner << "    " << u->first << " = " << u->second << ";\n";
   runner << "    for (int rep = 0; rep < " << repeats << "; ++rep) {\n";
   runner << "        br_generated_main();\n";
   runner << "        std::printf(\"BR_RESULT %d %.9g %.9g %.9g %.9g\\n\", rep,\n";
   runner << "            (double)gl_FragData[0].x, (double)gl_FragData[0].y,\n";
   runner << "            (double)gl_FragData[0].z, (double)gl_FragData[0].w);\n";
   runner << "    }\n";
   runner << "    return 0;\n";
   runner << "}\n";

   std::string runnerPath = out.dir + "/runner.cpp";
   if (!WriteFile(runnerPath, runner.str())) { out.compileLog = "write runner failed"; return out; }

   std::string cxx = ResolveCxx();
   std::ostringstream cmd;
   cmd << "cd " << out.dir << " && " << cxx << " -std=c++11 -O0";
   if (sanitize) cmd << " -fsanitize=address,undefined -g";
   cmd << " runner.cpp -o runner 2> compile.log";
   int rc = std::system(cmd.str().c_str());
   (void)rc;
   out.compileLog = ReadFile(out.dir + "/compile.log");
   if (out.compileLog.find("error:") != std::string::npos || out.compileLog.find("Error") != std::string::npos)
      return out;
   // Also fail if the binary was not produced.
   struct stat st;
   if (stat((out.dir + "/runner").c_str(), &st) != 0)
   {
      out.compileLog += "\n(runner binary missing)";
      return out;
   }
   out.built = true;

   std::string runCmd = "cd " + out.dir + " && ./runner > run.log 2>&1";
   int rrc = std::system(runCmd.c_str());
   out.runLog = ReadFile(out.dir + "/run.log");
   if (rrc != 0) return out;

   std::istringstream log(out.runLog);
   std::string line;
   while (std::getline(log, line))
   {
      if (line.find("BR_RESULT") == std::string::npos) continue;
      std::istringstream ls(line);
      std::string tag; int rep; double v[4];
      ls >> tag >> rep >> v[0] >> v[1] >> v[2] >> v[3];
      if (ls) out.frames.push_back(std::vector<double>(v, v + 4));
   }
   out.ran = !out.frames.empty();
   return out;
}

static bool CheckFrame(const ExecOut& e, size_t frame, double x, double y, double z, double w, double eps = 1e-3)
{
   if (!e.ran || frame >= e.frames.size())
   {
      std::fprintf(stderr, "expected result frame %zu; built=%d ran=%d log=%s\n",
                   frame, (int)e.built, (int)e.ran, e.runLog.c_str());
      if (!e.compileLog.empty()) std::fprintf(stderr, "compile log:\n%s\n", e.compileLog.c_str());
      return false;
   }
   const std::vector<double>& v = e.frames[frame];
   bool ok = Nearly(v[0], x, eps) && Nearly(v[1], y, eps) && Nearly(v[2], z, eps) && Nearly(v[3], w, eps);
   if (!ok)
      std::fprintf(stderr, "frame %zu got (%.6f,%.6f,%.6f,%.6f) expected (%.6f,%.6f,%.6f,%.6f)\n",
                   frame, v[0], v[1], v[2], v[3], x, y, z, w);
   return ok;
}

// ---------------------------------------------------------------------------
// Independent CPU references
// ---------------------------------------------------------------------------

static double RefSum3(double n)
{
   if (n < 0.5) return 0.0;
   return n + RefSum3(n - 1.0);
}

static double RefTree(int n, double seed)
{
   double a = seed + (double)n;
   if (n <= 0) return a;
   double left = RefTree(n - 1, a * 0.5);
   double right = RefTree(n - 1, a * 0.25);
   return left + right + a;
}

static double RefOd(double x);
static double RefEv(double x)
{
   if (x < 1.0) return 1.0;
   return RefOd(x - 1.0) + 1.0;
}
static double RefOd(double x) { return RefEv(x - 1.0) * 2.0; }
static int RefCnt(int n) { if (n <= 0) return 0; return RefCnt(n - 1) + 1; }

static int RefLoopLimit(int n) { if (n <= 0) return 4; return RefLoopLimit(n - 1) + 1; }
static double RefLoopRec(int n)
{
   if (n <= 0) return 100.0;
   double acc = 0.0;
   for (int i = 0; i < RefLoopLimit(n); i = i + 1)
   {
      if (i == 1) continue;
      if (i == 3) break;
      acc += RefLoopRec(n - 1);
   }
   return acc + RefLoopRec(n - 1);
}

static double RefInner(int k) { if (k <= 0) return 2.0; return 1.0 + RefInner(k - 1); }
static double RefOuter(int n)
{
   if (n <= 0) return RefInner(0);
   return RefInner(n) + RefOuter(n - 1);
}

static void RefVrec(double px, double py, int n, double& ox, double& oy)
{
   if (n <= 0) { ox = px; oy = py; return; }
   double qx = px * 1.5 + 0.1;
   double qy = py * 1.5 + 0.2;
   double rx, ry;
   RefVrec(qx, qy, n - 1, rx, ry);
   ox = rx + px;
   oy = ry + py;
}

// ---------------------------------------------------------------------------
// Test cases: group lowering
// ---------------------------------------------------------------------------

static int CaseLowerBasicTwoCalls(void)
{
   const char* src =
      "float sum(float n){ if(n<0.5) return 0.0; return n+sum(n-1.0); }"
      "float4 main():COLOR0{ return float4(sum(3.0), sum(5.0), 0.25, 1.0); }";
   CompileResult cr = CompileBounded(src, 8);
   TASK_CHECK(cr.ok);
   TASK_CHECK(cr.uniformCount == 0);
   TASK_CHECK(CallGraphCycle(cr.glsl).empty());
   TASK_CHECK(cr.glsl.find("br_rc0_fn0") != std::string::npos);
   TASK_CHECK(cr.glsl.find("float sum(") == std::string::npos); // recursive def not emitted

   ExecOut e = ExecuteGlsl(cr.glsl, std::map<std::string,double>(), 2, false);
   if (!e.built) std::fprintf(stderr, "basic runner compile:\n%s\n", e.compileLog.c_str());
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   TASK_CHECK(CheckFrame(e, 0, RefSum3(3.0), RefSum3(5.0), 0.25, 1.0));
   // Second fragment execution must reproduce the same values (no leaked state).
   TASK_CHECK(CheckFrame(e, 1, RefSum3(3.0), RefSum3(5.0), 0.25, 1.0));
   return 0;
}

static int CaseLowerVectorSwizzle(void)
{
   const char* src =
      "float2 vrec(float2 p, int n) {"
      "  if (n <= 0) return p;"
      "  float2 q = p * 1.5 + float2(0.1, 0.2);"
      "  return vrec(q, n - 1) + p;"
      "}"
      "float4 main():COLOR0{"
      "  float2 c = vrec(float2(1.0, 2.0), 3);"
      "  return float4(c.xy, c.x + c.y, 1.0);"
      "}";
   CompileResult cr = CompileBounded(src, 16);
   if (!cr.ok) std::fprintf(stderr, "%s\n", cr.log.c_str());
   TASK_CHECK(cr.ok);
   TASK_CHECK(CallGraphCycle(cr.glsl).empty());
   ExecOut e = ExecuteGlsl(cr.glsl, std::map<std::string,double>(), 1, false);
   if (!e.built) std::fprintf(stderr, "compile:\n%s\n", e.compileLog.c_str());
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   double rx, ry; RefVrec(1.0, 2.0, 3, rx, ry);
   TASK_CHECK(CheckFrame(e, 0, rx, ry, rx + ry, 1.0, 2e-3));
   return 0;
}

static int CaseLowerOverloadHelperMix(void)
{
   const char* src =
      "float sq(float x){ return x*x; }"
      "float rec(float x){ if(x<=0.0) return 0.0; return sq(x) + rec(x-1.0); }"
      "float rec(int n){ return rec(float(n)) + 100.0; }"
      "float4 main():COLOR0{ return float4(rec(4), rec(2.0), 0.0, 1.0); }";
   CompileResult cr = CompileBounded(src, 16);
   if (!cr.ok) std::fprintf(stderr, "%s\n", cr.log.c_str());
   TASK_CHECK(cr.ok);
   TASK_CHECK(CallGraphCycle(cr.glsl).empty());
   ExecOut e = ExecuteGlsl(cr.glsl, std::map<std::string,double>(), 1, false);
   if (!e.built) std::fprintf(stderr, "compile:\n%s\n", e.compileLog.c_str());
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   // rec(float) recurrence: rec(x)=x^2+rec(x-1), base x<=0 -> 0.
   double recF[5]; recF[0] = 0.0;
   for (int i = 1; i <= 4; ++i) recF[i] = (double)i * i + recF[i-1];
   double expectedInt = recF[4] + 100.0; // rec(int) delegates to rec(float)
   TASK_CHECK(CheckFrame(e, 0, expectedInt, recF[2], 0.0, 1.0));
   return 0;
}

static int CaseLowerTwoCallsOneExpr(void)
{
   // Two recursive calls in a single expression: the first completed operand
   // and the parent frame values must survive the second call; each call uses
   // its own frame/temp storage.  comb(n) = 5 * comb(n-1), comb(0)=1.
   const char* src =
      "float comb(int n) {"
      "  if (n <= 0) return 1.0;"
      "  return comb(n-1) * 2.0 + comb(n-1) * 3.0;"
      "}"
      "float4 main():COLOR0{ float v = comb(3); return float4(v, v, 0.0, 1.0); }";
   CompileResult cr = CompileBounded(src, 16);
   if (!cr.ok) std::fprintf(stderr, "%s\n", cr.log.c_str());
   TASK_CHECK(cr.ok);
   TASK_CHECK(CallGraphCycle(cr.glsl).empty());
   ExecOut e = ExecuteGlsl(cr.glsl, std::map<std::string,double>(), 1, false);
   if (!e.built) std::fprintf(stderr, "compile:\n%s\n", e.compileLog.c_str());
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   double ref = 1.0;
   for (int i = 0; i < 3; ++i) ref *= 5.0; // comb(3) = 125
   TASK_CHECK(CheckFrame(e, 0, ref, ref, 0.0, 1.0));
   return 0;
}

static int CaseLowerUniformInRecursion(void)
{
   // uGain is referenced ONLY inside the recursive component; reflection must
   // still expose it (shared global GlslSymbol attached to the trampolines)
   // and the generated state machine must read the host uniform.
   const char* src =
      "uniform float uGain;"
      "float gainRec(int n){"
      "  if(n<=0) return 1.0;"
      "  return uGain * gainRec(n-1);"
      "}"
      "float4 main():COLOR0{ float v = gainRec(4); return float4(v, 0.0, 0.5, 1.0); }";
   CompileResult cr = CompileBounded(src, 16);
   if (!cr.ok) std::fprintf(stderr, "%s\n", cr.log.c_str());
   TASK_CHECK(cr.ok);
   TASK_CHECK(cr.uniformCount == 1);
   TASK_CHECK(!cr.uniformNames.empty() && cr.uniformNames[0] == "uGain");
   TASK_CHECK(CallGraphCycle(cr.glsl).empty());
   std::map<std::string,double> uni; uni["uGain"] = 2.0;
   ExecOut e = ExecuteGlsl(cr.glsl, uni, 1, false);
   if (!e.built) std::fprintf(stderr, "compile:\n%s\n", e.compileLog.c_str());
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   TASK_CHECK(CheckFrame(e, 0, 16.0, 0.0, 0.5, 1.0)); // 2^4
   return 0;
}

// ---------------------------------------------------------------------------
// Test cases: group continuations
// ---------------------------------------------------------------------------

static int CaseContTwoChildSiblings(void)
{
   const char* src =
      "float tree(int n, float seed) {"
      "  float a = seed + float(n);"
      "  if (n <= 0) return a;"
      "  float left = tree(n-1, a*0.5);"
      "  float right = tree(n-1, a*0.25);"
      "  return left + right + a;"
      "}"
      "float4 main():COLOR0{ float v = tree(4, 1.0); return float4(v, v*0.5, 0.5, 1.0); }";
   CompileResult cr = CompileBounded(src, 32);
   if (!cr.ok) std::fprintf(stderr, "%s\n", cr.log.c_str());
   TASK_CHECK(cr.ok);
   TASK_CHECK(CallGraphCycle(cr.glsl).empty());
   ExecOut e = ExecuteGlsl(cr.glsl, std::map<std::string,double>(), 1, false);
   if (!e.built) std::fprintf(stderr, "compile:\n%s\n", e.compileLog.c_str());
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   double ref = RefTree(4, 1.0);
   TASK_CHECK(CheckFrame(e, 0, ref, ref * 0.5, 0.5, 1.0, 1e-3));
   return 0;
}

static int CaseContMutualOverloads(void)
{
   const char* src =
      "float ev(float x);"
      "float od(float x);"
      "float ev(float x){ if(x < 1.0) return 1.0; return od(x-1.0) + 1.0; }"
      "float od(float x){ return ev(x-1.0) * 2.0; }"
      "int cnt(int n){ if(n<=0) return 0; return cnt(n-1) + 1; }"
      "float4 main():COLOR0{ return float4(ev(5.0), float(cnt(3)), od(4.0), 1.0); }";
   CompileResult cr = CompileBounded(src, 32);
   if (!cr.ok) std::fprintf(stderr, "%s\n", cr.log.c_str());
   TASK_CHECK(cr.ok);
   std::string cyc = CallGraphCycle(cr.glsl);
   if (!cyc.empty()) std::fprintf(stderr, "cycle: %s\n", cyc.c_str());
   TASK_CHECK(cr.ok);
   TASK_CHECK(cyc.empty());
   // Two independently lowered components must both be present.
   TASK_CHECK(cr.glsl.find("br_rc0_run") != std::string::npos);
   TASK_CHECK(cr.glsl.find("br_rc1_run") != std::string::npos);
   ExecOut e = ExecuteGlsl(cr.glsl, std::map<std::string,double>(), 1, false);
   if (!e.built) std::fprintf(stderr, "compile:\n%s\n", e.compileLog.c_str());
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   TASK_CHECK(CheckFrame(e, 0, RefEv(5.0), (double)RefCnt(3), RefOd(4.0), 1.0));
   return 0;
}

static int CaseContLoopRecovery(void)
{
   const char* src =
      "int loopLimit(int n){ if (n <= 0) return 4; return loopLimit(n - 1) + 1; }"
      "float loopRec(int n) {"
      "  if (n <= 0) return 100.0;"
      "  float acc = 0.0;"
      "  for (int i = 0; i < loopLimit(n); i = i + 1) {"
      "    if (i == 1) continue;"
      "    if (i == 3) break;"
      "    acc += loopRec(n - 1);"
      "  }"
      "  return acc + loopRec(n - 1);"
      "}"
      "float4 main():COLOR0{ float v = loopRec(1); return float4(v, v - 1.0, 0.25, 1.0); }";
   CompileResult cr = CompileBounded(src, 16);
   if (!cr.ok) std::fprintf(stderr, "%s\n", cr.log.c_str());
   TASK_CHECK(cr.ok);
   TASK_CHECK(CallGraphCycle(cr.glsl).empty());
   ExecOut e = ExecuteGlsl(cr.glsl, std::map<std::string,double>(), 1, false);
   if (!e.built) std::fprintf(stderr, "compile:\n%s\n", e.compileLog.c_str());
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   double ref = RefLoopRec(1);
   TASK_CHECK(CheckFrame(e, 0, ref, ref - 1.0, 0.25, 1.0, 1e-3));
   return 0;
}

static double RefDeep(int k) { if (k <= 0) return 0.0; return 1.0 + RefDeep(k - 1); }
static double RefDoRec(int n)
{
   double s = 0.0;
   int i = 0;
   do {
      s += RefDeep(n - i);
      i = i + 1;
   } while (i < 3);
   if (n <= 0) return s;
   return s + RefDoRec(n - 1);
}

static int CaseContDoWhile(void)
{
   // do-while with a recursive call in the body and an assignment increment;
   // the state machine must resume at the actual suspension point and preserve
   // the loop's i/s locals.
   const char* src =
      "float deep(int k){ if(k<=0) return 0.0; return 1.0 + deep(k-1); }"
      "float doRec(int n) {"
      "  float s = 0.0;"
      "  int i = 0;"
      "  do {"
      "    s += deep(n - i);"
      "    i = i + 1;"
      "  } while (i < 3);"
      "  if (n <= 0) return s;"
      "  return s + doRec(n - 1);"
      "}"
      "float4 main():COLOR0{ float v = doRec(3); return float4(v, v*2.0, 0.5, 1.0); }";
   CompileResult cr = CompileBounded(src, 16);
   if (!cr.ok) std::fprintf(stderr, "%s\n", cr.log.c_str());
   TASK_CHECK(cr.ok);
   TASK_CHECK(CallGraphCycle(cr.glsl).empty());
   ExecOut e = ExecuteGlsl(cr.glsl, std::map<std::string,double>(), 1, false);
   if (!e.built) std::fprintf(stderr, "compile:\n%s\n", e.compileLog.c_str());
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   double ref = RefDoRec(3); // 10
   TASK_CHECK(CheckFrame(e, 0, ref, ref * 2.0, 0.5, 1.0, 1e-3));
   return 0;
}

static int CaseContShortCircuit(void)
{
   const char* src =
      "bool boom(float n){ return boom(n + 1.0); }"
      "uniform float uMode;"
      "float4 main():COLOR0{"
      "  float a = ((uMode < 0.5) && boom(1000.0)) ? 1.0 : 2.0;"
      "  float b = ((uMode > 0.5) || boom(1000.0)) ? 3.0 : 4.0;"
      "  return float4(a, b, 0.0, 1.0);"
      "}";
   CompileResult cr = CompileBounded(src, 4);
   if (!cr.ok) std::fprintf(stderr, "%s\n", cr.log.c_str());
   TASK_CHECK(cr.ok);
   TASK_CHECK(cr.uniformCount >= 1);
   TASK_CHECK(CallGraphCycle(cr.glsl).empty());
   std::map<std::string,double> uni; uni["uMode"] = 1.0;
   ExecOut e = ExecuteGlsl(cr.glsl, uni, 1, false);
   if (!e.built) std::fprintf(stderr, "compile:\n%s\n", e.compileLog.c_str());
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   // The recursive boom branches are dead due to short circuit; depth 4 would
   // overflow instantly if they were evaluated.
   TASK_CHECK(CheckFrame(e, 0, 2.0, 3.0, 0.0, 1.0));
   return 0;
}

static int CaseContNestedComponents(void)
{
   const char* src =
      "float inner(int k){ if(k<=0) return 2.0; return 1.0 + inner(k-1); }"
      "float outer(int n){ if(n<=0) return inner(0); return inner(n) + outer(n-1); }"
      "float4 main():COLOR0{"
      "  float x = outer(3);"
      "  float y = outer(2) + outer(1);"
      "  return float4(x, y, inner(1), 1.0);"
      "}";
   CompileResult cr = CompileBounded(src, 8);
   if (!cr.ok) std::fprintf(stderr, "%s\n", cr.log.c_str());
   TASK_CHECK(cr.ok);
   TASK_CHECK(CallGraphCycle(cr.glsl).empty());
   ExecOut e = ExecuteGlsl(cr.glsl, std::map<std::string,double>(), 2, false);
   if (!e.built) std::fprintf(stderr, "compile:\n%s\n", e.compileLog.c_str());
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   TASK_CHECK(CheckFrame(e, 0, RefOuter(3), RefOuter(2) + RefOuter(1), RefInner(1), 1.0));
   TASK_CHECK(CheckFrame(e, 1, RefOuter(3), RefOuter(2) + RefOuter(1), RefInner(1), 1.0));
   return 0;
}

// ---------------------------------------------------------------------------
// Test cases: group limits
// ---------------------------------------------------------------------------

static const char* kDepthShader =
   "float down(float n){ if(n<=0.0) return 0.0; return 1.0 + down(n-1.0); }"
   "float4 main():COLOR0{ return float4(down(%s), 0.0, 0.0, 1.0); }";

static std::string DepthSrc(const char* arg)
{
   char buf[256];
   std::snprintf(buf, sizeof(buf), kDepthShader, arg);
   return std::string(buf);
}

static int CaseLimitExactBoundary(void)
{
   // maxDepth=8: down(7) activates exactly 8 frames (n=7..0) -> success.
   CompileResult ok8 = CompileBounded(DepthSrc("7.0"), 8);
   TASK_CHECK(ok8.ok);
   ExecOut eOk = ExecuteGlsl(ok8.glsl, std::map<std::string,double>(), 1, true);
   TASK_CHECK(eOk.built);
   TASK_CHECK(eOk.ran);
   TASK_CHECK(CheckFrame(eOk, 0, 7.0, 0.0, 0.0, 1.0));

   // down(8) needs 9 frames at depth 8 -> overflow color, ASAN-clean.
   CompileResult over8 = CompileBounded(DepthSrc("8.0"), 8);
   TASK_CHECK(over8.ok);
   TASK_CHECK(CallGraphCycle(over8.glsl).empty());
   ExecOut eOver = ExecuteGlsl(over8.glsl, std::map<std::string,double>(), 2, true);
   TASK_CHECK(eOver.built);
   TASK_CHECK(eOver.ran);
   TASK_CHECK(CheckFrame(eOver, 0, 1.0, 0.0, 1.0, 1.0));
   TASK_CHECK(CheckFrame(eOver, 1, 1.0, 0.0, 1.0, 1.0)); // reset between fragment runs

   // Same over-demand with depth 9 now fits exactly -> value 8.
   CompileResult ok9 = CompileBounded(DepthSrc("8.0"), 9);
   TASK_CHECK(ok9.ok);
   ExecOut e9 = ExecuteGlsl(ok9.glsl, std::map<std::string,double>(), 1, true);
   TASK_CHECK(e9.built);
   TASK_CHECK(e9.ran);
   TASK_CHECK(CheckFrame(e9, 0, 8.0, 0.0, 0.0, 1.0));
   return 0;
}

static int CaseLimitInvalidDepth(void)
{
   std::string srcStr = DepthSrc("3.0");
   const char* src = srcStr.c_str();
   EnsureHlslInit();
   ShHandle h0 = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
   TASK_CHECK(h0 != 0);
   int p0 = Hlsl2Glsl_ParseBoundedRecursion(h0, src, 0, ETargetGLSL_120, 0, 0);
   const char* log0 = Hlsl2Glsl_GetInfoLog(h0);
   TASK_CHECK(p0 == 0);
   TASK_CHECK(log0 && ContainsCI(log0, "maxDepth"));
   Hlsl2Glsl_DestructCompiler(h0);

   ShHandle h65 = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
   TASK_CHECK(h65 != 0);
   int p65 = Hlsl2Glsl_ParseBoundedRecursion(h65, src, 65, ETargetGLSL_120, 0, 0);
   const char* log65 = Hlsl2Glsl_GetInfoLog(h65);
   TASK_CHECK(p65 == 0);
   TASK_CHECK(log65 && ContainsCI(log65, "[1,64]"));
   Hlsl2Glsl_DestructCompiler(h65);

   // Depth 1 is a legal bound: a non-recursive-ish shallow call at the boundary
   // (down(0) is the base case and pushes exactly one frame).
   CompileResult d1 = CompileBounded(DepthSrc("0.0"), 1);
   TASK_CHECK(d1.ok);
   ExecOut e1 = ExecuteGlsl(d1.glsl, std::map<std::string,double>(), 1, false);
   TASK_CHECK(e1.ran);
   TASK_CHECK(CheckFrame(e1, 0, 0.0, 0.0, 0.0, 1.0));
   return 0;
}

static int CaseLimitDepthDoesNotCopyProgram(void)
{
   const char* src =
      "float countdown(float n){ if(n<=0.0) return 0.0; return countdown(n-1.0)+1.0; }"
      "float4 main():COLOR0{ return float4(countdown(3.0),0.0,0.0,1.0); }";
   CompileResult d8 = CompileBounded(src, 8);
   CompileResult d32 = CompileBounded(src, 32);
   TASK_CHECK(d8.ok);
   TASK_CHECK(d32.ok);

   int cases8 = CountDispatchBlocks(d8.glsl);
   int cases32 = CountDispatchBlocks(d32.glsl);
   TASK_CHECK(cases8 >= 1);
   TASK_CHECK(cases8 == cases32); // dispatch states do not multiply with depth

   std::map<std::string,std::string> b8 = ExtractFunctionBodies(d8.glsl);
   std::map<std::string,std::string> b32 = ExtractFunctionBodies(d32.glsl);
   TASK_CHECK(b8.size() == b32.size()); // same number of functions

   TASK_CHECK(d8.glsl.find("brStk0[8]") != std::string::npos);
   TASK_CHECK(d32.glsl.find("brStk0[32]") != std::string::npos);
   TASK_CHECK(d8.glsl.find("br_depth >= 8") != std::string::npos);
   TASK_CHECK(d32.glsl.find("br_depth >= 32") != std::string::npos);

   // Normalize only the depth-dependent storage/bound constants; the generated
   // dispatch program must be textually identical otherwise.
   std::string n8 = d8.glsl;
   std::string n32 = d32.glsl;
   static const char* pairs[][2] = { {"brStk0[8]","brStk0[D]"}, {"br_depth >= 8","br_depth >= D"} };
   for (size_t i = 0; i < sizeof(pairs)/sizeof(pairs[0]); ++i)
   {
      size_t p;
      while ((p = n8.find(pairs[i][0])) != std::string::npos) n8.replace(p, std::strlen(pairs[i][0]), pairs[i][1]);
   }
   static const char* pairs32[][2] = { {"brStk0[32]","brStk0[D]"}, {"br_depth >= 32","br_depth >= D"} };
   for (size_t i = 0; i < sizeof(pairs32)/sizeof(pairs32[0]); ++i)
   {
      size_t p;
      while ((p = n32.find(pairs32[i][0])) != std::string::npos) n32.replace(p, std::strlen(pairs32[i][0]), pairs32[i][1]);
   }
   if (n8 != n32)
   {
      std::fprintf(stderr, "depth 8 vs 32 programs differ beyond bounds\n");
      // Find first divergence for the log.
      size_t m = std::min(n8.size(), n32.size()), k = 0;
      while (k < m && n8[k] == n32[k]) ++k;
      std::fprintf(stderr, "first diff at %zu: ...%s vs %s...\n", k,
                  n8.substr(k, 80).c_str(), n32.substr(k, 80).c_str());
   }
   TASK_CHECK(n8 == n32);
   return 0;
}

// ---------------------------------------------------------------------------
// Test cases: group compat
// ---------------------------------------------------------------------------

static const char* kGoldenShader =
   "uniform float gain; float shade(float x){return x*x+0.5;} float4 main():COLOR0{return float4(shade(gain),gain*2.0,0.25,1.0);}";

static const char* kGoldenGlsl =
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

static int CaseCompatGoldenAndReflection(void)
{
   CompileResult plain = CompilePlain(kGoldenShader);
   if (!plain.ok) std::fprintf(stderr, "plain compile: %s\n", plain.log.c_str());
   TASK_CHECK(plain.ok);
   TASK_CHECK(plain.glsl == kGoldenGlsl); // byte-for-byte ordinary output

   TASK_CHECK(plain.uniformCount == 1);
   EnsureHlslInit();
   ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
   TASK_CHECK(h != 0);
   TASK_CHECK(Hlsl2Glsl_Parse(h, kGoldenShader, ETargetGLSL_120, 0, 0));
   TASK_CHECK(Hlsl2Glsl_Translate(h, "main", ETargetGLSL_120, 0));
   int nuni = Hlsl2Glsl_GetUniformCount(h);
   const ShUniformInfo* ui = Hlsl2Glsl_GetUniformInfo(h);
   TASK_CHECK(nuni == 1);
   TASK_CHECK(ui && std::string(ui[0].name) == "gain");
   TASK_CHECK(ui[0].type == EShTypeFloat);
   TASK_CHECK(ui[0].arraySize == 0);
   Hlsl2Glsl_DestructCompiler(h);

   // The bounded API on a non-recursive shader must preserve the same output.
   CompileResult bounded = CompileBounded(kGoldenShader, 8);
   TASK_CHECK(bounded.ok);
   TASK_CHECK(bounded.glsl == kGoldenGlsl);
   std::map<std::string,double> uni; uni["gain"] = 0.5;
   ExecOut e = ExecuteGlsl(bounded.glsl, uni, 1, false);
   if (!e.built) std::fprintf(stderr, "compile:\n%s\n", e.compileLog.c_str());
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   TASK_CHECK(CheckFrame(e, 0, 0.75, 1.0, 0.25, 1.0));
   return 0;
}

static int CaseCompatPlainCycleDiagnostic(void)
{
   const char* rec =
      "float sum(float n){if(n<0.5)return 0.0;return n+sum(n-1.0);}"
      "float4 main():COLOR0{return float4(sum(3.0),0.0,0.0,1.0);}";
   CompileResult cr = CompilePlain(rec);
   TASK_CHECK(!cr.ok); // clean failure, not a crash
   TASK_CHECK(ContainsCI(cr.log, "cycle"));
   TASK_CHECK(ContainsCI(cr.log, "sum"));

   // Mutual cycle message names the component.
   const char* mutual =
      "float a(float x); float b(float x);"
      "float a(float x){ return b(x-1.0); }"
      "float b(float x){ return a(x-1.0); }"
      "float4 main():COLOR0{ return float4(a(3.0),0.0,0.0,1.0); }";
   CompileResult cm = CompilePlain(mutual);
   TASK_CHECK(!cm.ok);
   TASK_CHECK(ContainsCI(cm.log, "cycle"));
   TASK_CHECK(ContainsCI(cm.log, "a"));
   TASK_CHECK(ContainsCI(cm.log, "b"));
   return 0;
}

static int CaseCompatUncalledRecursionIgnored(void)
{
   const char* src =
      "float helper(float x){ return x + 1.0; }"
      "float unusedRec(float x){ return unusedRec(x + 1.0) + 1.0; }"
      "float4 main():COLOR0{ return float4(helper(2.0), 0.0, 0.0, 1.0); }";
   CompileResult cr = CompileBounded(src, 8);
   if (!cr.ok) std::fprintf(stderr, "%s\n", cr.log.c_str());
   TASK_CHECK(cr.ok);
   TASK_CHECK(cr.glsl.find("unusedRec") == std::string::npos);
   TASK_CHECK(CallGraphCycle(cr.glsl).empty());
   ExecOut e = ExecuteGlsl(cr.glsl, std::map<std::string,double>(), 1, false);
   TASK_CHECK(e.built);
   TASK_CHECK(e.ran);
   TASK_CHECK(CheckFrame(e, 0, 3.0, 0.0, 0.0, 1.0));
   return 0;
}

static int CaseCompatUnsupportedReachablePosition(void)
{
   const char* src =
      "float arrRec(float n) {"
      "  float a[3]; a[0] = n;"
      "  if (n < 0.5) return a[0];"
      "  return n + arrRec(n - 1.0);"
      "}"
      "float4 main():COLOR0{ return float4(arrRec(3.0), 0.0, 0.0, 1.0); }";
   CompileResult cr = CompileBounded(src, 8);
   TASK_CHECK(!cr.ok); // positioned unsupported error, no successful partial shader
   TASK_CHECK(ContainsCI(cr.log, "array"));
   TASK_CHECK(cr.log.find('(') != std::string::npos); // source position reported
   return 0;
}

// ---------------------------------------------------------------------------
// Registry consumed by task_support/driver.c
// ---------------------------------------------------------------------------

const struct task_case task_cases[] =
{
   { "lowering",     "basic_two_calls",        CaseLowerBasicTwoCalls },
   { "lowering",     "vector_swizzle",        CaseLowerVectorSwizzle },
   { "lowering",     "overload_helper_mix",   CaseLowerOverloadHelperMix },
   { "lowering",     "two_calls_one_expr",    CaseLowerTwoCallsOneExpr },
   { "lowering",     "uniform_in_recursion",   CaseLowerUniformInRecursion },

   { "continuations","two_child_siblings",    CaseContTwoChildSiblings },
   { "continuations","mutual_overloads",      CaseContMutualOverloads },
   { "continuations","loop_recovery",         CaseContLoopRecovery },
   { "continuations","do_while_recovery",     CaseContDoWhile },
   { "continuations","short_circuit_dead",    CaseContShortCircuit },
   { "continuations","nested_components",     CaseContNestedComponents },

   { "limits",      "exact_depth_boundary",  CaseLimitExactBoundary },
   { "limits",      "invalid_depth",         CaseLimitInvalidDepth },
   { "limits",      "depth_no_code_copy",     CaseLimitDepthDoesNotCopyProgram },

   { "compat",       "golden_and_reflection", CaseCompatGoldenAndReflection },
   { "compat",       "plain_cycle_diagnostic",CaseCompatPlainCycleDiagnostic },
   { "compat",       "uncalled_recursion",    CaseCompatUncalledRecursionIgnored },
   { "compat",       "unsupported_position",  CaseCompatUnsupportedReachablePosition },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
