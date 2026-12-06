/*------------------------------------------------------------*/
/* filename - shared_document.cpp                             */
/*                                                            */
/* Regression tests for TEditor::shareDocument(). The tests   */
/* drive the real TEditor/TMemo production code through its   */
/* public editing and event entry points; the headless support */
/* only replaces the terminal device.                         */
/*------------------------------------------------------------*/

#define Uses_TRect
#define Uses_TEditor
#define Uses_TMemo
#define Uses_TEvent
#define Uses_TDrawBuffer
#include <tvision/tv.h>

#include "task_support/check.h"

#include <cstring>
#include <cstdlib>
#include <string>

static std::string readText( TEditor &e )
{
    std::string s( e.bufLen, '\0' );
    uint got = e.getText( 0, TSpan<char>( &s[0], s.size() ) );
    if( got != e.bufLen )
        std::abort();
    return s;
}

// Mirrors the way the production file/memo loaders seed a private buffer:
// the bytes are placed at the end of the allocation, then setBufLen() builds
// the gap buffer.
static void loadText( TEditor &e, const std::string &s )
{
    if( s.size() > e.bufSize )
        std::abort();
    std::memcpy( e.buffer + e.bufSize - s.size(), s.data(), s.size() );
    e.setBufLen( (uint) s.size() );
}

TEditor *makeEditor( int w, int h, uint bufSize )
{
    return new TEditor( TRect( 0, 0, w, h ), 0, 0, 0, bufSize );
}

void keyChar( TEditor &e, char ch )
{
    TEvent ev;
    std::memset( &ev, 0, sizeof( ev ) );
    ev.what = evKeyDown;
    ev.keyDown.charScan.charCode = ch;
    ev.keyDown.textLength = 0;
    e.handleEvent( ev );
}

void command( TEditor &e, ushort c )
{
    TEvent ev;
    std::memset( &ev, 0, sizeof( ev ) );
    ev.what = evCommand;
    ev.message.command = c;
    e.handleEvent( ev );
}

// ---------------------------------------------------------------------------
// normal group: sharing semantics, byte-identical reads and per-view state
// ---------------------------------------------------------------------------

int normal_share_reads_bytes()
{
    TEditor *a = makeEditor( 20, 6, 128 );
    TEditor *b = makeEditor( 10, 3, 128 );
    const std::string body = std::string( "a\r\nb\r\n", 6 ) +
                             std::string( "\xc3\xa9", 2 ); // CRLF + UTF-8
    loadText( *a, body );

    b->shareDocument( *a );

    // Both panes read the exact same bytes, through independent getText()
    // calls on their own working buffers.
    std::string ra = readText( *a );
    std::string rb = readText( *b );
    TASK_CHECK( ra == body );
    TASK_CHECK( rb == body );
    TASK_CHECK( ra == rb );
    TASK_CHECK( a->bufLen == b->bufLen && a->bufLen == body.size() );
    TASK_CHECK( a->buffer != b->buffer ); // working copies stay distinct

    // The joining view starts at the beginning with an empty selection and
    // zero scroll offset; the originator's state is untouched.
    TASK_CHECK( b->curPtr == 0 && b->selStart == 0 && b->selEnd == 0 );
    TASK_CHECK( b->delta.x == 0 && b->delta.y == 0 );
    TASK_CHECK( a->curPtr == 0 && a->delta.x == 0 && a->delta.y == 0 );

    TObject::destroy( a );
    TObject::destroy( b );
    return 0;
}

int normal_noop_attach()
{
    TEditor *a = makeEditor( 20, 6, 64 );
    TEditor *b = makeEditor( 10, 3, 64 );
    loadText( *a, "abcdef" );
    b->shareDocument( *a );

    // Attaching to itself does nothing.
    b->shareDocument( *b );
    TASK_CHECK( b->doc == a->doc && b->docLink != 0 );

    // Attaching to the document it already uses keeps its state intact.
    b->setSelect( 3, 3, False );
    uint savedCursor = b->curPtr;
    b->shareDocument( *a );
    TASK_CHECK( b->curPtr == savedCursor );
    TASK_CHECK( b->selStart == 3 && b->selEnd == 3 );
    TASK_CHECK( readText( *b ) == "abcdef" );

    TObject::destroy( a );
    TObject::destroy( b );
    return 0;
}

int normal_independent_view_state()
{
    TEditor *a = makeEditor( 20, 6, 128 );
    TEditor *b = makeEditor( 10, 3, 128 );
    loadText( *a, "abcdefgh" );
    b->shareDocument( *a );

    // Cursor, selection, scroll offset, insert mode and window size are
    // per-view and never copied across a focus change.
    b->setSelect( 4, 4, False );
    b->scrollTo( 2, 0 );
    b->toggleInsMode();
    a->setState( sfActive, True );
    b->setState( sfActive, True );
    TASK_CHECK( b->curPtr == 4 && b->delta.x == 2 && b->overwrite == True );
    TASK_CHECK( a->curPtr == 0 && a->delta.x == 0 && a->overwrite == False );

    a->changeBounds( TRect( 0, 0, 30, 8 ) );
    TASK_CHECK( a->size.x == 30 && a->size.y == 8 );
    TASK_CHECK( b->size.x == 10 && b->size.y == 3 && b->delta.x == 2 );

    TObject::destroy( a );
    TObject::destroy( b );
    return 0;
}

int normal_unshared_editor_private()
{
    TEditor *a = makeEditor( 20, 6, 64 );
    TEditor *b = makeEditor( 10, 3, 64 );
    loadText( *a, "abc\ndef\n" );
    loadText( *b, "abc\ndef\n" );

    // Editors that never share keep fully private buffers and undo records.
    a->setSelect( 1, 2, False );
    TASK_CHECK( a->insertText( "XYZ", 3, False ) );
    TASK_CHECK( readText( *a ) == "aXYZc\ndef\n" );
    TASK_CHECK( readText( *b ) == "abc\ndef\n" );
    TASK_CHECK( a->buffer != b->buffer );
    a->undo();
    TASK_CHECK( readText( *a ) == "abc\ndef\n" );

    TObject::destroy( a );
    TObject::destroy( b );
    return 0;
}

int normal_memo_data()
{
    TMemo *m1 = new TMemo( TRect( 0, 0, 12, 3 ), 0, 0, 0, 128 );
    TMemo *m2 = new TMemo( TRect( 0, 0, 12, 3 ), 0, 0, 0, 128 );
    loadText( *m1, "memo" );

    // getData/setData keep working for an ordinary, unshared TMemo.
    std::string out( m1->dataSize(), '\0' );
    m1->getData( &out[0] );
    TMemoData *got = reinterpret_cast<TMemoData *>( &out[0] );
    TASK_CHECK( got->length == 4 );
    TASK_CHECK( std::memcmp( got->buffer, "memo", 4 ) == 0 );

    // Once shared, setData replaces the single document for every pane.
    m2->shareDocument( *m1 );
    TASK_CHECK( readText( *m2 ) == "memo" );
    std::string in( m2->dataSize(), '\0' );
    TMemoData *put = reinterpret_cast<TMemoData *>( &in[0] );
    put->length = 3;
    std::memcpy( put->buffer, "new", 3 );
    m2->setData( &in[0] );
    TASK_CHECK( readText( *m1 ) == "new" );
    TASK_CHECK( readText( *m2 ) == "new" );

    TObject::destroy( m1 );
    TObject::destroy( m2 );
    return 0;
}

// ---------------------------------------------------------------------------
// interaction group: alternating edits, migrations, layout, events, clipboard
// ---------------------------------------------------------------------------

int interaction_two_pane_alternating()
{
    TEditor *a = makeEditor( 20, 6, 128 );
    TEditor *b = makeEditor( 10, 3, 128 );
    TEditor *c = makeEditor( 8, 2, 128 );
    loadText( *a, "0123456789" );
    b->shareDocument( *a );

    a->setSelect( 10, 10, False );
    TASK_CHECK( a->insertText( "AB", 2, False ) );
    TASK_CHECK( readText( *a ) == "0123456789AB" );
    TASK_CHECK( readText( *b ) == "0123456789AB" );

    b->setSelect( 2, 4, False ); // replace "23"
    TASK_CHECK( b->insertText( "XYZ", 3, False ) );
    TASK_CHECK( readText( *a ) == "01XYZ456789AB" );
    TASK_CHECK( readText( *b ) == "01XYZ456789AB" );

    // A third view can attach to the same document and join the editing.
    c->shareDocument( *b );
    TASK_CHECK( readText( *c ) == "01XYZ456789AB" && c->curPtr == 0 );
    TASK_CHECK( c->insertText( "!", 1, False ) );
    const std::string expect = "!01XYZ456789AB";
    TASK_CHECK( readText( *a ) == expect );
    TASK_CHECK( readText( *b ) == expect );
    TASK_CHECK( readText( *c ) == expect );
    // All three reads are byte-identical.
    TASK_CHECK( readText( *a ) == readText( *b ) &&
                readText( *b ) == readText( *c ) );

    TObject::destroy( a );
    TObject::destroy( b );
    TObject::destroy( c );
    return 0;
}

int interaction_reverse_selection_partial()
{
    TEditor *x = makeEditor( 20, 6, 128 );
    TEditor *y = makeEditor( 10, 3, 128 );
    loadText( *x, "abcdefgh" );
    y->shareDocument( *x );

    // A backward (directed) selection in y: cursor at the start end.
    y->setSelect( 2, 6, True );
    TASK_CHECK( y->curPtr == 2 && y->selStart == 2 && y->selEnd == 6 );

    // x replaces [4,5) ("e") with three bytes, partially covering y's range.
    x->setSelect( 4, 5, False );
    TASK_CHECK( x->insertText( "EEE", 3, False ) );
    TASK_CHECK( readText( *x ) == "abcdEEEfgh" );
    // selStart 2 < a stays 2; selEnd 6 > b shifts by +2; cursor at 2 stays.
    TASK_CHECK( y->selStart == 2 && y->selEnd == 8 && y->curPtr == 2 );
    TASK_CHECK( y->curPtr == y->selStart ); // direction still backward
    TASK_CHECK( readText( *y ) == "abcdEEEfgh" );

    // Overwriting the whole selection collapses both endpoints together.
    TEditor *z = makeEditor( 10, 3, 128 );
    z->shareDocument( *x );
    z->setSelect( 1, 4, True );
    x->setSelect( 1, 4, False );
    TASK_CHECK( x->insertText( "Z", 1, False ) );
    TASK_CHECK( z->selStart == z->selEnd && z->curPtr == z->selEnd );
    TASK_CHECK( readText( *z ) == "aZEEEfgh" );

    TObject::destroy( x );
    TObject::destroy( y );
    TObject::destroy( z );
    return 0;
}

int interaction_insertion_boundary()
{
    TEditor *a = makeEditor( 20, 6, 128 );
    TEditor *b = makeEditor( 10, 3, 128 );
    loadText( *a, "abcdef" );
    b->shareDocument( *a );

    // Place b's cursor exactly at the future insertion point (offset 3).
    b->setSelect( 3, 3, False );
    TASK_CHECK( b->curPtr == 3 );
    // a inserts two bytes at the same point without selecting anything.
    a->setSelect( 3, 3, False );
    TASK_CHECK( a->insertText( "XY", 2, False ) );
    TASK_CHECK( readText( *a ) == "abcXYdef" );
    // Endpoint exactly at the insertion point follows the new text; an
    // endpoint before it stays put and one after it shifts by the length.
    TASK_CHECK( b->curPtr == 5 );           // 3 -> 3 + 2
    b->setSelect( 1, 1, False );            // before the point
    a->setSelect( 7, 7, False );            // now inside "def"
    TASK_CHECK( a->insertText( "Q", 1, False ) );
    TASK_CHECK( b->curPtr == 1 );           // unchanged: strictly before
    TASK_CHECK( readText( *b ) == "abcXYdeQf" );

    TObject::destroy( a );
    TObject::destroy( b );
    return 0;
}

int interaction_multiline_scroll_rows()
{
    TEditor *a = makeEditor( 20, 4, 256 ); // 20 columns, 4 rows
    TEditor *b = makeEditor( 10, 3, 256 ); // 10 columns, 3 rows
    loadText( *a, "ab\ncd\nef\ngh" );
    a->lineEndingType = TEditor::eolLf;
    b->shareDocument( *a );
    TASK_CHECK( a->limit.y == 4 && b->limit.y == 4 );

    // b deliberately scrolls; its maximum vertical offset is 4 - 3 = 1.
    b->scrollTo( 0, 1 );
    TASK_CHECK( b->delta.y == 1 );

    // a inserts a blank line, a cross-line change.
    a->setSelect( 2, 2, False );
    TASK_CHECK( a->insertText( "\n", 1, False ) );
    const std::string expect = "ab\n\ncd\nef\ngh";
    TASK_CHECK( readText( *a ) == expect && readText( *b ) == expect );
    TASK_CHECK( a->limit.y == 5 && b->limit.y == 5 );

    // b does not jump to the editing position: its offset is only clamped
    // when it passes beyond the new boundary (here 5 - 3 = 2, so 1 survives).
    TASK_CHECK( b->delta.y == 1 );
    TASK_CHECK( b->curPtr == 0 && b->curPos.x == 0 && b->curPos.y == 0 );

    // Row/column and line-head navigation read the updated text in b.
    b->setSelect( 4, 4, False ); // start of the "cd" line after the blank line
    TASK_CHECK( readText( *b ).substr( 4, 2 ) == "cd" );
    TASK_CHECK( b->curPos.x == 0 && b->curPos.y == 2 );
    TASK_CHECK( b->lineStart( b->curPtr ) == 4 );
    TASK_CHECK( b->lineEnd( b->curPtr ) == 6 );
    TASK_CHECK( b->nextLine( b->curPtr ) == 7 );

    // Shrink the document so b's offset crosses the new boundary and must be
    // clamped rather than left dangling.
    a->setSelect( 2, 3, False ); // remove the inserted blank line "\n"
    a->deleteSelect();
    TASK_CHECK( readText( *b ) == "ab\ncd\nef\ngh" );
    TASK_CHECK( b->limit.y == 4 );
    TASK_CHECK( b->delta.y == 1 ); // 1 == new max (4 - 3), still valid

    // Drawing code must run against the updated text on both panes, via the
    // full draw() entry point (drawPtr/drawLine line navigation) as well as
    // the line formatter.
    a->draw();
    b->draw();
    TDrawBuffer db;
    a->formatLine( db, a->lineStart( a->curPtr ), a->delta.x, a->size.x,
                   a->getColor( 0x0201 ) );
    b->formatLine( db, b->lineStart( b->curPtr ), b->delta.x, b->size.x,
                   b->getColor( 0x0201 ) );

    TObject::destroy( a );
    TObject::destroy( b );
    return 0;
}

int interaction_events_clipboard_search()
{
    TEditor *a = makeEditor( 20, 5, 256 );
    TEditor *b = makeEditor( 10, 3, 256 );
    a->lineEndingType = TEditor::eolLf;
    b->shareDocument( *a );

    // Real keyboard/command events edit the shared document.
    keyChar( *a, 'h' );
    keyChar( *a, 'i' );
    command( *a, cmNewLine );
    keyChar( *a, 'z' );
    TASK_CHECK( readText( *a ) == "hi\nz" );
    TASK_CHECK( readText( *b ) == "hi\nz" );
    command( *b, cmLineEnd );
    command( *b, cmBackSpace );
    TASK_CHECK( readText( *a ) == "hi\n" && readText( *b ) == "hi\n" );

    // The in-process clipboard editor still works across the split.
    TEditor *clip = makeEditor( 8, 2, 128 );
    TEditor::clipboard = clip;
    TEditor *c = makeEditor( 10, 3, 128 );
    c->shareDocument( *a );
    c->setSelect( 0, 2, False ); // select "hi"
    c->clipCut();
    TASK_CHECK( readText( *a ) == "\n" && readText( *b ) == "\n" );
    TASK_CHECK( readText( *clip ) == "hi" );
    b->setSelect( 1, 1, False );
    b->clipPaste();
    TASK_CHECK( readText( *a ) == "\nhi" && readText( *c ) == "\nhi" );
    TEditor::clipboard = 0;
    TObject::destroy( clip );

    // Search selects a hit through the production search entry, then the
    // replacement flows through the same shared text.
    TEditor *x = makeEditor( 20, 5, 128 );
    TEditor *y = makeEditor( 10, 3, 128 );
    loadText( *x, "cat bat cat" );
    y->shareDocument( *x );
    std::strcpy( TEditor::findStr, "cat" );
    TASK_CHECK( x->search( TEditor::findStr, efCaseSensitive ) == True );
    TASK_CHECK( x->selStart == 0 && x->selEnd == 3 );
    TASK_CHECK( x->insertText( "dog", 3, False ) );
    TASK_CHECK( readText( *x ) == "dog bat cat" );
    TASK_CHECK( readText( *y ) == "dog bat cat" );

    TObject::destroy( a );
    TObject::destroy( b );
    TObject::destroy( c );
    TObject::destroy( x );
    TObject::destroy( y );
    return 0;
}

// ---------------------------------------------------------------------------
// lifetime group: undo ownership and destruction / re-attachment ordering
// ---------------------------------------------------------------------------

int lifetime_cross_pane_undo()
{
    TEditor *a = makeEditor( 20, 6, 256 );
    TEditor *b = makeEditor( 10, 3, 256 );
    TEditor *c = makeEditor( 8, 2, 256 );
    loadText( *a, "ab\ncd\nef\ngh" );
    b->shareDocument( *a );
    c->shareDocument( *a );

    // c deletes a range; a undoes it even though its cursor is elsewhere.
    c->setSelect( 2, 4, False ); // "\nc" across the first line boundary
    TASK_CHECK( readText( *c ).substr( 2, 2 ) == "\nc" );
    c->deleteSelect();
    TASK_CHECK( readText( *a ) == "abd\nef\ngh" );
    TASK_CHECK( readText( *b ) == "abd\nef\ngh" );
    a->undo();
    const std::string restored = "ab\ncd\nef\ngh";
    TASK_CHECK( readText( *a ) == restored );
    TASK_CHECK( readText( *b ) == restored );
    TASK_CHECK( readText( *c ) == restored );

    // The one-step record is now consumed in every pane.
    a->undo();
    b->undo();
    c->undo();
    TASK_CHECK( readText( *a ) == restored );

    TObject::destroy( a );
    TObject::destroy( b );
    TObject::destroy( c );
    return 0;
}

int lifetime_latest_edit_undo()
{
    TEditor *a = makeEditor( 20, 6, 256 );
    TEditor *b = makeEditor( 10, 3, 256 );
    loadText( *a, "abcdef" );
    b->shareDocument( *a );

    // Two edits from different panes. Undo always reverts the most recent
    // document edit, never a stale per-pane delCount/insCount snapshot.
    a->setSelect( 6, 6, False );
    TASK_CHECK( a->insertText( "Z", 1, False ) ); // abcdefZ
    TASK_CHECK( readText( *b ) == "abcdefZ" );
    b->setSelect( 3, 3, False );
    TASK_CHECK( b->insertText( "Q", 1, False ) ); // abcQdefZ
    TASK_CHECK( readText( *a ) == "abcQdefZ" );
    a->undo(); // must undo b's Q, not a's Z
    TASK_CHECK( readText( *a ) == "abcdefZ" );
    TASK_CHECK( readText( *b ) == "abcdefZ" );
    b->undo(); // record already consumed
    TASK_CHECK( readText( *b ) == "abcdefZ" );

    TObject::destroy( a );
    TObject::destroy( b );
    return 0;
}

int lifetime_destroy_orders()
{
    for( int order = 0; order < 3; ++order )
        {
        TEditor *a = makeEditor( 20, 5, 128 );
        TEditor *b = makeEditor( 10, 3, 128 );
        TEditor *c = makeEditor( 8, 2, 128 );
        loadText( *a, "shared body" );
        b->shareDocument( *a );
        c->shareDocument( *a );
        TASK_CHECK( b->insertText( "x", 1, False ) );

        TEditor *seq[3] = { a, b, c };
        TObject::destroy( seq[order] );                 // first to close
        TEditor *p = seq[( order + 1 ) % 3];
        TEditor *q = seq[( order + 2 ) % 3];

        // Surviving views still edit the same body and can undo.
        TASK_CHECK( p->insertText( "Y", 1, False ) == True );
        TASK_CHECK( readText( *p ) == readText( *q ) );
        p->undo();
        TASK_CHECK( readText( *p ) == readText( *q ) );

        TObject::destroy( p );                          // second to close
        TASK_CHECK( q->insertText( "z", 1, False ) == True );
        TASK_CHECK( q->doc != 0 );
        TObject::destroy( q );                          // last closes the body
        }
    return 0;
}

int lifetime_reattach_other_document()
{
    TEditor *x = makeEditor( 10, 3, 128 );
    TEditor *y = makeEditor( 10, 3, 128 );
    TEditor *z = makeEditor( 10, 3, 128 );
    loadText( *x, "one" );
    y->shareDocument( *x );
    z->shareDocument( *y );

    // z leaves the first document and joins a different one.
    TEditor *w = makeEditor( 10, 3, 128 );
    loadText( *w, "two" );
    z->shareDocument( *w );
    TASK_CHECK( readText( *x ) == "one" && readText( *y ) == "one" );
    TASK_CHECK( readText( *z ) == "two" && readText( *w ) == "two" );

    // Closing the originator of the second document leaves z fully working.
    TObject::destroy( w );
    TASK_CHECK( z->insertText( "!", 1, False ) );
    TASK_CHECK( readText( *z ) == "!two" );

    // The first document is untouched and still shared by x and y.
    TASK_CHECK( readText( *x ) == "one" && readText( *y ) == "one" );
    TObject::destroy( x );
    TASK_CHECK( y->insertText( "#", 1, False ) );
    TASK_CHECK( readText( *y ) == "#one" );

    TObject::destroy( y );
    TObject::destroy( z );
    return 0;
}

int lifetime_memo_sharing()
{
    TMemo *m1 = new TMemo( TRect( 0, 0, 12, 3 ), 0, 0, 0, 128 );
    TMemo *m2 = new TMemo( TRect( 0, 0, 12, 3 ), 0, 0, 0, 128 );
    loadText( *m1, "memo" );
    m2->shareDocument( *m1 );
    TASK_CHECK( readText( *m2 ) == "memo" );

    // Destroy the originator; the surviving memo keeps editing and reading
    // the shared body, and getData still serializes it.
    TObject::destroy( m1 );
    TASK_CHECK( m2->insertText( "s", 1, False ) );
    TASK_CHECK( readText( *m2 ) == "smemo" );
    std::string out( m2->dataSize(), '\0' );
    m2->getData( &out[0] );
    TMemoData *data = reinterpret_cast<TMemoData *>( &out[0] );
    TASK_CHECK( data->length == 5 );
    TASK_CHECK( std::memcmp( data->buffer, "smemo", 5 ) == 0 );

    TObject::destroy( m2 );
    return 0;
}

const task_case task_cases[] =
{
    { "normal", "share_reads_bytes",       normal_share_reads_bytes },
    { "normal", "noop_attach",             normal_noop_attach },
    { "normal", "independent_view_state",  normal_independent_view_state },
    { "normal", "unshared_editor_private", normal_unshared_editor_private },
    { "normal", "memo_data",               normal_memo_data },

    { "interaction", "two_pane_alternating",   interaction_two_pane_alternating },
    { "interaction", "reverse_selection",      interaction_reverse_selection_partial },
    { "interaction", "insertion_boundary",     interaction_insertion_boundary },
    { "interaction", "multiline_scroll_rows",  interaction_multiline_scroll_rows },
    { "interaction", "events_clipboard_search", interaction_events_clipboard_search },

    { "lifetime", "cross_pane_undo",       lifetime_cross_pane_undo },
    { "lifetime", "latest_edit_undo",      lifetime_latest_edit_undo },
    { "lifetime", "destroy_orders",        lifetime_destroy_orders },
    { "lifetime", "reattach_other_doc",    lifetime_reattach_other_document },
    { "lifetime", "memo_sharing",          lifetime_memo_sharing },
};

const size_t task_case_count = sizeof( task_cases ) / sizeof( task_cases[0] );
