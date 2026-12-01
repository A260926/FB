#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

#ifdef _MSC_VER
#ifdef COMPILING_DLL 
#define DLLEXPORT __declspec(dllexport)
#else
#define DLLEXPORT __declspec(dllimport)  
#endif
#else
#define DLLEXPORT
#endif

#define ATRAC9_CONFIG_DATA_SIZE 4

typedef struct {
	int channels;
	int channelConfigIndex;
	int samplingRate;
	int superframeSize;
	int framesInSuperframe;
	int frameSamples;
	int wlength;
	unsigned char configData[ATRAC9_CONFIG_DATA_SIZE];
} Atrac9CodecInfo;

DLLEXPORT void* Atrac9GetHandle(void);
DLLEXPORT void Atrac9ReleaseHandle(void* handle);

DLLEXPORT int Atrac9InitDecoder(void* handle, unsigned char *pConfigData);
DLLEXPORT int Atrac9Decode(void* handle, const unsigned char *pAtrac9Buffer, short *pPcmBuffer, int *pNBytesUsed);

DLLEXPORT int Atrac9GetCodecInfo(void* handle, Atrac9CodecInfo *pCodecInfo);

/* Compression-domain superframe regrouping.
   input_config/input describe a non-empty run of complete original superframes
   (input_bytes is an exact multiple of the configured SuperframeSize).
   target_superframe_index is 0..3 (1/2/4/8 frames per target superframe) and
   the total frame count must divide evenly. On success output receives the
   concatenated target superframe packets (each FrameBytes * frames bytes,
   tail zero padded), *output_bytes is the total, and output_config holds the
   shared config with only FrameBytes and SuperframeIndex changed.
   Returns 0 on success, non-zero on failure; on failure output,
   *output_bytes and output_config are left untouched. */
DLLEXPORT int Atrac9Repack(const unsigned char input_config[4],
                           const unsigned char *input, size_t input_bytes,
                           unsigned target_superframe_index,
                           unsigned char *output, size_t capacity,
                           size_t *output_bytes, unsigned char output_config[4]);

#ifdef __cplusplus
}
#endif
