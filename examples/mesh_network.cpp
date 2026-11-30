#include "Mesh2DNetwork.h"
#include "task_support/fixture.h"
#include <cmath>
#include <cstdio>
#include <vector>

// Two-listener synthesis: monitor junction velocities at (0,0) and (1,0).
int meshNetworkExample( double *interleaved, std::size_t frames )
{
  stk::Stk::setSampleRate( 48000 );

  stk::Mesh2D mesh( 6, 5 );
  fixture::settings( mesh );
  if ( !stk::configureMeshNetwork( mesh, fixture::graph() ) ) return 1;

  mesh.noteOn( 220, 0.2 );
  for ( std::size_t i=0; i<frames; ++i ) {
    mesh.tick();
    interleaved[i*2]   = stk::meshJunctionVelocity( mesh, 0, 0 );
    interleaved[i*2+1] = stk::meshJunctionVelocity( mesh, 1, 0 );
  }
  return 0;
}

#if !defined(TASK_EXAMPLE_LIBRARY)
int main( int argc, char **argv )
{
  if ( argc != 2 ) {
    std::fprintf( stderr, "usage: %s output.pcm\n", argv[0] );
    return 1;
  }
  std::vector<double> pcm( fixture::frames * 2 );
  if ( meshNetworkExample( pcm.data(), fixture::frames ) != 0 ) return 2;

  // Both channels must be finite, nonzero and decaying.
  double e[2] = { 0.0, 0.0 }, tail[2] = { 0.0, 0.0 };
  for ( std::size_t i=0; i<fixture::frames; ++i ) {
    for ( int c=0; c<2; ++c ) {
      double v = pcm[i*2+c];
      if ( !std::isfinite( v ) ) return 5;
      e[c] += v*v;
      if ( i >= fixture::frames - 8 ) tail[c] += v*v;
    }
  }
  for ( int c=0; c<2; ++c ) {
    if ( e[c] <= 1e-8 || !(tail[c] < e[c]) ) return 6;
  }

  std::FILE *f = std::fopen( argv[1], "wb" );
  if ( !f ) return 3;
  size_t n = std::fwrite( pcm.data(), sizeof(double), pcm.size(), f );
  std::fclose( f );
  return n == pcm.size() ? 0 : 4;
}
#endif
