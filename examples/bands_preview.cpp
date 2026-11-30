// Render a preview that compares legacy and banded rasterization output.
//
// Usage: bands_preview <output-directory>
//
// Writes legacy.ppm and banded.ppm (binary P6, 256x96) plus rows.csv, which
// lists the maximum absolute byte difference per output row.  The scene has
// a curved shape with a reverse-wound hole and a soft, offset shadow that
// crosses many band boundaries.

#define CANVAS_ITY_IMPLEMENTATION
#include "src/canvas_ity.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace canvas_ity;

static void scene( canvas &c, int w, int h )
{
    // Dim background so the shadow is visible.
    c.set_color( fill_style, 0.12f, 0.16f, 0.28f, 1.0f );
    c.fill_rectangle( 0.0f, 0.0f, static_cast< float >( w ),
                      static_cast< float >( h ) );

    // Soft shadow with a non-integer offset, spanning every band.
    c.set_shadow_color( 0.0f, 0.02f, 0.08f, 0.85f );
    c.set_shadow_blur( 6.0f );
    c.shadow_offset_x = 3.5f;
    c.shadow_offset_y = 4.25f;

    // A wavy blob with a reverse-wound hole cut out of its middle.
    c.set_color( fill_style, 0.95f, 0.55f, 0.15f, 1.0f );
    c.begin_path();
    c.move_to( 18.5f, 12.25f );
    c.bezier_curve_to( 90.0f, -6.5f, 150.0f, 30.5f, 232.5f, 16.25f );
    c.bezier_curve_to( 258.0f, 52.0f, 210.0f, 86.5f, 226.0f, 91.75f );
    c.line_to( 30.25f, 90.5f );
    c.bezier_curve_to( 2.0f, 62.25f, 40.0f, 44.0f, 18.5f, 12.25f );
    c.close_path();
    // Hole, wound in the opposite direction so the nonzero rule removes it.
    c.move_to( 92.25f, 34.5f );
    c.line_to( 168.5f, 34.5f );
    c.line_to( 168.5f, 66.75f );
    c.line_to( 92.25f, 66.75f );
    c.close_path();
    c.fill();

    // Turn the shadow off again and add a crisp accent stroke.
    c.set_shadow_color( 0.0f, 0.0f, 0.0f, 0.0f );
    c.set_line_width( 1.85f );
    c.set_color( stroke_style, 0.95f, 0.9f, 0.35f, 0.9f );
    c.begin_path();
    c.move_to( 6.5f, 8.25f );
    c.bezier_curve_to( 240.0f, 22.0f, 12.0f, 74.0f, 249.5f, 87.75f );
    c.stroke();
    // Round the frame off with the hole showing through a second layer.
    c.set_color( fill_style, 0.25f, 0.85f, 0.55f, 0.55f );
    c.begin_path();
    c.move_to( 40.5f, 6.5f );
    c.bezier_curve_to( 120.0f, 44.0f, 150.0f, 20.0f, 214.75f, 88.5f );
    c.line_to( 36.25f, 90.75f );
    c.close_path();
    c.fill();
}

static bool write_ppm(
    std::string const &path,
    unsigned char const *rgba,
    int width,
    int height )
{
    std::FILE *file = std::fopen( path.c_str(), "wb" );
    if ( !file )
        return false;
    std::fprintf( file, "P6\n%d %d\n255\n", width, height );
    for ( int y = 0; y < height; ++y )
        for ( int x = 0; x < width; ++x )
            if ( std::fwrite( rgba + ( y * width + x ) * 4, 1, 3, file ) != 3 )
            {
                std::fclose( file );
                return false;
            }
    return std::fclose( file ) == 0;
}

int main( int argc, char **argv )
{
    if ( argc < 2 )
    {
        std::fprintf( stderr, "usage: bands_preview <output-directory>\n" );
        return 2;
    }
    std::string directory = argv[ 1 ];
    if ( !directory.empty() && directory[ directory.size() - 1 ] != '/' )
        directory += "/";
    int const width = 256;
    int const height = 96;
    int const band_rows = 7;

    canvas legacy( width, height );
    canvas banded( width, height, band_rows );
    scene( legacy, width, height );
    scene( banded, width, height );

    std::vector< unsigned char > a( width * height * 4 );
    std::vector< unsigned char > b( width * height * 4 );
    legacy.get_image_data( &a[ 0 ], width, height, width * 4, 0, 0 );
    banded.get_image_data( &b[ 0 ], width, height, width * 4, 0, 0 );

    if ( !write_ppm( directory + "legacy.ppm", &a[ 0 ], width, height ) ||
         !write_ppm( directory + "banded.ppm", &b[ 0 ], width, height ) )
    {
        std::fprintf( stderr, "failed to write images\n" );
        return 3;
    }

    std::FILE *rows = std::fopen( ( directory + "rows.csv" ).c_str(), "wb" );
    if ( !rows )
        return 3;
    std::fprintf( rows, "row,max_channel_difference\n" );
    int worst = 0;
    for ( int y = 0; y < height; ++y )
    {
        int maximum = 0;
        for ( int x = 0; x < width; ++x )
            for ( int channel = 0; channel < 4; ++channel )
            {
                int index = ( y * width + x ) * 4 + channel;
                int difference = std::abs( static_cast< int >( a[ index ] ) -
                                           static_cast< int >( b[ index ] ) );
                if ( difference > maximum )
                    maximum = difference;
            }
        if ( maximum > worst )
            worst = maximum;
        std::fprintf( rows, "%d,%d\n", y, maximum );
    }
    if ( std::fclose( rows ) != 0 )
        return 3;

    std::printf( "BANDS_PREVIEW %dx%d band_rows=%d maxdiff=%d\n",
                 width, height, band_rows, worst );
    return 0;
}
