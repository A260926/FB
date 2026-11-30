// Contract tests for canvas_ity's bounded-memory banded rasterizer.
//
// Every drawing sequence here is sent to a legacy canvas and to banded
// canvases with several band heights, and every channel of every valid
// pixel is compared directly (at most one byte of difference).  The same
// geometry is also checked against explicit coverage constants so that a
// mistake shared by both modes cannot hide.  The memory group measures real
// live allocations through a replacement operator new rather than consulting
// a hand-written statistic.

#define CANVAS_ITY_IMPLEMENTATION
#include "src/canvas_ity.hpp"
#include "task_support/check.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

using namespace canvas_ity;

// ======== ALLOCATION TRACKING ========
//
// Global replacements for the scalar and array allocation functions record
// the number of live bytes while a measurement is armed.  The final bitmap
// and any caller-owned image data are excluded by construction: the tracked
// window is opened only around the drawing calls, after construction, and
// the allocation tracker attributes every live byte in that window to the
// renderer.
//
static bool tracking = false;
static std::size_t live_bytes = 0;
static std::size_t peak_bytes = 0;

struct alignas( std::max_align_t ) allocation_header {
    std::size_t size;
    bool tracked;
};

void *operator new( std::size_t n )
{
    allocation_header *header = static_cast< allocation_header * >(
        std::malloc( sizeof( allocation_header ) + ( n ? n : 1 ) ) );
    if ( !header )
        throw std::bad_alloc();
    header->size = n;
    header->tracked = tracking;
    if ( tracking )
    {
        live_bytes += n;
        peak_bytes = std::max( peak_bytes, live_bytes );
    }
    return header + 1;
}

void operator delete( void *p ) noexcept
{
    if ( !p )
        return;
    allocation_header *header = static_cast< allocation_header * >( p ) - 1;
    if ( header->tracked )
        live_bytes -= header->size;
    std::free( header );
}

void *operator new[]( std::size_t n ) { return ::operator new( n ); }
void operator delete[]( void *p ) noexcept { ::operator delete( p ); }

static void arm() { live_bytes = 0; peak_bytes = 0; tracking = true; }
static std::size_t disarm() { tracking = false; return peak_bytes; }

// ======== SHARED DRAWING SEQUENCE ========
//
// This sequence exercises every requirement: an S-shaped cubic that spans
// many bands, a hole wound in the opposite direction, a rotated and sheared
// transform, a dashed stroke crossing a closed seam, a translucent
// background, a non-default compositing operation, two nested fractional
// clips, and a shadow whose source lies outside the canvas but whose blur
// reaches inside it.  Two fractional blur tails (5 and 6) are used so the
// seam between bands is exercised for both box weights.
//
static void base_scene( canvas &c, int w, int h )
{
    c.set_color( fill_style, 0.15f, 0.35f, 0.65f, 0.42f );
    c.fill_rectangle( 0.0f, 0.0f, w * 0.8f, h * 0.55f );

    c.save();
    c.begin_path();
    c.rectangle( 1.25f, 0.75f, w - 3.5f, h - 2.25f );
    c.clip();
    c.begin_path();
    c.rectangle( 4.5f, 3.25f, w - 9.0f, h - 7.5f );
    c.clip();

    // Translucent S-curve fill with a reverse-wound hole, both crossing many
    // bands.  The curve begins off the left edge of the canvas.
    c.set_color( fill_style, 0.85f, 0.25f, 0.15f, 0.7f );
    c.begin_path();
    c.move_to( -6.5f, 3.25f );
    c.bezier_curve_to( w * 0.9f, h * 0.25f, w * -0.3f, h * 0.8f,
                       w - 5.25f, h - 2.5f );
    c.line_to( w - 4.0f, h - 1.5f );
    c.bezier_curve_to( w * 0.2f, h * 0.6f, w * 0.8f, h * 0.15f, 2.5f,
                       h * 0.1f );
    c.close_path();
    // Reverse-wound hole.
    c.move_to( w * 0.3f, h * 0.3f );
    c.line_to( w * 0.7f, h * 0.3f );
    c.line_to( w * 0.7f, h * 0.7f );
    c.line_to( w * 0.3f, h * 0.7f );
    c.close_path();
    c.fill();

    // Rotated and sheared dash stroke crossing its own closed seam.
    c.save();
    c.translate( w * 0.5f, h * 0.5f );
    c.transform( 0.92f, 0.21f, -0.17f, 0.98f, 0.0f, 0.0f );
    c.set_line_width( 2.35f );
    float dashes[ 2 ] = { 4.25f, 2.75f };
    c.set_line_dash( dashes, 2 );
    c.set_color( stroke_style, 0.1f, 0.75f, 0.4f, 0.85f );
    c.begin_path();
    c.move_to( -w * 0.42f, -h * 0.4f );
    c.bezier_curve_to( w * 0.35f, -h * 0.55f, -w * 0.35f, h * 0.5f,
                       w * 0.42f, h * 0.4f );
    c.stroke();
    c.set_line_dash( 0, 0 );
    c.restore();

    // Non-default compositing of a translucent block.
    c.global_composite_operation = destination_atop;
    c.set_color( fill_style, 0.2f, 0.75f, 0.3f, 0.55f );
    c.begin_path();
    c.rectangle( w * 0.35f, h * 0.05f, w * 0.4f, h * 0.4f );
    c.fill();
    c.global_composite_operation = source_over;

    c.restore();

    // Shadow source entirely outside the canvas on the left; only the blur
    // reaches inside, and the target clip is applied after the filter.
    c.save();
    c.begin_path();
    c.move_to( 2.25f, 1.25f );
    c.line_to( w - 2.75f, 3.5f );
    c.line_to( w - 3.0f, h - 2.0f );
    c.line_to( 1.5f, h - 3.25f );
    c.close_path();
    c.clip();
    c.set_shadow_color( 0.05f, 0.1f, 0.45f, 0.8f );
    c.set_shadow_blur( 6.0f );
    c.shadow_offset_x = -w * 0.5f - 9.5f;
    c.shadow_offset_y = 4.25f;
    c.set_color( fill_style, 0.9f, 0.85f, 0.2f, 0.7f );
    c.begin_path();
    c.rectangle( -w * 0.5f - 12.0f, h * 0.2f, w * 0.5f, h * 0.55f );
    c.fill();
    c.restore();
}

static void blur_scene( canvas &c, int w, int h, float blur )
{
    c.set_color( fill_style, 0.2f, 0.3f, 0.5f, 0.4f );
    c.fill_rectangle( 0.0f, 0.0f, w, h );
    c.save();
    c.begin_path();
    c.rectangle( 1.5f, 2.25f, w - 3.0f, h - 4.5f );
    c.clip();
    c.set_shadow_color( 0.7f, 0.1f, 0.05f, 0.75f );
    c.set_shadow_blur( blur );
    c.shadow_offset_x = -4.75f;
    c.shadow_offset_y = 3.25f;
    c.set_color( fill_style, 0.95f, 0.9f, 0.15f, 0.8f );
    c.begin_path();
    c.move_to( 3.25f, 2.5f );
    c.bezier_curve_to( w * 0.85f, h * 0.2f, w * 0.05f, h * 0.85f,
                       w - 3.5f, h - 3.25f );
    c.line_to( w - 4.0f, h - 2.0f );
    c.line_to( 3.0f, h - 2.5f );
    c.close_path();
    c.fill();
    c.restore();
}

// A single half-pixel rectangle has a known, exact coverage of 0.5 for each
// boundary pixel.  This is compared against a constant, so a shared bug in
// both rasterization modes is still caught.
//
static void half_pixel_scene( canvas &c )
{
    c.set_color( fill_style, 1.0f, 1.0f, 1.0f, 1.0f );
    c.fill_rectangle( 1.5f, 1.5f, 3.0f, 2.0f );
}

static int compare( canvas &legacy, canvas &banded, int w, int h )
{
    std::vector< unsigned char > a( static_cast< size_t >( w * h * 4 ) );
    std::vector< unsigned char > b( static_cast< size_t >( w * h * 4 ) );
    legacy.get_image_data( &a[ 0 ], w, h, w * 4, 0, 0 );
    banded.get_image_data( &b[ 0 ], w, h, w * 4, 0, 0 );
    for ( size_t index = 0; index < a.size(); ++index )
    {
        int difference = std::abs( static_cast< int >( a[ index ] ) -
                                   static_cast< int >( b[ index ] ) );
        if ( difference > 1 )
        {
            std::fprintf( stderr, "pixel byte %zu channel %zu: legacy=%d "
                          "banded=%d\n", index / 4, index % 4,
                          static_cast< int >( a[ index ] ),
                          static_cast< int >( b[ index ] ) );
            TASK_CHECK( difference <= 1 );
            return 1;
        }
    }
    return 0;
}

// ======== COVERAGE GROUP ========

static int coverage_all_bands()
{
    static int const widths[ ] = { 23, 32, 41 };
    static int const heights[ ] = { 17, 29, 48 };
    static int const bands[ ] = { 1, 7, 31, 64 };
    for ( int wi = 0; wi < 3; ++wi )
        for ( int hi = 0; hi < 3; ++hi )
            for ( int bi = 0; bi < 4; ++bi )
            {
                int w = widths[ wi ];
                int h = heights[ hi ];
                canvas legacy( w, h );
                canvas banded( w, h, bands[ bi ] );
                base_scene( legacy, w, h );
                base_scene( banded, w, h );
                TASK_CHECK( compare( legacy, banded, w, h ) == 0 );
                // The reverse-wound hole must really be open in both modes.
                std::vector< unsigned char > hole( w * h * 4 );
                banded.get_image_data( &hole[ 0 ], w, h, w * 4, 0, 0 );
                TASK_CHECK( hole[ ( ( h / 2 ) * w + w / 2 ) * 4 + 3 ] < 8 );
            }
    TASK_CHECK( true );
    return 0;
}

static int coverage_half_pixel()
{
    // Coverage 0.5 on the four half-covered edges of a 3x2 rectangle placed
    // on half-pixel boundaries, and full coverage inside.  The alpha channel
    // makes the coverage visible independent of color.
    canvas legacy( 6, 5 );
    canvas banded( 6, 5, 7 );
    half_pixel_scene( legacy );
    half_pixel_scene( banded );
    std::vector< unsigned char > a( 6 * 5 * 4 ), b( 6 * 5 * 4 );
    legacy.get_image_data( &a[ 0 ], 6, 5, 24, 0, 0 );
    banded.get_image_data( &b[ 0 ], 6, 5, 24, 0, 0 );
    for ( size_t index = 0; index < a.size(); ++index )
        TASK_CHECK( std::abs( static_cast< int >( a[ index ] ) -
                              static_cast< int >( b[ index ] ) ) <= 1 );
    // The rectangle spans [1.5, 4.5) x [1.5, 3.5).  Pixel (1,1) is a
    // quarter-covered corner, (2,1) is half covered along the top edge, and
    // (2,2) is fully interior.  The constants check the coverage semantics
    // themselves, not only agreement between the two modes.
    for ( int pass = 0; pass < 2; ++pass )
    {
        unsigned char const *pixels = pass ? &b[ 0 ] : &a[ 0 ];
        int corner = pixels[ ( 1 * 6 + 1 ) * 4 + 3 ];
        int edge = pixels[ ( 1 * 6 + 2 ) * 4 + 3 ];
        int inside = pixels[ ( 2 * 6 + 2 ) * 4 + 3 ];
        int outside = pixels[ ( 1 * 6 + 0 ) * 4 + 3 ];
        TASK_CHECK( corner >= 60 && corner <= 68 );
        TASK_CHECK( edge >= 124 && edge <= 132 );
        TASK_CHECK( inside >= 250 );
        TASK_CHECK( outside == 0 );
    }
    return 0;
}

static int coverage_resume_state()
{
    // Reuse a single canvas, save/restore with a clip, keep drawing, then
    // clear and draw again.  Both modes must stay in lockstep throughout.
    static int const bands[ ] = { 1, 7, 31, 64 };
    for ( int bi = 0; bi < 4; ++bi )
    {
        int w = 37;
        int h = 45;
        canvas legacy( w, h );
        canvas banded( w, h, bands[ bi ] );
        for ( int pass = 0; pass < 3; ++pass )
        {
            base_scene( legacy, w, h );
            base_scene( banded, w, h );
            TASK_CHECK( compare( legacy, banded, w, h ) == 0 );
            legacy.save();
            banded.save();
            legacy.begin_path();
            banded.begin_path();
            legacy.rectangle( 5.25f, 6.5f, 22.5f, 30.25f );
            banded.rectangle( 5.25f, 6.5f, 22.5f, 30.25f );
            legacy.clip();
            banded.clip();
            legacy.set_color( fill_style, 0.3f, 0.6f, 0.9f, 0.5f );
            banded.set_color( fill_style, 0.3f, 0.6f, 0.9f, 0.5f );
            legacy.fill_rectangle( 0.0f, 0.0f, w, h );
            banded.fill_rectangle( 0.0f, 0.0f, w, h );
            legacy.restore();
            banded.restore();
            TASK_CHECK( compare( legacy, banded, w, h ) == 0 );
            legacy.clear_rectangle( 4.5f, 7.25f, 20.0f, 26.5f );
            banded.clear_rectangle( 4.5f, 7.25f, 20.0f, 26.5f );
            TASK_CHECK( compare( legacy, banded, w, h ) == 0 );
            legacy.fill_rectangle( 0.0f, 0.0f, w, h );
            banded.fill_rectangle( 0.0f, 0.0f, w, h );
            TASK_CHECK( compare( legacy, banded, w, h ) == 0 );
        }
    }
    return 0;
}

static int coverage_expansion_count()
{
    // A banded fill of a cubic path must tessellate that curve once and a
    // banded stroke must expand the stroke outline once, regardless of the
    // number of bands.  The counters are read-only evidence of that.
    canvas legacy( 64, 96 );
    canvas banded( 64, 96, 7 );
    unsigned long path_legacy = 0, stroke_legacy = 0;
    unsigned long path_banded = 0, stroke_banded = 0;
    int check = 0;
    for ( canvas *c : { &legacy, &banded } )
    {
        unsigned long path_before = detail::path_expansions;
        unsigned long stroke_before = detail::stroke_expansions;
        c->set_color( fill_style, 0.9f, 0.2f, 0.1f, 0.7f );
        c->begin_path();
        c->move_to( 2.25f, 3.5f );
        c->bezier_curve_to( 70.0f, 20.0f, -8.0f, 80.0f, 61.0f, 92.25f );
        c->line_to( 61.0f, 94.0f );
        c->close_path();
        c->fill();
        c->set_color( stroke_style, 0.1f, 0.8f, 0.3f, 0.9f );
        c->begin_path();
        c->bezier_curve_to( -4.0f, 10.5f, 74.0f, 50.0f, 10.0f, 90.0f );
        c->stroke();
        if ( check == 0 )
        {
            path_legacy = detail::path_expansions - path_before;
            stroke_legacy = detail::stroke_expansions - stroke_before;
        }
        else
        {
            path_banded = detail::path_expansions - path_before;
            stroke_banded = detail::stroke_expansions - stroke_before;
        }
        ++check;
    }
    // One fill and one stroke per canvas: two tessellations and one stroke
    // outline expansion.  The banded canvas must match the legacy count
    // exactly, proving the expansion chain runs once and not per band.
    TASK_CHECK( path_legacy == 2 );
    TASK_CHECK( stroke_legacy == 1 );
    TASK_CHECK( path_banded == path_legacy );
    TASK_CHECK( stroke_banded == stroke_legacy );
    TASK_CHECK( compare( legacy, banded, 64, 96 ) == 0 );
    return 0;
}

static int coverage_reject_bands()
{
    bool threw_low = false;
    bool threw_high = false;
    bool threw_zero = false;
    try { canvas bad( 4, 4, 0 ); } catch ( std::invalid_argument & ) {
        threw_zero = true; }
    try { canvas bad( 4, 4, 65 ); } catch ( std::invalid_argument & ) {
        threw_high = true; }
    try { canvas bad( 4, 4, -3 ); } catch ( std::invalid_argument & ) {
        threw_low = true; }
    TASK_CHECK( threw_zero );
    TASK_CHECK( threw_high );
    TASK_CHECK( threw_low );
    canvas good( 4, 4, 1 );
    canvas edge( 4, 4, 64 );
    (void)good;
    (void)edge;
    return 0;
}

// ======== SHADOW GROUP ========

static int shadow_blur_seams()
{
    static float const blurs[ ] = { 5.0f, 6.0f };
    static int const bands[ ] = { 1, 7, 31, 64 };
    int w = 48;
    int h = 56;
    for ( int si = 0; si < 2; ++si )
        for ( int bi = 0; bi < 4; ++bi )
        {
            canvas legacy( w, h );
            canvas banded( w, h, bands[ bi ] );
            blur_scene( legacy, w, h, blurs[ si ] );
            blur_scene( banded, w, h, blurs[ si ] );
            TASK_CHECK( compare( legacy, banded, w, h ) == 0 );
        }
    TASK_CHECK( true );
    return 0;
}

static int shadow_source_outside()
{
    // The shadow source is entirely to the left of the canvas; only the
    // blurred halo reaches inside, and the target clip is applied after the
    // filter.  Compare a banded canvas against legacy across band heights.
    static int const bands[ ] = { 1, 7, 31, 64 };
    for ( int bi = 0; bi < 4; ++bi )
    {
        int w = 40;
        int h = 60;
        canvas legacy( w, h );
        canvas banded( w, h, bands[ bi ] );
        for ( canvas *c : { &legacy, &banded } )
        {
            c->set_color( fill_style, 0.1f, 0.1f, 0.1f, 0.3f );
            c->fill_rectangle( 0.0f, 0.0f, w, h );
            c->save();
            c->begin_path();
            c->rectangle( 3.5f, 4.25f, w - 8.0f, h - 9.0f );
            c->clip();
            c->set_shadow_color( 0.0f, 0.2f, 0.8f, 0.9f );
            c->set_shadow_blur( 6.0f );
            // The source rectangle's right edge is just outside the canvas;
            // only its blurred halo reaches the left columns.
            c->shadow_offset_x = -2.25f;
            c->shadow_offset_y = 2.5f;
            c->set_color( fill_style, 0.9f, 0.7f, 0.1f, 0.8f );
            c->begin_path();
            c->rectangle( -w - 4.0f, 10.0f, w + 3.25f, h - 20.0f );
            c->fill();
            c->restore();
        }
        TASK_CHECK( compare( legacy, banded, w, h ) == 0 );
        // The interior of the canvas must actually receive the blur.
        std::vector< unsigned char > pixels( w * h * 4 );
        banded.get_image_data( &pixels[ 0 ], w, h, w * 4, 0, 0 );
        int lit = 0;
        for ( int y = 0; y < h; ++y )
            for ( int x = 0; x < w; ++x )
                if ( pixels[ ( y * w + x ) * 4 + 2 ] >
                     pixels[ ( y * w + x ) * 4 + 0 ] + 8 )
                    ++lit;
        TASK_CHECK( lit > 10 );
    }
    return 0;
}

// ======== MEMORY GROUP ========

static void memory_scene( canvas &c )
{
    // Two nested clips, an S-curve fill, a stroke, and a blurred shadow with
    // a non-integer tail.  Fewer than 128 flattened edges in total.
    c.set_color( fill_style, 0.2f, 0.3f, 0.4f, 0.5f );
    c.fill_rectangle( 0.0f, 0.0f, 200.0f, 64.0f );
    c.save();
    c.begin_path();
    c.rectangle( 2.25f, 1.5f, 250.0f, 8188.0f );
    c.clip();
    c.begin_path();
    c.move_to( 10.5f, 20.25f );
    c.bezier_curve_to( 240.0f, 30.0f, 10.0f, 6000.0f, 240.0f, 8180.0f );
    c.line_to( 30.0f, 8170.0f );
    c.close_path();
    c.clip();
    c.set_shadow_color( 0.0f, 0.0f, 0.0f, 0.8f );
    c.set_shadow_blur( 6.0f );
    c.shadow_offset_x = 2.25f;
    c.shadow_offset_y = 3.5f;
    c.set_color( fill_style, 1.0f, 0.25f, 0.0f, 1.0f );
    c.begin_path();
    c.move_to( 20.25f, 8.25f );
    c.bezier_curve_to( 230.75f, 5.25f, -10.5f, 4100.5f, 228.75f, 8183.75f );
    c.line_to( 228.75f, 8185.0f );
    c.line_to( 24.25f, 8185.0f );
    c.close_path();
    c.fill();
    c.restore();
    c.set_line_width( 2.5f );
    c.set_color( stroke_style, 0.2f, 0.8f, 0.4f, 0.9f );
    c.begin_path();
    c.move_to( 5.0f, 5.0f );
    c.bezier_curve_to( 250.0f, 10.0f, -4.0f, 8184.0f, 251.0f, 8189.0f );
    c.stroke();
}

static int memory_bounded_by_height()
{
    // Peak live allocation during drawing, excluding the final bitmap (which
    // is allocated in the constructor) and any caller image data, must stay
    // under 4 MiB for a 256x8192 canvas.  Growing the height by a large
    // factor must not grow the peak, proving there is no full-height
    // temporary.
    static int const heights[ ] = { 512, 2048, 8192 };
    std::size_t peaks[ 3 ];
    for ( int index = 0; index < 3; ++index )
    {
        canvas c( 256, heights[ index ], 7 );
        arm();
        memory_scene( c );
        peaks[ index ] = disarm();
        TASK_CHECK( peaks[ index ] < 4 * 1024 * 1024 );
    }
    TASK_CHECK( peaks[ 1 ] <= peaks[ 0 ] + 4096 );
    TASK_CHECK( peaks[ 2 ] <= peaks[ 0 ] + 8192 );
    // The final bitmap must have received the drawing, and it must match the
    // legacy rasterizer rather than a degenerate image.
    canvas probe( 256, 8192, 7 );
    canvas reference( 256, 8192 );
    memory_scene( probe );
    memory_scene( reference );
    std::vector< unsigned char > a( 256 * 8192 * 4 );
    std::vector< unsigned char > b( 256 * 8192 * 4 );
    probe.get_image_data( &a[ 0 ], 256, 8192, 256 * 4, 0, 0 );
    reference.get_image_data( &b[ 0 ], 256, 8192, 256 * 4, 0, 0 );
    int painted = 0;
    for ( size_t index = 0; index < a.size(); ++index )
    {
        if ( a[ index ] != 0 )
            ++painted;
        if ( std::abs( static_cast< int >( a[ index ] ) -
                       static_cast< int >( b[ index ] ) ) > 1 )
            TASK_CHECK( false );
    }
    TASK_CHECK( painted > 1000 );
    return 0;
}

static int memory_summary()
{
    // Report the measured peak for each supported band height in a long
    // canvas, confirming that band height is the only growing term and that
    // it stays well below the limit.
    static int const bands[ ] = { 1, 7, 31, 64 };
    for ( int index = 0; index < 4; ++index )
    {
        canvas c( 256, 8192, bands[ index ] );
        arm();
        memory_scene( c );
        std::size_t peak = disarm();
        std::printf( "MEMORY band_rows=%d peak=%zu\n", bands[ index ], peak );
        TASK_CHECK( peak < 4 * 1024 * 1024 );
    }
    return 0;
}

// ======== REGISTRATION ========

extern const struct task_case task_cases[ ];
extern const size_t task_case_count;

const struct task_case task_cases[ ] = {
    { "coverage", "all_bands", coverage_all_bands },
    { "coverage", "half_pixel", coverage_half_pixel },
    { "coverage", "resume_state", coverage_resume_state },
    { "coverage", "expansion_count", coverage_expansion_count },
    { "coverage", "reject_bands", coverage_reject_bands },
    { "shadow", "blur_seams", shadow_blur_seams },
    { "shadow", "source_outside", shadow_source_outside },
    { "memory", "bounded_by_height", memory_bounded_by_height },
    { "memory", "summary", memory_summary },
};
const size_t task_case_count = sizeof( task_cases ) / sizeof( task_cases[ 0 ] );
