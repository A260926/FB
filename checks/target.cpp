// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.

// Registered checks for the structured source-origin diagnostics feature.
// These drive the real compiler through the public Hlsl2Glsl_* API with
// in-memory include callbacks and verify every field of the structured
// reports, plus the unchanged success translation/reflection path.

#include "hlsl2glsl.h"
#include "task_support/check.h"

#include <cstring>
#include <string>
#include <vector>

namespace
{

// In-memory include filesystem plus open/close accounting.
struct IncludeFs
{
    struct Entry { std::string name; std::string text; };
    std::vector<Entry> entries;
    int opens;
    int closes;

    IncludeFs() : opens(0), closes(0) {}

    void add(const char* name, const char* text)
    {
        Entry e;
        e.name = name;
        e.text = text;
        entries.push_back(e);
    }

    static bool C_DECL openCb(bool, const char* fname, const char*, const char*,
                              std::string& out, void* data)
    {
        IncludeFs* fs = static_cast<IncludeFs*>(data);
        for (size_t i = 0; i < fs->entries.size(); ++i)
        {
            if (fs->entries[i].name == fname)
            {
                out = fs->entries[i].text;
                ++fs->opens;
                return true;
            }
        }
        return false;
    }

    static void C_DECL closeCb(const char*, void* data)
    {
        ++static_cast<IncludeFs*>(data)->closes;
    }
};

bool strEq(const char* a, const char* b)
{
    return a && b && strcmp(a, b) == 0;
}

bool rangeEq(const Hlsl2Glsl_SourceRange& r, const char* file, int line,
             int colBegin, int colEnd)
{
    return strEq(r.begin.file, file) && r.begin.line == line &&
           r.begin.column == colBegin && r.end.column == colEnd &&
           r.end.line == line && strEq(r.end.file, file);
}

bool posHalfOpen(const Hlsl2Glsl_SourceRange& r)
{
    // Same-line ranges: end column must not precede begin column.
    return r.begin.line <= r.end.line &&
           (r.begin.line != r.end.line || r.end.column >= r.begin.column) &&
           r.begin.column >= 1 && r.end.column >= 1;
}

const Hlsl2Glsl_Diagnostic* firstOf(ShHandle h, const char* needle)
{
    int n = Hlsl2Glsl_GetDiagnosticCount(h);
    for (int i = 0; i < n; ++i)
    {
        const Hlsl2Glsl_Diagnostic* d = Hlsl2Glsl_GetDiagnostic(h, i);
        if (d && d->message && strstr(d->message, needle))
            return d;
    }
    return 0;
}

void ensureLibrary();
int parse(ShHandle h, const char* src, IncludeFs* fs = 0);

int parse(ShHandle h, const char* src, IncludeFs* fs)
{
    ensureLibrary();
    if (fs)
    {
        Hlsl2Glsl_ParseCallbacks cb = { IncludeFs::openCb, IncludeFs::closeCb, fs };
        return Hlsl2Glsl_Parse(h, src, ETargetGLSL_120, &cb, 0);
    }
    return Hlsl2Glsl_Parse(h, src, ETargetGLSL_120, 0, 0);
}

const char* kGoodShader =
    "uniform float4 gain; float4 main(float2 uv:TEXCOORD0):COLOR "
    "{ return uv.xxxx * gain; }";

// The C test driver owns main(), so initialize the library lazily on first use
// (never from a static constructor: cross-translation-unit global ordering and
// static-destructor pool/TLS teardown are both unsafe). Every case obtains a
// compiler through makeCompiler(), so initialization always precedes the
// library's ConstructCompiler assertion.
void ensureLibrary()
{
    static bool ready = false;
    if (!ready)
    {
        Hlsl2Glsl_Initialize();
        ready = true;
    }
}

ShHandle makeCompiler()
{
    ensureLibrary();
    return Hlsl2Glsl_ConstructCompiler(EShLangFragment);
}

} // namespace

// ---------------------------------------------------------------------------
// Group: origin
//   Positions, fragment spelling, macro frames, include chain, paste and the
//   argument-vs-body distinction are checked field by field.
// ---------------------------------------------------------------------------

static int origin_plain_token()
{
    ShHandle h = makeCompiler();
    const char* src = "float4 main():COLOR {\n  return bare_name;\n}\n";
    TASK_CHECK(parse(h, src) == 0);
    TASK_CHECK(Hlsl2Glsl_GetDiagnosticCount(h) >= 1);
    const Hlsl2Glsl_Diagnostic* d = firstOf(h, "undeclared identifier");
    TASK_CHECK(d != 0);
    // No macro and no include: chains empty, primary is the token itself.
    TASK_CHECK(d->expansionDepth == 0 && d->expansion == 0);
    TASK_CHECK(d->includeDepth == 0 && d->includes == 0);
    TASK_CHECK(d->fragmentCount == 1);
    TASK_CHECK(strEq(d->fragments[0].text, "bare_name"));
    TASK_CHECK(rangeEq(d->fragments[0].range, "", 2, 10, 19));
    TASK_CHECK(rangeEq(d->primary, "", 2, 10, 19));
    TASK_CHECK(posHalfOpen(d->primary));
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int origin_utf8_byte_columns()
{
    ShHandle h = makeCompiler();
    // Two 3-byte UTF-8 ideographs (6 bytes, but only two logical characters)
    // appear before the following token on the same physical line.
    static const char kUtf8[] =
        "float4 main():COLOR {\n  return \xE4\xB8\xAD\xE6\x96\x87 badtok;\n}\n";
    TASK_CHECK(parse(h, kUtf8) == 0);
    const Hlsl2Glsl_Diagnostic* d = Hlsl2Glsl_GetDiagnostic(h, 0);
    TASK_CHECK(d != 0);
    // The lexer reports the multibyte sequence itself at columns 10..16:
    // two characters occupy six UTF-8 byte columns, proving byte counting.
    static const unsigned char kExpectedBytes[] = { 0xe4, 0xb8, 0xad, 0xe6, 0x96, 0x87 };
    TASK_CHECK(d->fragmentCount == 1);
    TASK_CHECK(strlen(d->fragments[0].text) == sizeof(kExpectedBytes));
    TASK_CHECK(memcmp(d->fragments[0].text, kExpectedBytes, sizeof(kExpectedBytes)) == 0);
    TASK_CHECK(d->primary.begin.line == 2);
    TASK_CHECK(d->primary.begin.column == 10);
    TASK_CHECK(d->primary.end.column == 16);
    TASK_CHECK(d->primary.end.column - d->primary.begin.column == 6);
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int origin_line_remap_keeps_physical_columns()
{
    ShHandle h = makeCompiler();
    // Wrap in a function so the bad name is reported as an undeclared
    // identifier rather than as a top-level 'return' syntax error.
    const char* src =
        "#line 40 \"remapped.hlsl\"\nfloat4 main():COLOR{\n  return badname;\n}\n";
    TASK_CHECK(parse(h, src) == 0);
    const Hlsl2Glsl_Diagnostic* d = firstOf(h, "undeclared identifier");
    TASK_CHECK(d != 0);
    // Logical file/line come from #line (badname is on the directive's line+1);
    // the column is still counted in physical UTF-8 bytes on that line.
    TASK_CHECK(strEq(d->primary.begin.file, "remapped.hlsl"));
    TASK_CHECK(d->primary.begin.line == 41);
    TASK_CHECK(d->primary.begin.column == 10);
    TASK_CHECK(d->primary.end.column == 17);
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int origin_object_macro_frame()
{
    ShHandle h = makeCompiler();
    const char* src =
        "#line 5 \"mat.hlsl\"\n#define OBJ missing_top\n"
        "float4 main():COLOR {\n    return OBJ;\n}\n";
    TASK_CHECK(parse(h, src) == 0);
    const Hlsl2Glsl_Diagnostic* d = firstOf(h, "undeclared identifier");
    TASK_CHECK(d != 0);
    // Primary = outermost (only) invocation, fragment = spelling in the body.
    TASK_CHECK(d->expansionDepth == 1);
    TASK_CHECK(d->fragmentCount == 1);
    TASK_CHECK(strEq(d->fragments[0].text, "missing_top"));
    TASK_CHECK(rangeEq(d->fragments[0].range, "mat.hlsl", 5, 13, 24));
    const Hlsl2Glsl_MacroFrame& f = d->expansion[0];
    TASK_CHECK(strEq(f.macroName, "OBJ"));
    TASK_CHECK(f.functionLike == 0);
    TASK_CHECK(rangeEq(f.definition, "mat.hlsl", 5, 9, 12));
    TASK_CHECK(rangeEq(f.callSite, "mat.hlsl", 7, 12, 15));
    // Primary follows the call site, not the body spelling.
    TASK_CHECK(rangeEq(d->primary, "mat.hlsl", 7, 12, 15));
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int origin_nested_chain_and_include()
{
    IncludeFs fs;
    fs.add("h.h",
           "#define INNER deep_name\n"
           "#define FUNC(x) missing_body(x)\n"
           "#define WRAP(x) FUNC(x)\n");
    ShHandle h = makeCompiler();
    const char* src =
        "#include \"h.h\"\nfloat4 main():COLOR {\n  int v = WRAP(foo);\n}\n";
    TASK_CHECK(parse(h, src, &fs) == 0);

    // Undeclared argument 'foo' reaches one frame (WRAP); its spelling is the
    // argument token in the root file, distinct from the macro body.
    const Hlsl2Glsl_Diagnostic* argErr = firstOf(h, "undeclared identifier");
    TASK_CHECK(argErr != 0);
    TASK_CHECK(strEq(argErr->fragments[0].text, "foo"));
    TASK_CHECK(rangeEq(argErr->fragments[0].range, "", 3, 16, 19));
    TASK_CHECK(argErr->expansionDepth == 1);
    TASK_CHECK(strEq(argErr->expansion[0].macroName, "WRAP"));
    TASK_CHECK(argErr->expansion[0].functionLike == 1);
    TASK_CHECK(rangeEq(argErr->primary, "", 3, 11, 15));

    // The body name 'missing_body' travels the full outer->inner chain and the
    // include chain.
    const Hlsl2Glsl_Diagnostic* bodyErr = firstOf(h, "no matching overloaded");
    TASK_CHECK(bodyErr != 0);
    TASK_CHECK(strEq(bodyErr->fragments[0].text, "missing_body"));
    TASK_CHECK(rangeEq(bodyErr->fragments[0].range, "h.h", 2, 17, 29));
    TASK_CHECK(bodyErr->expansionDepth == 2);
    TASK_CHECK(strEq(bodyErr->expansion[0].macroName, "WRAP"));
    TASK_CHECK(strEq(bodyErr->expansion[1].macroName, "FUNC"));
    TASK_CHECK(bodyErr->expansion[0].functionLike == 1);
    TASK_CHECK(rangeEq(bodyErr->expansion[0].callSite, "", 3, 11, 15));
    TASK_CHECK(rangeEq(bodyErr->expansion[1].definition, "h.h", 2, 9, 13));
    TASK_CHECK(rangeEq(bodyErr->expansion[1].callSite, "h.h", 3, 17, 21));
    // Include chain: the body token was spelled inside h.h, included from root.
    TASK_CHECK(bodyErr->includeDepth == 1);
    TASK_CHECK(rangeEq(bodyErr->includes[0], "", 1, 1, 2));

    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int origin_paste_keeps_both_sides()
{
    ShHandle h = makeCompiler();
    const char* src =
        "#define PASTE(a,b) a##b\n"
        "float4 main():COLOR {\n  int p = PASTE(foo,bar);\n}\n";
    TASK_CHECK(parse(h, src) == 0);
    const Hlsl2Glsl_Diagnostic* d = firstOf(h, "undeclared identifier");
    TASK_CHECK(d != 0);
    // The pasted token 'foobar' keeps two ordered, distinct fragments; the
    // result string is never reverse-searched in the source.
    TASK_CHECK(d->fragmentCount == 2);
    TASK_CHECK(strEq(d->fragments[0].text, "foo"));
    TASK_CHECK(strEq(d->fragments[1].text, "bar"));
    TASK_CHECK(rangeEq(d->fragments[0].range, "", 3, 17, 20));
    TASK_CHECK(rangeEq(d->fragments[1].range, "", 3, 21, 24));
    TASK_CHECK(strEq(d->expansion[0].macroName, "PASTE"));
    TASK_CHECK(rangeEq(d->primary, "", 3, 11, 16));
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int origin_argument_used_twice_stays_distinct()
{
    ShHandle h = makeCompiler();
    const char* src =
        "#define F(x) missing(x)\n"
        "float4 main():COLOR{\n  int a = F(pp) + F(pp);\n}\n";
    TASK_CHECK(parse(h, src) == 0);
    // Two separate body errors, each bound to its own invocation site.
    const Hlsl2Glsl_Diagnostic* d0 = firstOf(h, "no matching overloaded");
    TASK_CHECK(d0 != 0);
    int count = Hlsl2Glsl_GetDiagnosticCount(h);
    const Hlsl2Glsl_Diagnostic* d1 = 0;
    for (int i = 0; i < count; ++i)
    {
        const Hlsl2Glsl_Diagnostic* cand = Hlsl2Glsl_GetDiagnostic(h, i);
        if (cand != d0 && cand->message && strstr(cand->message, "no matching overloaded"))
            d1 = cand;
    }
    TASK_CHECK(d1 != 0);
    TASK_CHECK(rangeEq(d0->expansion[0].callSite, "", 3, 11, 12));
    TASK_CHECK(rangeEq(d1->expansion[0].callSite, "", 3, 19, 20));
    // Both body tokens are spelled at the same definition column but remain
    // separate records rather than collapsing into one chain.
    TASK_CHECK(strEq(d0->fragments[0].text, "missing"));
    TASK_CHECK(strEq(d1->fragments[0].text, "missing"));
    TASK_CHECK(rangeEq(d0->fragments[0].range, "", 1, 14, 21));
    TASK_CHECK(rangeEq(d1->fragments[0].range, "", 1, 14, 21));
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int origin_argument_vs_body_distinction()
{
    ShHandle h = makeCompiler();
    // Argument token is 'argname' (call site); body token is 'bodyname'.
    const char* src =
        "#define G(x) bodyname(x)\n"
        "float4 main():COLOR{\n  return G(argname);\n}\n";
    TASK_CHECK(parse(h, src) == 0);
    const Hlsl2Glsl_Diagnostic* argErr = firstOf(h, "undeclared identifier");
    TASK_CHECK(argErr != 0);
    TASK_CHECK(strEq(argErr->fragments[0].text, "argname"));
    TASK_CHECK(rangeEq(argErr->fragments[0].range, "", 3, 12, 19));
    const Hlsl2Glsl_Diagnostic* bodyErr = firstOf(h, "no matching overloaded");
    TASK_CHECK(bodyErr != 0);
    TASK_CHECK(strEq(bodyErr->fragments[0].text, "bodyname"));
    TASK_CHECK(rangeEq(bodyErr->fragments[0].range, "", 1, 14, 22));
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int origin_backslash_continuation()
{
    ShHandle h = makeCompiler();
    const char* src =
        "#define LONG(x) missing_\\\nbody(x)\n"
        "float4 main():COLOR{ return LONG(q); }\n";
    TASK_CHECK(parse(h, src) == 0);
    const Hlsl2Glsl_Diagnostic* d = firstOf(h, "no matching overloaded");
    TASK_CHECK(d != 0);
    // The continued body name is still located on its physical definition line.
    TASK_CHECK(strEq(d->fragments[0].text, "missing_"));
    TASK_CHECK(d->fragments[0].range.begin.line == 1);
    TASK_CHECK(d->expansionDepth == 1);
    TASK_CHECK(strEq(d->expansion[0].macroName, "LONG"));
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

// ---------------------------------------------------------------------------
// Group: diagnostics
//   Original messages preserved; syntax and semantic errors both reported with
//   origins; excluded code stays silent; preprocessing errors carry origins.
// ---------------------------------------------------------------------------

static int diagnostics_message_preserved()
{
    ShHandle h = makeCompiler();
    const char* src = "float4 main():COLOR {\n  return bare_name;\n}\n";
    TASK_CHECK(parse(h, src) == 0);
    const Hlsl2Glsl_Diagnostic* d = Hlsl2Glsl_GetDiagnostic(h, 0);
    TASK_CHECK(d != 0 && d->message != 0);
    TASK_CHECK(strstr(d->message, "bare_name") != 0);
    TASK_CHECK(strstr(d->message, "undeclared identifier") != 0);
    // The same wording appears in the legacy text info log.
    const char* log = Hlsl2Glsl_GetInfoLog(h);
    TASK_CHECK(log != 0 && strstr(log, "undeclared identifier") != 0);
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int diagnostics_syntax_error_has_origin()
{
    ShHandle h = makeCompiler();
    const char* src = "float4 main():COLOR {\n  float x = ;\n}\n";
    TASK_CHECK(parse(h, src) == 0);
    const Hlsl2Glsl_Diagnostic* d = firstOf(h, "syntax error");
    TASK_CHECK(d != 0);
    TASK_CHECK(strEq(d->fragments[0].text, ";"));
    TASK_CHECK(rangeEq(d->fragments[0].range, "", 2, 13, 14));
    TASK_CHECK(d->expansionDepth == 0);
    TASK_CHECK(posHalfOpen(d->primary));
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int diagnostics_undeclared_and_syntax_both_present()
{
    ShHandle h = makeCompiler();
    const char* src =
        "float4 main():COLOR {\n  return unknown_id;\n  float x = ;\n}\n";
    TASK_CHECK(parse(h, src) == 0);
    TASK_CHECK(firstOf(h, "undeclared identifier") != 0);
    TASK_CHECK(firstOf(h, "syntax error") != 0);
    TASK_CHECK(Hlsl2Glsl_GetDiagnosticCount(h) >= 2);
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int diagnostics_excluded_code_silent()
{
    ShHandle h = makeCompiler();
    const char* src =
        "#if 0\nthis is garbage )( @\n#endif\n"
        "float4 main():COLOR{ return float4(0); }\n";
    TASK_CHECK(parse(h, src) == 1);
    TASK_CHECK(Hlsl2Glsl_GetDiagnosticCount(h) == 0);
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int diagnostics_preprocessing_error_origin()
{
    IncludeFs fs;
    fs.add("a.h", "#define INNER zzz_undef\n");
    ShHandle h = makeCompiler();
    const char* src =
        "#include \"a.h\"\n#error stop here\nfloat4 main():COLOR{ return INNER; }\n";
    TASK_CHECK(parse(h, src, &fs) == 0);
    const Hlsl2Glsl_Diagnostic* d = firstOf(h, "#error");
    TASK_CHECK(d != 0);
    TASK_CHECK(strstr(d->message, "stop here") != 0);
    // Anchored at the directive's '#' on its physical line.
    TASK_CHECK(d->primary.begin.line == 2);
    TASK_CHECK(d->primary.begin.column == 1);
    TASK_CHECK(d->primary.end.column == 2);
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int diagnostics_none_after_clean_parse()
{
    ShHandle h = makeCompiler();
    TASK_CHECK(parse(h, kGoodShader) == 1);
    TASK_CHECK(Hlsl2Glsl_GetDiagnosticCount(h) == 0);
    TASK_CHECK(Hlsl2Glsl_GetDiagnostic(h, 0) == 0);
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

// ---------------------------------------------------------------------------
// Group: lifetime
//   Reports outlive include close / macro pop / #undef, are cleared on the
//   next Parse, are isolated between handles, and the success path still
//   produces identical GLSL and uniform reflection.
// ---------------------------------------------------------------------------

static int lifetime_outlives_include_close()
{
    IncludeFs fs;
    fs.add("h.h", "#define INNER deep_name\n");
    ShHandle h = makeCompiler();
    const char* src = "#include \"h.h\"\nfloat4 main():COLOR{ return INNER; }\n";
    TASK_CHECK(parse(h, src, &fs) == 0);
    // The include was fully opened and closed before Parse returned.
    TASK_CHECK(fs.opens == 1 && fs.closes == 1);
    const Hlsl2Glsl_Diagnostic* d = firstOf(h, "undeclared identifier");
    TASK_CHECK(d != 0);
    // Every referenced string is still valid after the close callback ran.
    TASK_CHECK(strEq(d->fragments[0].text, "deep_name"));
    TASK_CHECK(strEq(d->fragments[0].range.begin.file, "h.h"));
    TASK_CHECK(strEq(d->expansion[0].macroName, "INNER"));
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int lifetime_outlives_undef()
{
    ShHandle h = makeCompiler();
    const char* src =
        "#define M badname\nfloat4 main():COLOR{ return M; }\n#undef M\n";
    TASK_CHECK(parse(h, src) == 0);
    const Hlsl2Glsl_Diagnostic* d = firstOf(h, "undeclared identifier");
    TASK_CHECK(d != 0);
    // The macro is #undef'd before the query; its frame must still be intact.
    TASK_CHECK(d->expansionDepth == 1);
    TASK_CHECK(strEq(d->expansion[0].macroName, "M"));
    TASK_CHECK(strEq(d->fragments[0].text, "badname"));
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int lifetime_cleared_on_next_parse()
{
    ShHandle h = makeCompiler();
    TASK_CHECK(parse(h, "#define M nope\nfloat4 main():COLOR{ return M; }\n") == 0);
    TASK_CHECK(Hlsl2Glsl_GetDiagnosticCount(h) == 1);
    // A following good parse clears the previous structured errors.
    TASK_CHECK(parse(h, kGoodShader) == 1);
    TASK_CHECK(Hlsl2Glsl_GetDiagnosticCount(h) == 0);
    TASK_CHECK(Hlsl2Glsl_GetDiagnostic(h, 0) == 0);
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

static int lifetime_handles_isolated()
{
    ShHandle a = makeCompiler();
    ShHandle b = makeCompiler();
    const char* bad = "#define M nope\nfloat4 main():COLOR{ return M; }\n";
    TASK_CHECK(parse(a, bad) == 0);
    TASK_CHECK(parse(b, bad) == 0);
    const Hlsl2Glsl_Diagnostic* da = Hlsl2Glsl_GetDiagnostic(a, 0);
    const Hlsl2Glsl_Diagnostic* db = Hlsl2Glsl_GetDiagnostic(b, 0);
    TASK_CHECK(da != 0 && db != 0 && da != db);
    // Re-parsing one handle must not perturb the other's stored report.
    TASK_CHECK(parse(a, kGoodShader) == 1);
    TASK_CHECK(Hlsl2Glsl_GetDiagnosticCount(a) == 0);
    TASK_CHECK(Hlsl2Glsl_GetDiagnosticCount(b) == 1);
    TASK_CHECK(strEq(Hlsl2Glsl_GetDiagnostic(b, 0)->fragments[0].text, "nope"));
    Hlsl2Glsl_DestructCompiler(a);
    Hlsl2Glsl_DestructCompiler(b);
    return 0;
}

static int lifetime_success_translation_and_reflection()
{
    ShHandle h = makeCompiler();
    TASK_CHECK(parse(h, kGoodShader) == 1);
    TASK_CHECK(Hlsl2Glsl_Translate(h, "main", ETargetGLSL_120, 0) == 1);
    const char* glsl = Hlsl2Glsl_GetShader(h);
    TASK_CHECK(glsl != 0 && strstr(glsl, "void main") != 0);
    // Uniform reflection is unchanged: one float4 uniform named 'gain'.
    TASK_CHECK(Hlsl2Glsl_GetUniformCount(h) == 1);
    const ShUniformInfo* uniforms = Hlsl2Glsl_GetUniformInfo(h);
    TASK_CHECK(uniforms != 0);
    TASK_CHECK(strEq(uniforms[0].name, "gain"));
    TASK_CHECK(uniforms[0].type == EShTypeVec4);
    Hlsl2Glsl_DestructCompiler(h);
    return 0;
}

extern "C"
{

const task_case task_cases[] =
{
    // origin
    { "origin", "plain_token", origin_plain_token },
    { "origin", "utf8_byte_columns", origin_utf8_byte_columns },
    { "origin", "line_remap_physical_columns", origin_line_remap_keeps_physical_columns },
    { "origin", "object_macro_frame", origin_object_macro_frame },
    { "origin", "nested_chain_and_include", origin_nested_chain_and_include },
    { "origin", "paste_both_sides", origin_paste_keeps_both_sides },
    { "origin", "argument_used_twice_distinct", origin_argument_used_twice_stays_distinct },
    { "origin", "argument_vs_body_distinction", origin_argument_vs_body_distinction },
    { "origin", "backslash_continuation", origin_backslash_continuation },

    // diagnostics
    { "diagnostics", "message_preserved", diagnostics_message_preserved },
    { "diagnostics", "syntax_error_origin", diagnostics_syntax_error_has_origin },
    { "diagnostics", "undeclared_and_syntax", diagnostics_undeclared_and_syntax_both_present },
    { "diagnostics", "excluded_code_silent", diagnostics_excluded_code_silent },
    { "diagnostics", "preprocessing_error_origin", diagnostics_preprocessing_error_origin },
    { "diagnostics", "none_after_clean_parse", diagnostics_none_after_clean_parse },

    // lifetime
    { "lifetime", "outlives_include_close", lifetime_outlives_include_close },
    { "lifetime", "outlives_undef", lifetime_outlives_undef },
    { "lifetime", "cleared_on_next_parse", lifetime_cleared_on_next_parse },
    { "lifetime", "handles_isolated", lifetime_handles_isolated },
    { "lifetime", "success_translation_reflection", lifetime_success_translation_and_reflection },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

} // extern "C"

#ifdef DEBUG_TARGET_MAIN
#include <cstdio>
int main()
{
    for (size_t i = 0; i < task_case_count; ++i)
    {
        std::fprintf(stderr, "RUN %s %s\n", task_cases[i].group, task_cases[i].name);
        int rc = task_cases[i].run();
        std::fprintf(stderr, "  -> rc=%d\n", rc);
    }
    return 0;
}
#endif
