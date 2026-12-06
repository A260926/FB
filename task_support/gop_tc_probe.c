/*
gop time code probe: reads an mpeg-2 elementary stream and prints for every group of
pictures header the time code stored in it, next to the picture it belongs to.

the mpeg-2 gop header time code belongs to the first displayed picture of the gop, i.e.
the picture whose temporal_reference is zero. due to b frame reordering that picture is
often coded after the gop's i picture, so the time code must not be read as the i
picture's own display position. the probe reconstructs the display order from the
temporal_reference values: within a gop the pictures are sorted by temporal_reference.

usage: gop_tc_probe <file.m2v>
*/
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PICS 65536
#define MAX_GOPS 8192

typedef struct
{
	int32_t i_don;      /* position in decode order */
	int32_t i_type;     /* 1 = I, 2 = P, 3 = B */
	int32_t i_tref;     /* temporal_reference from the picture header */
	int32_t i_repeat;   /* repeat_first_field from the picture coding extension */
} pic_t;

static uint8_t *read_file( const char *name, long *p_len )
{
	FILE *f = fopen( name, "rb" );
	uint8_t *p;
	long len;

	if( !f ) return NULL;
	fseek( f, 0, SEEK_END );
	len = ftell( f );
	fseek( f, 0, SEEK_SET );
	p = ( uint8_t * )malloc( len );
	if( p && fread( p, 1, len, f ) != ( size_t )len ) { free( p ); p = NULL; }
	fclose( f );
	*p_len = len;
	return p;
}

/* decode a gop header time code and return it packed as 6 bit fields */
static void decode_gop_tc( uint8_t *q, int32_t *pi_h, int32_t *pi_m, int32_t *pi_s, int32_t *pi_f, int32_t *pi_df )
{
	*pi_df = ( q[ 0 ] >> 7 ) & 1;
	*pi_h = ( q[ 0 ] >> 2 ) & 0x1f;
	*pi_m = ( ( q[ 0 ] & 3 ) << 4 ) | ( ( q[ 1 ] >> 4 ) & 0xf );
	*pi_s = ( ( q[ 1 ] & 7 ) << 3 ) | ( ( q[ 2 ] >> 5 ) & 7 );
	*pi_f = ( ( q[ 2 ] & 0x1f ) << 1 ) | ( ( q[ 3 ] >> 7 ) & 1 );
}

/* read repeat_first_field from the picture coding extension that follows a picture header.
   i_pic is the offset of the picture start code; the search starts right after the picture
   header and stops when the next picture or gop starts. */
static int32_t find_repeat_first_field( uint8_t *p, long len, long i_pic )
{
	long i;

	for( i = i_pic + 4; i + 9 < len && i - i_pic < 128; i++ )
	{
		if( p[ i ] == 0 && p[ i + 1 ] == 0 && p[ i + 2 ] == 1 )
		{
			if( p[ i + 3 ] == 0xb5 && ( ( p[ i + 4 ] >> 4 ) & 0xf ) == 8 )
			{
				/* picture coding extension: 4 extension id bits, 4x4 f_code bits, 2
				   intra_dc_precision, 2 picture structure, 1 top_field_first, 1
				   frame_pred_frame_dct, 1 concealment_motion_vectors, 1 q_scale_type, 1
				   intra_vlc_format, 1 alternate_scan, then repeat_first_field at bit 30 */
				int32_t i_bit = 4 + 16 + 2 + 2 + 1 + 1 + 1 + 1 + 1 + 1;
				return ( p[ i + 4 + ( i_bit >> 3 ) ] >> ( 7 - ( i_bit & 7 ) ) ) & 1;
			}
			if( p[ i + 3 ] == 0x00 || p[ i + 3 ] == 0xb8 )
			{
				break; /* next picture or gop, no extension found */
			}
		}
	}
	return 0;
}

int main( int32_t argc, char **argv )
{
	uint8_t *p;
	long len, i;
	pic_t pics[ MAX_PICS ];
	int32_t num_pics = 0;
	int32_t gop_first_pic[ MAX_GOPS ]; /* index into pics of the gop's first picture in decode order */
	int32_t gop_tc[ MAX_GOPS ][ 5 ]; /* h, m, s, f, drop */
	int32_t num_gops = 0;

	if( argc < 2 ) { fprintf( stderr, "usage: %s <file.m2v>\n", argv[ 0 ] ); return 1; }
	p = read_file( argv[ 1 ], &len );
	if( !p ) { fprintf( stderr, "cannot read %s\n", argv[ 1 ] ); return 1; }

	for( i = 0; i + 4 < len; i++ )
	{
		if( p[ i ] != 0 || p[ i + 1 ] != 0 || p[ i + 2 ] != 1 ) continue;

		if( p[ i + 3 ] == 0xb8 && i + 8 < len ) /* group of pictures header */
		{
			uint8_t *q = &p[ i + 4 ];
			if( num_gops >= MAX_GOPS ) break;
			decode_gop_tc( q, &gop_tc[ num_gops ][ 0 ], &gop_tc[ num_gops ][ 1 ], &gop_tc[ num_gops ][ 2 ], &gop_tc[ num_gops ][ 3 ], &gop_tc[ num_gops ][ 4 ] );
			gop_first_pic[ num_gops ] = num_pics;
			num_gops++;
		}
		else if( p[ i + 3 ] == 0x00 && i + 6 < len ) /* picture header */
		{
			uint8_t *q = &p[ i + 4 ];
			if( num_pics < MAX_PICS )
			{
				pics[ num_pics ].i_don = num_pics;
				pics[ num_pics ].i_tref = ( q[ 0 ] << 2 ) | ( ( q[ 1 ] >> 6 ) & 3 );
				pics[ num_pics ].i_type = ( q[ 1 ] >> 3 ) & 7;
				pics[ num_pics ].i_repeat = find_repeat_first_field( p, len, i );
				num_pics++;
			}
		}
	}

	/* walk the gops in display order. the field counter counts displayed fields from the
	   first input picture, so a gop whose first displayed picture starts after n displayed
	   fields gets time code n / 2 */
	{
		int32_t i_gop, display_fields = 0;
		for( i_gop = 0; i_gop < num_gops; i_gop++ )
		{
			int32_t i_begin = gop_first_pic[ i_gop ];
			int32_t i_end = ( i_gop + 1 < num_gops ) ? gop_first_pic[ i_gop + 1 ] : num_pics;
			int32_t i_pic, i_slot, gop_fields = 0;

			printf( "GOP #%02d tc=%02d:%02d:%02d%s%02d ( %d displayed fields into the stream )\n",
				i_gop, gop_tc[ i_gop ][ 0 ], gop_tc[ i_gop ][ 1 ], gop_tc[ i_gop ][ 2 ],
				gop_tc[ i_gop ][ 4 ] ? ";" : ":", gop_tc[ i_gop ][ 3 ], display_fields );

			/* print the pictures in display order: sort the gop's pictures by
			   temporal_reference, which is their display offset inside the gop */
			for( i_slot = 0; i_slot < i_end - i_begin; i_slot++ )
			{
				int32_t i_best = -1;
				for( i_pic = i_begin; i_pic < i_end; i_pic++ )
				{
					if( pics[ i_pic ].i_tref == i_slot && pics[ i_pic ].i_don >= 0 )
					{
						i_best = i_pic;
						break;
					}
				}
				if( i_best < 0 )
				{
					continue;
				}
				printf( "   picture don=%2d type=%c temporal_reference=%2d display_field=%d%s%s\n",
					pics[ i_best ].i_don, pics[ i_best ].i_type == 1 ? 'I' : pics[ i_best ].i_type == 2 ? 'P' : 'B',
					i_slot, display_fields + gop_fields,
					pics[ i_best ].i_repeat ? " (+1 repeated field)" : "",
					( i_slot == 0 ) ? "  <- first displayed picture of the gop" : "" );
				pics[ i_best ].i_don = -1; /* mark as printed */
				gop_fields += pics[ i_best ].i_repeat ? 3 : 2;
			}
			display_fields += gop_fields;
		}
	}

	free( p );
	return 0;
}
