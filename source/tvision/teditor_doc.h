/*------------------------------------------------------------*/
/* filename - teditor_doc.h                                   */
/*                                                            */
/* Internal definition of the document shared between TEditor */
/* views through TEditor::shareDocument(). Only the editor    */
/* implementation sources include this header.               */
/*------------------------------------------------------------*/
/*
 *      Turbo Vision - Version 2.0
 *
 *      Copyright (c) 1994 by Borland International
 *      All Rights Reserved.
 *
 */

#if !defined( __TEDITOR_DOC_H )
#define __TEDITOR_DOC_H

class TEditor;

#if !defined( __STRING_H )
#include <string.h>
#endif  // __STRING_H

// Text, capacity and the single undo record shared between attached views.
// Views are linked to each other through TEditor::docLink, so the document
// keeps no view list and can never hold a dangling reference: when the last
// view detaches, the document is simply deleted.
struct TEditorDocument
{
    char *text;       // Contiguous logical text, length 'len'.
    uint len;
    uint cap;
    uint delCount;    // One-step undo record.
    uint insCount;
    uint undoStart;   // Document position where the recorded edit began.
    TEditor *undoOwner; // View whose last edit the record belongs to.
    char *undo;       // Bytes removed by the last editable command.
    uint undoCap;

    TEditorDocument() noexcept :
        text( 0 ), len( 0 ), cap( 0 ),
        delCount( 0 ), insCount( 0 ), undoStart( 0 ), undoOwner( 0 ),
        undo( 0 ), undoCap( 0 )
    {
    }

    ~TEditorDocument()
    {
        delete[] text;
        delete[] undo;
    }

    void reserve( uint need )
    {
        if( need > cap )
            {
            uint newCap = cap ? cap : 32;
            while( newCap < need )
                newCap *= 2;
            char *newText = new char[newCap];
            if( len > 0 )
                memcpy( newText, text, len );
            delete[] text;
            text = newText;
            cap = newCap;
            }
    }

    void setUndo( const char *p, uint n )
    {
        if( n > undoCap )
            {
            delete[] undo;
            undo = new char[n ? n : 1];
            undoCap = n;
            }
        if( n > 0 )
            memcpy( undo, p, n );
        }

    void clearUndo()
    {
        delCount = 0;
        insCount = 0;
        undoStart = 0;
        undoOwner = 0;
    }
};

#endif  // __TEDITOR_DOC_H
