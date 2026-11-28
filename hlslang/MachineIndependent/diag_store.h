// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.

// Owns the structured diagnostics produced while parsing. Everything captured
// here is deep-copied onto the normal heap so reports stay valid after the
// preprocessor (its pools, include buffers and macro tables) has been torn
// down, after macro replacement states are popped or macros are #undef'd, and
// after include close callbacks release their source buffers.

#ifndef HLSL_DIAG_STORE_H
#define HLSL_DIAG_STORE_H

#include <string>
#include <vector>
#include <deque>

#include "../../include/hlsl2glsl.h"
#include "preprocessor/sourceloc.h"

class HlslDiagnosticStore
{
public:
	HlslDiagnosticStore() {}

	// Remove every captured diagnostic. Called at the start of each Parse.
	void clear();

	// Capture one diagnostic. loc.origin is an opaque hlmojo_Origin produced by
	// the preprocessor (may be NULL, in which case only the plain file/line is
	// recorded). The message text is owned here afterwards.
	void capture(const TSourceLoc& loc, const std::string& message);

	int count() const { return (int) diagnostics_.size(); }
	const Hlsl2Glsl_Diagnostic* at(int index) const;

	// Stable string storage: std::deque never moves existing elements, so the
	// char* pointers handed out through the C structs stay valid.
	const char* intern(const std::string& value);

private:
	HlslDiagnosticStore(const HlslDiagnosticStore&);
	HlslDiagnosticStore& operator=(const HlslDiagnosticStore&);

	struct Holder
	{
		std::deque<std::string> strings;
		std::vector<Hlsl2Glsl_SourceFragment> fragments;
		std::vector<Hlsl2Glsl_MacroFrame> frames;
		std::vector<Hlsl2Glsl_SourceRange> includes;
		std::string message;
		Hlsl2Glsl_Diagnostic diagnostic;
	};

	std::vector<Holder*> holders_;
	std::vector<Hlsl2Glsl_Diagnostic> diagnostics_;
};

#endif // HLSL_DIAG_STORE_H
