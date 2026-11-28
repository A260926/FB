// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.

#define __MOJOSHADER_INTERNAL__ 1
#include "preprocessor/mojoshader_internal.h"
#include "preprocessor/pp_origin.h"
#include "diag_store.h"

#include <new>

void HlslDiagnosticStore::clear()
{
	for (size_t i = 0; i < holders_.size(); ++i)
		delete holders_[i];
	holders_.clear();
	diagnostics_.clear();
}

const char* HlslDiagnosticStore::intern(const std::string& value)
{
	// Only ever called through a Holder that is being built; the current
	// holder is the last one pushed.
	Holder* holder = holders_.back();
	holder->strings.push_back(value);
	return holder->strings.back().c_str();
}

static Hlsl2Glsl_SourcePos make_pos(HlslDiagnosticStore& store, const char* file,
                                    int line, int column)
{
	Hlsl2Glsl_SourcePos pos;
	// Deep-copy the file name: the preprocessor's string cache does not outlive
	// the parse, but these reports must.
	pos.file = store.intern(file ? file : "");
	pos.line = line;
	pos.column = column;
	return pos;
}

static Hlsl2Glsl_SourceRange make_range(HlslDiagnosticStore& store, const hlmojo_Fragment& frag)
{
	Hlsl2Glsl_SourceRange range;
	range.begin = make_pos(store, frag.file, frag.line, frag.colBegin);
	range.end = make_pos(store, frag.file, frag.line, frag.colEnd);
	return range;
}

void HlslDiagnosticStore::capture(const TSourceLoc& loc, const std::string& message)
{
	const hlmojo_Origin* origin = static_cast<const hlmojo_Origin*>(loc.origin);

	Holder* holder = new (std::nothrow) Holder();
	if (!holder)
		return; // allocation failure: keep the text info log, skip structured data
	holders_.push_back(holder);
	holder->message = message;

	Hlsl2Glsl_Diagnostic& diag = holder->diagnostic;
	memset(&diag, 0, sizeof(diag));
	diag.message = holder->message.c_str();

	// --- spelling fragments -------------------------------------------------
	if (origin && hlmojo_origin_frag_count(origin) > 0)
	{
		const int fragCount = hlmojo_origin_frag_count(origin);
		holder->fragments.resize(fragCount);
		for (int i = 0; i < fragCount; ++i)
		{
			const hlmojo_Fragment* src = hlmojo_origin_frag(origin, i);
			holder->fragments[i].range = make_range(*this, *src);
			holder->fragments[i].text =
				intern(src->text ? std::string(src->text, src->textLen) : std::string());
		}
	}
	else
	{
		// No preprocessor origin (e.g. internal error): retain the plain
		// file/line location as a single fragment.
		Hlsl2Glsl_SourceFragment fragment;
		fragment.text = intern("");
		fragment.range.begin = make_pos(*this, loc.file, loc.line,
		                                loc.colBegin ? loc.colBegin : 1);
		fragment.range.end = make_pos(*this, loc.file, loc.line,
		                              loc.colEnd ? loc.colEnd
		                                        : (loc.colBegin ? loc.colBegin : 1));
		holder->fragments.push_back(fragment);
	}

	// --- macro expansion chain, outermost first ----------------------------
	const int expansionDepth = origin ? hlmojo_origin_expansion_depth(origin) : 0;
	holder->frames.resize(expansionDepth);
	for (int i = 0; i < expansionDepth; ++i)
	{
		const hlmojo_Expansion* frame = hlmojo_origin_expansion_at(origin, i);
		Hlsl2Glsl_MacroFrame& dst = holder->frames[i];
		dst.macroName = intern(frame->name ? frame->name : "");
		dst.definition = make_range(*this, frame->defName);
		dst.callSite = make_range(*this, frame->callName);
		dst.functionLike = frame->functionLike;
	}

	// --- include chain, outermost first ------------------------------------
	const hlmojo_IncludeLink* link = NULL;
	if (origin && hlmojo_origin_frag_count(origin) > 0)
		link = hlmojo_origin_frag(origin, 0)->link;
	const int includeDepth = hlmojo_link_depth(link);
	holder->includes.resize(includeDepth);
	for (int i = 0; i < includeDepth; ++i)
	{
		const hlmojo_IncludeLink* level = hlmojo_link_at(link, i);
		holder->includes[i] = make_range(*this, level->includeSite);
	}

	// --- primary position ---------------------------------------------------
	// A macro-induced error points at the outermost invocation; a plain error
	// points at the original token.
	if (expansionDepth > 0)
		diag.primary = holder->frames[0].callSite;
	else
		diag.primary = holder->fragments[0].range;

	diag.fragmentCount = (int) holder->fragments.size();
	diag.fragments = &holder->fragments[0];
	diag.expansionDepth = expansionDepth;
	diag.expansion = expansionDepth ? &holder->frames[0] : NULL;
	diag.includeDepth = includeDepth;
	diag.includes = includeDepth ? &holder->includes[0] : NULL;

	// All holder vectors are now fully built; snapshot the public array view.
	diagnostics_.push_back(diag);
}

const Hlsl2Glsl_Diagnostic* HlslDiagnosticStore::at(int index) const
{
	if (index < 0 || index >= (int) diagnostics_.size())
		return NULL;
	return &diagnostics_[index];
}
