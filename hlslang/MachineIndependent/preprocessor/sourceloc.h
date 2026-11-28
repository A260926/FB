#ifndef __SOURCELOC_H
#define __SOURCELOC_H

typedef struct
{
    const char* file;
    int line;

    // One-based UTF-8 byte columns on the physical line that backs the
    // logical (file,line) position. Zero means the information is unavailable.
    // The end column is half-open: end == begin marks an empty range.
    int colBegin;
    int colEnd;

    // Opaque pointer to the preprocessor-side origin record that describes how
    // this location was produced (macro expansion chain, spelling fragments
    // and include chain). NULL for plain, unexpanded tokens. Interpreted only
    // through the hlmojo_origin_* accessors; never dereferred elsewhere.
    const void* origin;
} TSourceLoc;


#ifdef __cplusplus
extern "C" {
#endif

extern const TSourceLoc gNullSourceLoc;

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include <sstream>

void SetLineNumber(TSourceLoc line, TSourceLoc& outLine);


template<typename StreamType>
StreamType& operator<<(StreamType& s, const TSourceLoc& l)
{
	// report location as (line) or file(line)
	if(l.file)
	{
	    s << l.file;
	}

	s << '(';
    if(l.line > 0)
    {
        s << l.line;
    }
    else
    {
        s << '?';
    }
    s << ')';

    return(s);
}

inline void OutputLineDirective(std::stringstream& s, const TSourceLoc& l)
{
	s << "#line " << l.line;

	// GLSL spec (1.10 & 1.20) doesn't allow printing file name here; only an integer "string number".
	//if(l.file)
	//{
	//	s << " // ";
	//	s << l.file;
	//}

	s << '\n';
}
#endif

#endif /* __SOURCELOC_H */
