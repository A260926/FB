// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.

#ifndef _HLSL2GLSL_INTERFACE_INCLUDED_
#define _HLSL2GLSL_INTERFACE_INCLUDED_

#ifdef _WIN32
   #define C_DECL __cdecl
   #define SH_IMPORT_EXPORT
#else
   #define SH_IMPORT_EXPORT
   #define __fastcall
   #define C_DECL
#endif

#include <string>

extern "C" {

/// Types of languages the HLSL2GLSL translator can consume.
typedef enum
{
	EShLangVertex,
	EShLangFragment,
	EShLangCount,
} EShLanguage;

/// Binding table.  This can be used for locating attributes, uniforms, globals, etc., as needed.
typedef struct
{
	char* name;
	int binding;
} ShBinding;

typedef struct
{
	int numBindings;
	ShBinding* bindings;  // array of bindings
} ShBindingTable;


/// GLSL shader variable types
/// NOTE: these are ordered to exactly match the internal enums
typedef enum
{
	EShTypeVoid,
	EShTypeBool,
	EShTypeBVec2,
	EShTypeBVec3,
	EShTypeBVec4,
	EShTypeInt,
	EShTypeIVec2,
	EShTypeIVec3,
	EShTypeIVec4,
	EShTypeFloat,
	EShTypeVec2,
	EShTypeVec3,
	EShTypeVec4,
	EShTypeMat2,
	EShTypeMat2x3,
	EShTypeMat2x4,
	EShTypeMat3x2,
	EShTypeMat3,
	EShTypeMat3x4,
	EShTypeMat4x2,
	EShTypeMat4x3,
	EShTypeMat4x4,
	EShTypeSampler,
	EShTypeSampler1D,
	EShTypeSampler1DShadow,
	EShTypeSampler2D,
	EShTypeSampler2DShadow,
	EShTypeSampler3D,
	EShTypeSamplerCube,
	EShTypeSamplerRect,
	EShTypeSamplerRectShadow,
	EShTypeSampler2DArray,
	EShTypeStruct
} EShType;


/// HLSL attribute semantics
/// NOTE: these are ordered to exactly match the internal tables
enum EAttribSemantic
{
	EAttrSemNone,
	EAttrSemPosition,
	EAttrSemPosition1,
	EAttrSemPosition2,
	EAttrSemPosition3,
	EAttrSemVPos,
	EAttrSemVFace,
	EAttrSemNormal,
	EAttrSemNormal1,
	EAttrSemNormal2,
	EAttrSemNormal3,
	EAttrSemColor0,
	EAttrSemColor1,
	EAttrSemColor2,
	EAttrSemColor3,
	EAttrSemTex0,
	EAttrSemTex1,
	EAttrSemTex2,
	EAttrSemTex3,
	EAttrSemTex4,
	EAttrSemTex5,
	EAttrSemTex6,
	EAttrSemTex7,
	EAttrSemTex8,
	EAttrSemTex9,
	EAttrSemTangent,
	EAttrSemTangent1,
	EAttrSemTangent2,
	EAttrSemTangent3,
	EAttrSemBinormal,
	EAttrSemBinormal1,
	EAttrSemBinormal2,
	EAttrSemBinormal3,
	EAttrSemBlendWeight,
	EAttrSemBlendWeight1,
	EAttrSemBlendWeight2,
	EAttrSemBlendWeight3,
	EAttrSemBlendIndices,
	EAttrSemBlendIndices1,
	EAttrSemBlendIndices2,
	EAttrSemBlendIndices3,
	EAttrSemPSize,
	EAttrSemPSize1,
	EAttrSemPSize2,
	EAttrSemPSize3,
	EAttrSemDepth,
	EAttrSemUnknown,
	EAttrSemVertexID,
	EAttrSemInstanceID,
	EAttrSemPrimitiveID,
	EAttrSemCoverage,
	EAttrSemCount
};


/// Uniform info struct
typedef struct
{
	char *name;
	char *semantic;
	char *registerSpec;
	EShType type;
	int arraySize;
	float *init;
} ShUniformInfo;


/// Target language version
enum ETargetVersion
{
	// NOTE: keep ordering roughly in increasing capability set
	ETargetGLSL_ES_100,
	ETargetGLSL_110,
	ETargetGLSL_120,
	ETargetGLSL_140,
	ETargetGLSL_ES_300,
	// ETargetGLSL_330,
	ETargetVersionCount
};


/// Translation options
enum TTranslateOptions
{
	ETranslateOpNone = 0,
	ETranslateOpIntermediate = (1<<0),

	/// Some drivers (e.g. OS X 10.6.x) have bugs with GLSL 1.20 array
	/// initializer syntax. If you need to support this configuration,
	/// use this flag to generate compatible syntax. You'll need
	/// to prepend HLSL2GLSL_ENABLE_ARRAY_120_WORKAROUND to the shader.
	///
	/// Example of emitted code for a simple array declaration:
	/// (HLSL Source)
	///		float2 samples[] = {
	///			float2(-1, 0.1),
	///			float2(0, 0.5),
	///			float2(1, 0.1)
	///		};
	/// (GLSL Emitted result)
	///		#if defined(HLSL2GLSL_ENABLE_ARRAY_120_WORKAROUND)
	///			vec2 samples[];
	///			samples[0] = vec2(-1.0, 0.1);
	///			samples[1] = vec2(0.0, 0.5);
	///			samples[2] = vec2(1.0, 0.1);
	///		#else
	///			const vec2 samples[] = vec2[](vec2(-1.0, 0.1), vec2(0.0, 0.5), vec2(1.0, 0.1)); 
	///		#endif
	ETranslateOpEmitGLSL120ArrayInitWorkaround = (1<<1),

	// Instead of using built-in "gl_MultiTexCoord0" for "appdata_t.texcoord : TEXCOORD0"
	//  we will output an attribute "xlat_attrib_TEXCOORD0". Targeting GLSL ES forces this
	//  as there are no built-in attributes in that variant.
	ETranslateOpAvoidBuiltinAttribNames = (1<<2),
	
	// Always use "gl_MultiTexCoord0" for "TEXCOORD0" and so on,
	// even in GLSL ES. It is expected that client code will add #defines to handle them
	// later on.
	ETranslateOpForceBuiltinAttribNames = (1<<3),

	// When not using built-in attribute names (due to ETranslateOpAvoidBuiltinAttribNames or GLSL ES),
	//  instead of outputting e.g. "xlat_attrib_TEXCOORD0" for "appdata_t.texcoord : TEXCOORD0"
	//  we will output "appdata_t_texcoord"
	ETranslateOpPropogateOriginalAttribNames = (1<<4),
};



/// Generic opaque handle.  This type is used for handles to the parser/translator.
/// If handle creation fails, 0 will be returned.
class HlslCrossCompiler;
typedef HlslCrossCompiler* ShHandle;
	

/// Initialize the HLSL2GLSL translator.  This function must be called once prior to calling any other
/// HLSL2GLSL translator functions
/// \return
///   1 on success, 0 on failure
SH_IMPORT_EXPORT int C_DECL Hlsl2Glsl_Initialize();

/// Shutdown the HLSL2GLSL translator.  This function should be called to de-initialize the HLSL2GLSL
/// translator and should only be called once on shutdown.
SH_IMPORT_EXPORT void C_DECL Hlsl2Glsl_Shutdown();

/// Construct a compiler for the given language (one per shader)
SH_IMPORT_EXPORT ShHandle C_DECL Hlsl2Glsl_ConstructCompiler( const EShLanguage language );  


SH_IMPORT_EXPORT void C_DECL Hlsl2Glsl_DestructCompiler( ShHandle handle );


/// File read callback for #include processing.
typedef bool (C_DECL *Hlsl2Glsl_IncludeOpenFunc)(bool isSystem, const char* fname, const char* parentfname, const char* parent, std::string& output, void* data);
typedef void (C_DECL *Hlsl2Glsl_IncludeCloseFunc)(const char* file, void* data);
struct Hlsl2Glsl_ParseCallbacks
{
	Hlsl2Glsl_IncludeOpenFunc includeOpenCallback;
	Hlsl2Glsl_IncludeCloseFunc includeCloseCallback;
	void* data;
};

/// Parse HLSL shader to prepare it for final translation.
/// \param callbacks
///		File read callback for #include processing. If NULL is passed, then #include directives will result in error.
/// \param options
///		Flags of TTranslateOptions
SH_IMPORT_EXPORT int C_DECL Hlsl2Glsl_Parse(
	const ShHandle handle,
	const char* shaderString,
	ETargetVersion targetVersion,
	Hlsl2Glsl_ParseCallbacks* callbacks,
	unsigned options);



/// After parsing a HLSL shader, do the final translation to GLSL.
SH_IMPORT_EXPORT int C_DECL Hlsl2Glsl_Translate(
	const ShHandle handle,
	const char* entry,
	ETargetVersion targetVersion,
	unsigned options);


/// After translating HLSL shader(s), retrieve the translated GLSL source.
SH_IMPORT_EXPORT const char* C_DECL Hlsl2Glsl_GetShader( const ShHandle handle );


SH_IMPORT_EXPORT const char* C_DECL Hlsl2Glsl_GetInfoLog( const ShHandle handle );


/// After translating, retrieve the number of uniforms
SH_IMPORT_EXPORT int C_DECL Hlsl2Glsl_GetUniformCount( const ShHandle handle );


/// After translating, retrieve the uniform info table
SH_IMPORT_EXPORT const ShUniformInfo* C_DECL Hlsl2Glsl_GetUniformInfo( const ShHandle handle );


/// Instead of mapping HLSL attributes to GLSL fixed-function attributes, this function can be used to 
/// override the  attribute mapping.  This tells the code generator to use user-defined attributes for 
/// the semantics that are specified.
///
/// \param handle
///      Handle to the compiler.  This should be called BEFORE calling Hlsl2Glsl_Translate
/// \param pSemanticEnums 
///      Array of semantic enums to set
/// \param pSemanticNames 
///      Array of user attribute names to use
/// \param nNumSemantics 
///      Number of semantics to set in the arrays
/// \return
///      1 on success, 0 on failure
SH_IMPORT_EXPORT int C_DECL Hlsl2Glsl_SetUserAttributeNames ( ShHandle handle, 
                                                              const EAttribSemantic *pSemanticEnums, 
                                                              const char *pSemanticNames[], 
                                                              int nNumSemantics );



SH_IMPORT_EXPORT bool C_DECL Hlsl2Glsl_VersionUsesPrecision (ETargetVersion version);


// -----------------------------------------------------------------------------
// Optional precision planning for GLSL ES 100 mediump/highp declarations.
//
// The model is documented in task_support/precision_contract.md: highp stores
// ideal exact values, while every write to an unpromoted half declaration adds
// a finite quantization error. The report produced here is an auditable,
// step-by-step error certificate for that fixed model. It is deliberately not
// derived from random executions or local derivatives.
// -----------------------------------------------------------------------------

/// Closed per-component interval for one entry input or uniform.
/// All low/high values must be finite and low <= high.
typedef struct
{
	const char* name;    // declared HLSL variable name
	int components;      // 1..4, must match the declared vector width
	double low[4];
	double high[4];
} Hlsl2Glsl_PrecisionRange;

/// Precision planning request. Must be supplied before Hlsl2Glsl_Parse.
/// entryInputs must describe every entry function parameter and uniforms must
/// describe every uniform reachable from the entry function.
typedef struct
{
	const char* entryName;
	const Hlsl2Glsl_PrecisionRange* entryInputs;
	int entryInputCount;
	const Hlsl2Glsl_PrecisionRange* uniforms;
	int uniformCount;
	double outputBudget[4];  // non-negative absolute error budget per colour component
} Hlsl2Glsl_PrecisionConfig;

/// Outcome of planning or of an audit of an explicit promotion set.
typedef enum
{
	Hlsl2Glsl_PrecisionStatusOk = 0,
	Hlsl2Glsl_PrecisionStatusInvalidConfig,
	Hlsl2Glsl_PrecisionStatusUnsupported,
	Hlsl2Glsl_PrecisionStatusMissingRange,
	Hlsl2Glsl_PrecisionStatusUnstableBranch,
	Hlsl2Glsl_PrecisionStatusHalfRangeOverflow,
	Hlsl2Glsl_PrecisionStatusOutputOverBudget,
	Hlsl2Glsl_PrecisionStatusNoFeasiblePlan,
	Hlsl2Glsl_PrecisionStatusAuditRejected,
} Hlsl2Glsl_PrecisionStatus;

/// Opaque, independently owned precision report. Clone it to keep a copy that
/// stays valid after another Parse/Translate or after another handle is used.
typedef struct Hlsl2Glsl_PrecisionReport Hlsl2Glsl_PrecisionReport;

/// Install a deep copy of the precision configuration. Returns 0 and leaves the
/// previous configuration untouched if the request is malformed (missing name,
/// non-finite or reversed range, bad component count, negative budget, ...).
SH_IMPORT_EXPORT int C_DECL Hlsl2Glsl_SetPrecisionConfig(ShHandle handle, const Hlsl2Glsl_PrecisionConfig* config);

/// Remove the precision configuration and any retained report/model.
SH_IMPORT_EXPORT void C_DECL Hlsl2Glsl_ClearPrecisionConfig(ShHandle handle);

/// Auto-planning report from the most recent Hlsl2Glsl_Parse, or NULL when
/// precision planning was not configured. The handle keeps ownership.
SH_IMPORT_EXPORT const Hlsl2Glsl_PrecisionReport* C_DECL Hlsl2Glsl_GetPrecisionReport(ShHandle handle);

/// Audit an explicit set of promotion IDs against the same model and the ranges
/// from the most recent Parse. The returned report is owned by the caller and
/// must be released with Hlsl2Glsl_DestroyPrecisionReport. On rejection it
/// reports the first unstable branch, half range overflow or over-budget output
/// together with its source line. Unknown or duplicate IDs are rejected.
SH_IMPORT_EXPORT Hlsl2Glsl_PrecisionReport* C_DECL Hlsl2Glsl_AuditPrecisionPromotions(
	ShHandle handle, const char* const* promotionIds, int promotionCount);

SH_IMPORT_EXPORT Hlsl2Glsl_PrecisionReport* C_DECL Hlsl2Glsl_ClonePrecisionReport(const Hlsl2Glsl_PrecisionReport* report);
SH_IMPORT_EXPORT void C_DECL Hlsl2Glsl_DestroyPrecisionReport(Hlsl2Glsl_PrecisionReport* report);

SH_IMPORT_EXPORT Hlsl2Glsl_PrecisionStatus C_DECL Hlsl2Glsl_PrecisionReportStatus(const Hlsl2Glsl_PrecisionReport* report);
/// Underlying first failure reason; equals the status for direct failures and
/// narrows NoFeasiblePlan / AuditRejected to the concrete model violation.
SH_IMPORT_EXPORT Hlsl2Glsl_PrecisionStatus C_DECL Hlsl2Glsl_PrecisionReportReason(const Hlsl2Glsl_PrecisionReport* report);
SH_IMPORT_EXPORT int C_DECL Hlsl2Glsl_PrecisionReportFailureLine(const Hlsl2Glsl_PrecisionReport* report);
SH_IMPORT_EXPORT const char* C_DECL Hlsl2Glsl_PrecisionReportMessage(const Hlsl2Glsl_PrecisionReport* report);
SH_IMPORT_EXPORT int C_DECL Hlsl2Glsl_PrecisionReportIsAudit(const Hlsl2Glsl_PrecisionReport* report);
SH_IMPORT_EXPORT int C_DECL Hlsl2Glsl_PrecisionReportTotalCost(const Hlsl2Glsl_PrecisionReport* report);

SH_IMPORT_EXPORT int C_DECL Hlsl2Glsl_PrecisionReportCandidateCount(const Hlsl2Glsl_PrecisionReport* report);
/// Returns 1 on success. id stays owned by the report.
SH_IMPORT_EXPORT int C_DECL Hlsl2Glsl_PrecisionReportCandidate(const Hlsl2Glsl_PrecisionReport* report, int index,
	const char** id, int* sourceLine, int* components, int* promoted);

/// Per output component: ideal closed interval plus absolute error bound.
SH_IMPORT_EXPORT int C_DECL Hlsl2Glsl_PrecisionReportOutput(const Hlsl2Glsl_PrecisionReport* report, int component,
	double* low, double* high, double* error);

} // extern "C"

#endif // _HLSL2GLSL_INTERFACE_INCLUDED_
