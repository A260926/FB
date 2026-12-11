/*
 Cell secretion / uptake demo.

 Puts a dense population of secreting and consuming cells into a
 microenvironment, runs the cell source/sink step, and reports:
   - how much the final field changes when the same cells are created in a
     different order (with a few extra cells created and removed),
   - resident memory after repeated create / delete cycles,
   - CPU time per source/sink step.
*/

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <ctime>
#include <vector>
#include <random>
#include <algorithm>
#include <sys/resource.h>

#include "../BioFVM.h"

using namespace BioFVM;

struct CellSpec { double x, y, z, volume, S, T, U; };

static double cpu_seconds( void )
{
	struct rusage ru;
	getrusage( RUSAGE_SELF , &ru );
	return ru.ru_utime.tv_sec + 1e-6 * ru.ru_utime.tv_usec + ru.ru_stime.tv_sec + 1e-6 * ru.ru_stime.tv_usec;
}

static double peak_rss_mb( void )
{
	struct rusage ru;
	getrusage( RUSAGE_SELF , &ru );
#ifdef __APPLE__
	return ru.ru_maxrss / 1048576.0;
#else
	return ru.ru_maxrss / 1024.0;
#endif
}

static Basic_Agent* add_cell( Microenvironment& M , const CellSpec& c , double dt )
{
	Basic_Agent* a = create_basic_agent();
	a->register_microenvironment( &M );
	a->assign_position( c.x , c.y , c.z );
	a->volume = c.volume;
	(*a->secretion_rates)[0] = c.S;
	(*a->saturation_densities)[0] = c.T;
	(*a->uptake_rates)[0] = c.U;
	a->set_internal_uptake_constants( dt );
	return a;
}

static void remove_all_cells( void )
{
	while( all_basic_agents.size() > 0 )
	{ delete_basic_agent( 0 ); }
}

static std::vector<double> run_once( Microenvironment& M , std::vector<CellSpec> cells , bool shuffled , double dt , int steps )
{
	std::mt19937 g( 3 );
	for( int i=0; i < M.number_of_voxels(); i++ )
	{ M.density_vector(i)[0] = 1.0; }
	if( shuffled )
	{
		std::shuffle( cells.begin() , cells.end() , g );
		for( int i=0; i < 200; i++ )
		{ add_cell( M , cells[i] , dt ); }
	}
	for( size_t i=0; i < cells.size(); i++ )
	{ add_cell( M , cells[i] , dt ); }
	if( shuffled )
	{
		for( int i=0; i < 200; i++ )
		{ delete_basic_agent( 0 ); }
	}
	for( int n=0; n < steps; n++ )
	{ M.simulate_cell_sources_and_sinks( dt ); }
	std::vector<double> out( M.number_of_voxels() );
	for( int i=0; i < M.number_of_voxels(); i++ )
	{ out[i] = M.density_vector(i)[0]; }
	remove_all_cells();
	return out;
}

int main( int argc, char* argv[] )
{
	int number_of_cells = 150000;
	if( argc > 1 )
	{ number_of_cells = atoi( argv[1] ); }

	Microenvironment M;
	M.name = "cell sources demo";
	M.set_density( 0 , "oxygen" , "dimensionless" );
	double dx = 20.0;
	M.resize_space_uniform( 0,600, 0,600, 0,600, dx );

	double dt = 0.01;
	std::mt19937 g( 1 );
	std::uniform_real_distribution<double> u( 0.0 , 1.0 );
	std::vector<CellSpec> cells( number_of_cells );
	for( int i=0; i < number_of_cells; i++ )
	{
		CellSpec& c = cells[i];
		c.x = 600*u(g); c.y = 600*u(g); c.z = 600*u(g);
		c.volume = 2494.0 * ( 0.5 + 2.0*u(g) );
		c.S = 0; c.T = 0; c.U = 0;
		if( i % 2 == 0 ) { c.S = 10 + 40*u(g); c.T = 1 + 2*u(g); }
		else { c.U = 10 + 40*u(g); }
	}

	// 1. same cells, different creation order
	std::vector<double> a = run_once( M , cells , false , dt , 20 );
	std::vector<double> b = run_once( M , cells , true , dt , 20 );
	double maxdiff = 0.0;
	for( size_t i=0; i < a.size(); i++ )
	{ maxdiff = std::max( maxdiff , std::fabs( a[i]-b[i] ) / ( std::fabs( a[i] ) + 1e-12 ) ); }
	printf( "order sensitivity: max relative difference between two creation orders = %.3e\n" , maxdiff );

	// 2. repeated create / delete cycles
	for( int cycle=1; cycle <= 4; cycle++ )
	{
		for( int i=0; i < number_of_cells; i++ )
		{ add_cell( M , cells[i] , dt ); }
		M.simulate_cell_sources_and_sinks( dt );
		remove_all_cells();
		printf( "create/delete cycle %d: peak RSS %.1f MB\n" , cycle , peak_rss_mb() );
	}

	// 3. cost of the source/sink step
	for( int i=0; i < number_of_cells; i++ )
	{ add_cell( M , cells[i] , dt ); }
	int steps = 200;
	double t0 = cpu_seconds();
	for( int n=0; n < steps; n++ )
	{ M.simulate_cell_sources_and_sinks( dt ); }
	double t1 = cpu_seconds();
	printf( "source/sink step: %d cells, %d voxels, %.3f ms CPU per step\n" , number_of_cells , M.number_of_voxels() , 1e3*(t1-t0)/steps );
	return 0;
}
