
#include <stdint.h>
#ifdef _WIN32
	#ifndef _LIB
		#ifndef AVI_IMPORT
			#define AVI_DLL_DECL __declspec(dllexport)
		#else
			#define AVI_DLL_DECL __declspec(dllimport)
		#endif
	#else
		#define AVI_DLL_DECL
	#endif
#else
	#define AVI_DLL_DECL __attribute__ ((visibility ("default")))
#endif

typedef struct
{
	uint32_t biSize;
	uint32_t biWidth;
	uint32_t biHeight;
	uint16_t biPlanes;
	uint16_t biBitCount;
	uint32_t biCompression;
	uint32_t biSizeImage;
	uint32_t biXPelsPerMeter;
	uint32_t biYPelsPerMeter;
	uint32_t biClrUsed;
	uint32_t biClrImportant;

} avilib_BITMAPINFO;


typedef struct {

	uint16_t wFormatTag;
	uint16_t nChannels;
	uint32_t nSamplesPerSec;
	uint32_t nAvgBytesPerSec;
	uint16_t nBlockAlign;
	uint16_t wBitsPerSample;
	
} avilib_WAVEFORMATEX;

typedef enum { avilib_UnknownStreamtype, avilib_Video, avilib_Audio } avilib_streamtype_t;

// Return values / error codes of the field-aware entry points.
//   >= 0                 success (read interfaces: number of bytes written)
//   AVILIB_ERR_GENERIC   unspecific failure
//   AVILIB_ERR_ARG       bad argument (null pointer, bad field index, ...)
//   AVILIB_ERR_UNSUPPORTED mode/file does not offer the requested feature
//   AVILIB_ERR_CAPACITY  output buffer too small; magnitude is the required size
//   AVILIB_ERR_RANGE     index entry points outside its frame / file
#define AVILIB_OK             0
#define AVILIB_ERR_GENERIC   -1
#define AVILIB_ERR_ARG       -2
#define AVILIB_ERR_UNSUPPORTED -3
#define AVILIB_ERR_CAPACITY  -4
#define AVILIB_ERR_RANGE     -5

typedef void avireader_t;
AVI_DLL_DECL avireader_t *avireader_create();
AVI_DLL_DECL void avireader_destroy( avireader_t *p_context );
AVI_DLL_DECL int32_t avireader_open( avireader_t *p_context, const char *filename );
AVI_DLL_DECL int32_t avireader_close( avireader_t *p_context );
AVI_DLL_DECL int32_t avireader_read_frame( avireader_t *p_context, uint32_t idx, uint32_t stream, void *data );
// Reads a single field (field 0 or 1) of frame idx of a field-coded video
// stream. On success the number of bytes written is returned. If capacity is
// too small, -(required size) is returned and nothing is written. A plain
// (non 2-field) index reports AVILIB_ERR_UNSUPPORTED; a malformed cut point
// reports AVILIB_ERR_RANGE without touching *data.
AVI_DLL_DECL int32_t avireader_read_field( avireader_t *p_context, uint32_t idx, uint32_t stream, uint32_t field, void *data, uint32_t capacity );
// Non-zero when the given stream exposes OpenDML AVI_INDEX_2FIELD entries.
AVI_DLL_DECL int32_t avireader_is_field_stream( avireader_t *p_context, uint32_t stream, int32_t *is_field );
AVI_DLL_DECL int32_t avireader_get_size( avireader_t *p_context, int32_t *width, int32_t *height );
AVI_DLL_DECL int32_t avireader_get_vrate( avireader_t *p_context, double *rateHz );
AVI_DLL_DECL int32_t avireader_get_frame_count( avireader_t *p_context, uint32_t stream, uint32_t *count );
AVI_DLL_DECL int32_t avireader_get_codec( avireader_t *p_context, uint32_t stream, uint32_t *codec );
AVI_DLL_DECL int32_t avireader_get_alloc_size( avireader_t *p_context, uint32_t stream, uint32_t *size );
AVI_DLL_DECL int32_t avireader_get_stream_count( avireader_t *p_context, uint32_t *count );
AVI_DLL_DECL int32_t avireader_get_vformat( avireader_t *p_context, uint32_t stream, avilib_BITMAPINFO *bm_info );
AVI_DLL_DECL int32_t avireader_get_aformat( avireader_t *p_context, uint32_t stream, avilib_WAVEFORMATEX *a_info );
AVI_DLL_DECL int32_t avireader_get_stream_type( avireader_t *p_context, uint32_t stream, avilib_streamtype_t *type );


typedef void aviwriter_t;
AVI_DLL_DECL aviwriter_t *aviwriter_create();
AVI_DLL_DECL void aviwriter_destroy( aviwriter_t *p_context );
AVI_DLL_DECL int32_t aviwriter_open( aviwriter_t *p_context, const char *filename );
AVI_DLL_DECL int32_t aviwriter_close( aviwriter_t *p_context );
AVI_DLL_DECL int32_t aviwriter_write_frame( aviwriter_t *p_context, uint8_t stream_idx, void *data );
AVI_DLL_DECL int32_t aviwriter_write_chunk( aviwriter_t *p_context, uint8_t stream_idx, void *data, uint32_t len );
// Enables OpenDML AVI_INDEX_2FIELD two-field video mode before open.
// Field mode requires OpenDML output; the legacy single-field video writers
// are rejected on a field-mode stream once the file is open.
AVI_DLL_DECL int32_t aviwriter_set_field_mode( aviwriter_t *p_context, uint8_t stream_idx, int32_t enabled );
// Writes one interlaced frame as a single video chunk made of field 1's
// payload directly followed by field 2's payload. Padding is only appended
// after the whole chunk per RIFF rules, never between the fields. keyframe
// flags the whole frame; JPEG content is not parsed. The buffers only need to
// stay valid for the duration of the call.
AVI_DLL_DECL int32_t aviwriter_write_fields( aviwriter_t *p_context, uint8_t stream_idx, const void *field0, uint32_t len0, const void *field1, uint32_t len1, int32_t keyframe );
// Limits one RIFF/AVIX section to max_riff_size bytes (must be set before
// open). The default of 1 GiB is kept when this is never called. The limit
// is checked against headers, chunk even-byte padding and the closing index
// so a section is finished before it can overflow, and a field pair is never
// split across two AVIX sections.
AVI_DLL_DECL int32_t aviwriter_set_max_riff_size( aviwriter_t *p_context, uint32_t max_riff_size );
AVI_DLL_DECL int32_t aviwriter_set_video_props( aviwriter_t *p_context, uint8_t stream_idx, int32_t width, int32_t height, uint32_t codec, uint32_t framesize, double rateHz );
AVI_DLL_DECL int32_t aviwriter_set_audio_props( aviwriter_t *p_context, uint8_t stream_idx, int16_t format, int8_t channels, uint32_t samplesPerSecond, uint32_t avgBytesPerSecond, uint16_t bitsPerSample, uint16_t blockAlign );
AVI_DLL_DECL int32_t aviwriter_set_frame_count( aviwriter_t *p_context, uint8_t stream_idx, uint32_t count );
AVI_DLL_DECL int32_t aviwriter_openDML( aviwriter_t *p_context, int32_t openDML );


AVI_DLL_DECL void avilib_version( int32_t *p_maj, int32_t *p_min, int32_t *p_rev, const char **ppc_string );
