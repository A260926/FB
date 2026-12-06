/*------------------------------------------------------------*/
/* filename - teditor3.cpp                                    */
/*                                                            */
/* function(s)                                                */
/*            TEditor shared document support                 */
/*                                                            */
/* A TEditorDocument holds the logical text and the one-step  */
/* undo record shared by several TEditor views through        */
/* shareDocument(). Every view keeps its own gap buffer as a  */
/* working copy: the gap position, cursor, selection, scroll  */
/* offset and insert mode remain per-view, while the document */
/* is the single source of truth for the text itself.         */
/*------------------------------------------------------------*/
/*
 *      Turbo Vision - Version 2.0
 *
 *      Copyright (c) 1994 by Borland International
 *      All Rights Reserved.
 *
 */

#define Uses_TKeys
#define Uses_TEditor
#define Uses_TEvent
#include <tvision/tv.h>

#if !defined( __STRING_H )
#include <string.h>
#endif  // __STRING_H

#include "teditor_doc.h"

extern "C" {
int countLines( const char *buf, uint count );
}

void TEditor::shareDocument( TEditor &other )
{
    // Attaching to itself, or to the document it already uses, changes
    // nothing.
    if( this == &other )
        return;
    if( doc != 0 && other.doc != 0 && doc == other.doc )
        return;

    TEditorDocument *d = other.doc;
    TEditor *head = other.docLink;
    if( d == 0 )
        {
        // Promote the other view's private buffer to a shared document.
        d = new TEditorDocument;
        d->reserve( other.bufLen + 1 );
        d->len = other.bufLen;
        for( uint i = 0; i < other.bufLen; ++i )
            d->text[i] = other.bufChar( i );
        d->delCount = other.delCount;
        d->insCount = other.insCount;
        d->undoStart = other.delCount || other.insCount
                       ? other.curPtr - other.insCount : 0;
        d->undoOwner = ( other.delCount || other.insCount ) ? &other : 0;
        other.doc = d;
        other.docLink = &other;
        other.docContinues = Boolean( d->undoOwner != 0 );
        head = &other;
        }

    // Leave the document this view currently belongs to, releasing the
    // shared text when it was the last holder.
    detachDocument();

    doc = d;
    // Insert this view into the circular ring right before the head.
    TEditor *tail = head;
    while( tail->docLink != head )
        tail = tail->docLink;
    tail->docLink = this;
    docLink = head;

    // The joining view starts at the document beginning, with an empty
    // selection and zero scroll offset. The other view's state is untouched.
    selStart = 0;
    selEnd = 0;
    curPtr = 0;
    delta.x = 0;
    delta.y = 0;
    curPos.x = 0;
    curPos.y = 0;
    drawLine = 0;
    drawPtr = 0;
    selecting = False;
    docContinues = False;
    syncFromDocument();
    // A freshly attached view does not inherit the typing record; its cursor
    // is at the start, not at the recorded edit's anchor.
    delCount = 0;
    insCount = 0;
}

void TEditor::detachDocument()
{
    if( doc == 0 )
        return;

    // Never leave a dangling owner reference behind: if this view held the
    // undo record, the surviving views simply start a fresh one.
    if( doc->undoOwner == this )
        doc->undoOwner = 0;

    TEditor *prev = docLink;
    while( prev->docLink != this )
        prev = prev->docLink;
    if( prev == this )
        {
        // Last view attached to the document: release the shared text.
        delete doc;
        }
    else
        {
        prev->docLink = docLink;
        }
    doc = 0;
    docLink = 0;
    docContinues = False;
}

void TEditor::growWorkingBuffer( uint need )
{
    if( need <= bufSize )
        return;
    // TFileEditor overrides setBufSize() with a real reallocating allocator.
    if( setBufSize( need ) == True )
        return;
    // Ordinary TEditor/TMemo buffers are owned with new[]; the base
    // setBufSize() never reallocates, so grow the working copy here while
    // preserving the whole gap-buffer layout.
    char *old = buffer;
    buffer = new char[need];
    memcpy( buffer, old, bufSize );
    delete[] old;
    bufSize = need;
}

void TEditor::syncFromDocument()
{
    if( doc == 0 )
        return;

    // Keep room for the text and the bytes retained for undo.
    growWorkingBuffer( doc->len + doc->delCount + 1 );

    // Remember this view's own position; the refresh must not move it.
    uint keepSelStart = selStart;
    uint keepSelEnd = selEnd;
    uint keepCursor = curPtr;
    if( keepSelStart > doc->len ) keepSelStart = doc->len;
    if( keepSelEnd > doc->len ) keepSelEnd = doc->len;
    if( keepCursor > doc->len ) keepCursor = doc->len;

    // Rebuild a gap buffer with the gap at the very end: the text occupies
    // buffer[0..len) and the free space buffer[len..bufSize). The view's
    // cursor is then moved back into place with the ordinary selection code,
    // which slides the gap using the same memmove mechanics.
    gapLen = bufSize - doc->len;
    bufLen = doc->len;
    if( doc->len > 0 )
        memcpy( buffer, doc->text, doc->len );
    curPtr = doc->len;

    if( keepSelStart != keepSelEnd )
        setSelect( keepSelStart, keepSelEnd,
                   Boolean( keepCursor <= keepSelStart ) );
    if( keepCursor != curPtr )
        setCurPtr( keepCursor, 0 );

    // setSelect() clears the undo counters; restore the document record.
    delCount = doc->delCount;
    insCount = doc->insCount;

    limit.y = countLines( doc->text, doc->len ) + 1;
    delta.x = max( 0, min( delta.x, limit.x - size.x ) );
    delta.y = max( 0, min( delta.y, limit.y - size.y ) );
    drawLine = curPos.y;
    drawPtr = lineStart( curPtr );
}

uint TEditor::migrateEndpoint( uint p, uint a, uint b, uint n )
{
    if( a == b )
        {
        // Pure insertion: endpoints before the point stay put, the endpoint
        // exactly at the insertion point follows the new text and strictly
        // later endpoints shift by the inserted length.
        if( p < a )
            return p;
        if( p == a )
            return a + n;
        return p + n;
        }
    if( p < a )
        return p;
    if( p > b )
        return p + n - ( b - a );
    return a + n; // a <= p <= b: covered endpoints collapse to the new end.
}

void TEditor::documentChanged( uint a, uint b, uint n )
{
    if( doc == 0 )
        return;

    // Endpoints migrate independently so the direction of a selection is
    // preserved (it may collapse when the whole selection was overwritten).
    selStart = migrateEndpoint( selStart, a, b, n );
    selEnd = migrateEndpoint( selEnd, a, b, n );
    curPtr = migrateEndpoint( curPtr, a, b, n );
    selecting = False;
    // Another pane's edit cannot extend this pane's typing run.
    docContinues = False;

    // Rebuild this view's working copy without moving its cursor or
    // changing its scroll offset.
    syncing = True;
    syncFromDocument();
    syncing = False;

    limit.y = countLines( doc->text, doc->len ) + 1;
    // The other panes do not follow the editing position; the scroll values
    // are only clamped when they pass beyond the new boundaries.
    delta.x = max( 0, min( delta.x, limit.x - size.x ) );
    delta.y = max( 0, min( delta.y, limit.y - size.y ) );
    drawPtr = lineStart( curPtr );
    drawLine = curPos.y = countLines( doc->text, drawPtr );
    curPos.x = charPos( drawPtr, curPtr );
    update( ufView );
}

void TEditor::publishEdit( uint a, uint b, uint n, Boolean allowUndo )
{
    if( doc == 0 )
        return;

    // Snapshot the resulting text and the one-step undo record. The retained
    // bytes live in the document, because moving another view's gap would
    // otherwise overwrite them and clear the record.
    doc->reserve( bufLen + 1 );
    for( uint i = 0; i < bufLen; ++i )
        doc->text[i] = bufChar( i );
    doc->len = bufLen;
    doc->delCount = delCount;
    doc->insCount = insCount;
    doc->undoStart = insCount <= curPtr ? curPtr - insCount : 0;
    doc->undoOwner = this;
    if( delCount > 0 )
        doc->setUndo( buffer + curPtr + gapLen - delCount, delCount );
    else
        doc->setUndo( 0, 0 );

    // Only the editing view can continue this record, and only when the edit
    // was itself undoable (its cursor now sits at the end of the anchor).
    // Every other pane starts a fresh record if it edits next.
    docContinues = allowUndo;
    for( TEditor *v = docLink; v != this; v = v->docLink )
        {
        v->docContinues = False;
        v->documentChanged( a, b, n );
        }
}

Boolean TEditor::insertBuffer( const char *p,
                               uint offset,
                               uint length,
                               Boolean allowUndo,
                               Boolean selectText )
{
    if( doc == 0 )
        return insertBufferCore( p, offset, length, allowUndo, selectText );

    // A pointer into our own gap buffer (e.g. the indent bytes passed by
    // newLine()) must survive the working-copy rebuild below, which may
    // reallocate. Remember it as a buffer-relative offset first.
    Boolean bufferText = Boolean( p >= buffer && p < buffer + bufSize );
    ptrdiff_t pOffset = bufferText ? p - buffer : 0;

    // Refresh the working copy so the stock command edits current text.
    syncFromDocument();
    if( bufferText )
        p = buffer + pOffset;

    // The stock editor clears its record on any cursor movement and only a
    // continuous typing run extends it. For a shared document the record is
    // owned by the view that made the last edit, so a different view (or the
    // same view after moving the cursor) starts a fresh record.
    if( ( doc->delCount != 0 || doc->insCount != 0 ) &&
        ( doc->undoOwner != this || docContinues == False ) )
        {
        doc->clearUndo();
        delCount = 0;
        insCount = 0;
        }

    uint oldLen = bufLen;
    uint a = min( selStart, selEnd );
    uint b = max( selStart, selEnd );

    // Pre-grow exactly as much as the stock insertBufferCore() would need,
    // since the base setBufSize() never reallocates a plain editor buffer.
    uint selLen = selEnd - selStart;
    uint delLen = 0;
    if( allowUndo == True )
        {
        if( curPtr == selStart )
            delLen = selLen;
        else if( selLen > insCount )
            delLen = selLen - insCount;
        }
    uint insLen = lengthWithConvertedLineEndings( p, length );
    ulong newSize = ulong( bufLen + delCount - selLen + delLen ) + insLen;
    if( newSize > bufSize )
        {
        growWorkingBuffer( (uint) newSize );
        if( bufferText )
            p = buffer + pOffset;
        }

    Boolean ok = insertBufferCore( p, offset, length, allowUndo, selectText );
    if( ok == True )
        {
        uint n = bufLen - ( oldLen - ( b - a ) );
        publishEdit( a, b, n, allowUndo );
        }
    return ok;
}

void TEditor::undo()
{
    if( doc == 0 )
        {
        // Private buffer: keep the original one-step behaviour.
        if( delCount != 0 || insCount != 0 )
            {
            selStart = curPtr - insCount;
            selEnd = curPtr;
            uint length = delCount;
            delCount = 0;
            insCount = 0;
            insertBufferCore( buffer, curPtr + gapLen - length, length, False,
                              True );
            }
        return;
        }

    syncFromDocument();
    if( doc->delCount == 0 && doc->insCount == 0 )
        return;

    // Anchor the inverse replacement at the recorded edit, so any pane can
    // undo even though its own cursor is somewhere else.
    uint a = doc->undoStart;
    uint ins = doc->insCount;
    uint length = doc->delCount;
    uint b = a + ins;

    // Move this view's cursor to the end of the inserted region and select
    // it, mirroring the stock selStart = curPtr - insCount / selEnd = curPtr.
    setSelect( a, b, False );

    // The stock undo reads the retained bytes from the end of the gap; place
    // the document's copy there before reusing the exact same mechanics.
    if( length > 0 )
        {
        if( gapLen < length )
            growWorkingBuffer( bufSize + ( length - gapLen ) + 1 );
        memcpy( buffer + curPtr + gapLen - length, doc->undo, length );
        }
    selStart = curPtr - ins;
    selEnd = curPtr;
    delCount = 0;
    insCount = 0;
    insertBufferCore( buffer, curPtr + gapLen - length, length, False, True );

    // The record is consumed; the reverse edit is shared with every pane.
    publishReset( a, b, length );
}

void TEditor::publishReset( uint a, uint b, uint n )
{
    if( doc == 0 )
        return;

    doc->reserve( bufLen + 1 );
    for( uint i = 0; i < bufLen; ++i )
        doc->text[i] = bufChar( i );
    doc->len = bufLen;
    doc->clearUndo();
    doc->setUndo( 0, 0 );
    docContinues = False;

    for( TEditor *v = docLink; v != this; v = v->docLink )
        {
        v->docContinues = False;
        v->documentChanged( a, b, n );
        }
}
