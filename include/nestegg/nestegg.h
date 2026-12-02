/*
 * Copyright © 2010 Mozilla Foundation
 *
 * This program is made available under an ISC-style license.  See the
 * accompanying file LICENSE for details.
 */
#if !defined(NESTEGG_671cac2a_365d_ed69_d7a3_4491d3538d79)
#define NESTEGG_671cac2a_365d_ed69_d7a3_4491d3538d79

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__cplusplus)
extern "C" {
#endif

/** @mainpage

    @section intro Introduction

    This is the documentation for the <tt>libnestegg</tt> C API.
    <tt>libnestegg</tt> is a demultiplexing library for <a
    href="http://www.webmproject.org/code/specs/container/">WebM</a>
    media files.

    @section example Example code

    @code
    nestegg * demux_ctx;
    nestegg_init(&demux_ctx, io, NULL, -1);

    nestegg_packet * pkt;
    while ((r = nestegg_read_packet(demux_ctx, &pkt)) > 0) {
      unsigned int track;

      nestegg_packet_track(pkt, &track);

      // This example decodes the first track only.
      if (track == 0) {
        unsigned int chunk, chunks;

        nestegg_packet_count(pkt, &chunks);

        // Decode each chunk of data.
        for (chunk = 0; chunk < chunks; ++chunk) {
          unsigned char * data;
          size_t data_size;

          nestegg_packet_data(pkt, chunk, &data, &data_size);

          example_codec_decode(codec_ctx, data, data_size);
        }
      }

      nestegg_free_packet(pkt);
    }

    nestegg_destroy(demux_ctx);
    @endcode
*/


/** @file
    The <tt>libnestegg</tt> C API. */

#define NESTEGG_TRACK_VIDEO   0       /**< Track is of type video. */
#define NESTEGG_TRACK_AUDIO   1       /**< Track is of type audio. */
#define NESTEGG_TRACK_UNKNOWN INT_MAX /**< Track is of type unknown. */

#define NESTEGG_CODEC_VP8     0       /**< Track uses Google On2 VP8 codec. */
#define NESTEGG_CODEC_VORBIS  1       /**< Track uses Xiph Vorbis codec. */
#define NESTEGG_CODEC_VP9     2       /**< Track uses Google On2 VP9 codec. */
#define NESTEGG_CODEC_OPUS    3       /**< Track uses Xiph Opus codec. */
#define NESTEGG_CODEC_AV1     4       /**< Track uses AOMedia AV1 codec. */
#define NESTEGG_CODEC_AVC     5       /**< Track uses H.264/AVC codec. */
#define NESTEGG_CODEC_HEVC    6       /**< Track uses H.265/HEVC codec. */
#define NESTEGG_CODEC_AAC     7       /**< Track uses AAC codec. */
#define NESTEGG_CODEC_FLAC    8       /**< Track uses FLAC codec. */
#define NESTEGG_CODEC_MP3     9       /**< Track uses MP3 codec */
#define NESTEGG_CODEC_PCM     10      /**< Track uses PCM codec. */
#define NESTEGG_CODEC_UNKNOWN INT_MAX /**< Track uses unknown codec. */

#define NESTEGG_VIDEO_MONO              0 /**< Track is mono video. */
#define NESTEGG_VIDEO_STEREO_LEFT_RIGHT 1 /**< Track is side-by-side stereo video.  Left first. */
#define NESTEGG_VIDEO_STEREO_BOTTOM_TOP 2 /**< Track is top-bottom stereo video.  Right first. */
#define NESTEGG_VIDEO_STEREO_TOP_BOTTOM 3 /**< Track is top-bottom stereo video.  Left first. */
#define NESTEGG_VIDEO_STEREO_RIGHT_LEFT 11 /**< Track is side-by-side stereo video.  Right first. */

#define NESTEGG_VIDEO_PROJECTION_RECTANGULAR     0 /**< Track uses rectangular projection type. */
#define NESTEGG_VIDEO_PROJECTION_EQUIRECTANGULAR 1 /**< Track uses equirectangular projection type. */
#define NESTEGG_VIDEO_PROJECTION_CUBEMAP         2 /**< Track uses cubemap projection type. */
#define NESTEGG_VIDEO_PROJECTION_MESH            3 /**< Track uses mesh projection type. */

#define NESTEGG_SEEK_SET 0 /**< Seek offset relative to beginning of stream. */
#define NESTEGG_SEEK_CUR 1 /**< Seek offset relative to current position in stream. */
#define NESTEGG_SEEK_END 2 /**< Seek offset relative to end of stream. */

#define NESTEGG_LOG_DEBUG    1     /**< Debug level log message. */
#define NESTEGG_LOG_INFO     10    /**< Informational level log message. */
#define NESTEGG_LOG_WARNING  100   /**< Warning level log message. */
#define NESTEGG_LOG_ERROR    1000  /**< Error level log message. */
#define NESTEGG_LOG_CRITICAL 10000 /**< Critical level log message. */

#define NESTEGG_ENCODING_COMPRESSION 0 /**< Content encoding type is compression. */
#define NESTEGG_ENCODING_ENCRYPTION  1 /**< Content encoding type is encryption. */

#define NESTEGG_PACKET_HAS_SIGNAL_BYTE_FALSE         0 /**< Packet does not have signal byte */
#define NESTEGG_PACKET_HAS_SIGNAL_BYTE_UNENCRYPTED   1 /**< Packet has signal byte and is unencrypted */
#define NESTEGG_PACKET_HAS_SIGNAL_BYTE_ENCRYPTED     2 /**< Packet has signal byte and is encrypted */
#define NESTEGG_PACKET_HAS_SIGNAL_BYTE_PARTITIONED   4 /**< Packet has signal byte and is partitioned */

#define NESTEGG_PACKET_HAS_KEYFRAME_FALSE   0 /**< Packet contains only keyframes. */
#define NESTEGG_PACKET_HAS_KEYFRAME_TRUE    1 /**< Packet does not contain any keyframes */
#define NESTEGG_PACKET_HAS_KEYFRAME_UNKNOWN 2 /**< Packet may or may not contain keyframes */

typedef struct nestegg nestegg;               /**< Opaque handle referencing the stream state. */
typedef struct nestegg_packet nestegg_packet; /**< Opaque handle referencing a packet of data. */

/** User supplied IO context.
    Callers must supply #read, #seek, and #tell.
    Reads are served through an internal buffer, reducing callback
    overhead.  #read permits short reads, returning the number of bytes
    actually read. */
typedef struct {
  /** User supplied read callback.  Short reads are permitted.
      @param buffer   Buffer to read data into.
      @param length   Maximum number of bytes to read.
      @param userdata The #userdata supplied by the user.
      @returns Number of bytes read.
      @retval  0 End of stream.
      @retval -1 Error. */
  int64_t (* read)(void * buffer, size_t length, void * userdata);

  /** User supplied seek callback.
      @param offset   Offset within the stream to seek to.
      @param whence   Seek direction.  One of #NESTEGG_SEEK_SET,
                      #NESTEGG_SEEK_CUR, or #NESTEGG_SEEK_END.
      @param userdata The #userdata supplied by the user.
      @retval  0 Seek succeeded.
      @retval -1 Error. */
  int (* seek)(int64_t offset, int whence, void * userdata);

  /** User supplied tell callback.
      @param userdata The #userdata supplied by the user.
      @returns Current position within the stream.
      @retval -1 Error. */
  int64_t (* tell)(void * userdata);

  /** User supplied pointer to be passed to the IO callbacks. */
  void * userdata;
} nestegg_io;

/** Parameters specific to a video track. */
typedef struct {
  unsigned int stereo_mode;    /**< Video mode.  One of #NESTEGG_VIDEO_MONO,
                                    #NESTEGG_VIDEO_STEREO_LEFT_RIGHT,
                                    #NESTEGG_VIDEO_STEREO_BOTTOM_TOP, or
                                    #NESTEGG_VIDEO_STEREO_TOP_BOTTOM. */
  unsigned int width;          /**< Width of the video frame in pixels. */
  unsigned int height;         /**< Height of the video frame in pixels. */
  unsigned int display_width;  /**< Display width of the video frame in pixels. */
  unsigned int display_height; /**< Display height of the video frame in pixels. */
  unsigned int crop_bottom;    /**< Pixels to crop from the bottom of the frame. */
  unsigned int crop_top;       /**< Pixels to crop from the top of the frame. */
  unsigned int crop_left;      /**< Pixels to crop from the left of the frame. */
  unsigned int crop_right;     /**< Pixels to crop from the right of the frame. */
  unsigned int alpha_mode;     /**< 1 if an additional opacity stream is available, otherwise 0. */
  unsigned int matrix_coefficients;      /**< See Table 4 of ISO/IEC 23001-8:2016. */
  unsigned int range;                    /**< Clipping of color ranges. */
  unsigned int transfer_characteristics; /**< See Table 3 of ISO/IEC 23091-4. */
  unsigned int primaries;                /**< See Table 2 of ISO/IEC 23091-4. */
  double primary_r_chromacity_x;         /**< Red X chromaticity coordinate per CIE 1931.
                                              NaN means element not present. */
  double primary_r_chromacity_y;         /**< Red Y chromaticity coordinate per CIE 1931.
                                              NaN means element not present. */
  double primary_g_chromacity_x;         /**< Green X chromaticity coordinate per CIE 1931.
                                              NaN means element not present. */
  double primary_g_chromacity_y;         /**< Green Y chromaticity coordinate per CIE 1931.
                                              NaN means element not present. */
  double primary_b_chromacity_x;         /**< Blue X chromaticity coordinate per CIE 1931.
                                              NaN means element not present. */
  double primary_b_chromacity_y;         /**< Blue Y chromaticity coordinate per CIE 1931.
                                              NaN means element not present. */
  double white_point_chromaticity_x;     /**< White X chromaticity coordinate per CIE 1931.
                                              NaN means element not present. */
  double white_point_chromaticity_y;     /**< White Y chromaticity coordinate per CIE 1931.
                                              NaN means element not present. */
  double luminance_max;                  /**< Maximum luminance in cd/m2.
                                              NaN means element not present. */
  double luminance_min;                  /**< Minimum luminance in cd/m2.
                                              NaN means element not present. */
  unsigned int max_cll;                  /**< Maximum Content Light Level in cd/m2.
                                              0 means element not present. */
  unsigned int max_fall;                 /**< Maximum Frame-Average Light Level in cd/m2.
                                              0 means element not present. */
  unsigned int projection_type;          /**< Projection type.  One of #NESTEGG_VIDEO_PROJECTION_RECTANGULAR,
                                              #NESTEGG_VIDEO_PROJECTION_EQUIRECTANGULAR,
                                              #NESTEGG_VIDEO_PROJECTION_CUBEMAP, or
                                              #NESTEGG_VIDEO_PROJECTION_MESH. */
  double projection_pose_yaw;            /**< Specifies a yaw rotation to the projection.
                                              Value represents a clockwise rotation, in degrees, around the up vector. */
  double projection_pose_pitch;          /**< Specifies a pitch rotation to the projection.
                                              Value represents a counter-clockwise rotation, in degrees, around the right vector. */
  double projection_pose_roll;           /**< Specifies a roll rotation to the projection.
                                              Value represents a counter-clockwise rotation, in degrees, around the forward vector. */
} nestegg_video_params;

/** Parameters specific to an audio track. */
typedef struct {
  double rate;           /**< Sampling rate in Hz. */
  unsigned int channels; /**< Number of audio channels. */
  unsigned int depth;    /**< Bits per sample. */
  uint64_t  codec_delay; /**< Nanoseconds that must be discarded from the start. */
  uint64_t  seek_preroll;/**< Nanoseconds that must be discarded after a seek. */
} nestegg_audio_params;

/** Logging callback function pointer. */
typedef void (* nestegg_log)(nestegg * context, unsigned int severity, char const * format, ...);

/** Initialize a nestegg context.  During initialization the parser will
    read forward in the stream processing all elements until the first
    block of media is reached.  All track metadata has been processed at this point.
    @param context  Storage for the new nestegg context.  @see nestegg_destroy
    @param io       User supplied IO context.
    @param callback Optional logging callback function pointer.  May be NULL.
    @param max_offset Optional maximum offset to be read. Set -1 to ignore.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_init(nestegg ** context, nestegg_io io, nestegg_log callback, int64_t max_offset);

/** Destroy a nestegg context and free associated memory.
    @param context #nestegg context to be freed.  @see nestegg_init */
void nestegg_destroy(nestegg * context);

/** Query the duration of the media stream in nanoseconds.
    @param context  Stream context initialized by #nestegg_init.
    @param duration Storage for the queried duration.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_duration(nestegg * context, uint64_t * duration);

/** Query the tstamp scale of the media stream in nanoseconds.
    @note Timestamps presented by nestegg have been scaled by this value
          before presentation to the caller.
    @param context Stream context initialized by #nestegg_init.
    @param scale   Storage for the queried scale factor.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_tstamp_scale(nestegg * context, uint64_t * scale);

/** Query the number of tracks in the media stream.
    @param context Stream context initialized by #nestegg_init.
    @param tracks  Storage for the queried track count.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_track_count(nestegg * context, unsigned int * tracks);

/** Query the start and end offset for a particular cluster.
    @param context     Stream context initialized by #nestegg_init.
    @param cluster_num Zero-based cluster number; order they appear in cues.
    @param max_offset  Optional maximum offset to be read. Set -1 to ignore.
    @param start_pos   Starting offset of the cluster. -1 means non-existant.
    @param end_pos     Starting offset of the cluster. -1 means non-existant or
                       final cluster.
    @param tstamp      Starting timestamp of the cluster.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_get_cue_point(nestegg * context, unsigned int cluster_num,
                          int64_t max_offset, int64_t * start_pos,
                          int64_t * end_pos, uint64_t * tstamp);

/** Seek to @a offset.  Stream will seek directly to offset.
    Must be used to seek to the start of a cluster; the parser will not be
    able to understand other offsets.
    @param context Stream context initialized by #nestegg_init.
    @param offset  Absolute offset in bytes.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_offset_seek(nestegg * context, uint64_t offset);

/** Seek @a track to @a tstamp.  Stream seek will terminate at the earliest
    key point in the stream at or before @a tstamp.  Other tracks in the
    stream will output packets with unspecified but nearby timestamps.
    @param context Stream context initialized by #nestegg_init.
    @param track   Zero based track number.
    @param tstamp  Absolute timestamp in nanoseconds.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_track_seek(nestegg * context, unsigned int track, uint64_t tstamp);

/** Query the type specified by @a track.
    @param context Stream context initialized by #nestegg_init.
    @param track   Zero based track number.
    @retval #NESTEGG_TRACK_VIDEO   Track type is video.
    @retval #NESTEGG_TRACK_AUDIO   Track type is audio.
    @retval #NESTEGG_TRACK_UNKNOWN Track type is unknown.
    @retval -1 Error. */
int nestegg_track_type(nestegg * context, unsigned int track);

/** Query the codec ID specified by @a track.
    @param context Stream context initialized by #nestegg_init.
    @param track   Zero based track number.
    @retval #NESTEGG_CODEC_VP8     Track codec is VP8.
    @retval #NESTEGG_CODEC_VP9     Track codec is VP9.
    @retval #NESTEGG_CODEC_AV1     Track codec is AV1.
    @retval #NESTEGG_CODEC_VORBIS  Track codec is Vorbis.
    @retval #NESTEGG_CODEC_OPUS    Track codec is Opus.
    @retval #NESTEGG_CODEC_UNKNOWN Track codec is unknown.
    @retval -1 Error. */
int nestegg_track_codec_id(nestegg * context, unsigned int track);

/** Query the number of codec initialization chunks for @a track.  Each
    chunk of data should be passed to the codec initialization functions in
    the order returned.
    @param context Stream context initialized by #nestegg_init.
    @param track   Zero based track number.
    @param count   Storage for the queried chunk count.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_track_codec_data_count(nestegg * context, unsigned int track,
                                   unsigned int * count);

/** Get a pointer to chunk number @a item of codec initialization data for
    @a track.
    @param context Stream context initialized by #nestegg_init.
    @param track   Zero based track number.
    @param item    Zero based chunk item number.
    @param data    Storage for the queried data pointer.
                   The data is owned by the #nestegg context.
    @param length  Storage for the queried data size.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_track_codec_data(nestegg * context, unsigned int track, unsigned int item,
                             unsigned char ** data, size_t * length);

/** Query the video parameters specified by @a track.
    @param context Stream context initialized by #nestegg_init.
    @param track   Zero based track number.
    @param params  Storage for the queried video parameters.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_track_video_params(nestegg * context, unsigned int track,
                               nestegg_video_params * params);

/** Query the audio parameters specified by @a track.
    @param context Stream context initialized by #nestegg_init.
    @param track   Zero based track number.
    @param params  Storage for the queried audio parameters.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_track_audio_params(nestegg * context, unsigned int track,
                               nestegg_audio_params * params);

/** Query the encoding status for @a track. If a track has multiple encodings
    the first will be returned.
    @param context Stream context initialized by #nestegg_init.
    @param track   Zero based track number.
    @retval #NESTEGG_ENCODING_COMPRESSION The track is compressed, but not encrypted.
    @retval #NESTEGG_ENCODING_ENCRYPTION The track is encrypted and compressed.
    @retval -1 Error. */
int nestegg_track_encoding(nestegg * context, unsigned int track);

/** Query the ContentEncKeyId for @a track. Will return an error if the track
    in not encrypted, or is not recognized.
    @param context                   Stream context initialized by #nestegg_init.
    @param track                     Zero based track number.
    @param content_enc_key_id        Storage for queried id. The content encryption key used.
                                     Owned by nestegg and will be freed separately.
    @param content_enc_key_id_length Length of the queried ContentEncKeyId in bytes.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_track_content_enc_key_id(nestegg * context, unsigned int track,
                                     unsigned char const ** content_enc_key_id,
                                     size_t * content_enc_key_id_length);

/** Query the default frame duration for @a track.  For a video track, this
    is typically the inverse of the video frame rate.
    @param context  Stream context initialized by #nestegg_init.
    @param track    Zero based track number.
    @param duration Storage for the default duration in nanoseconds.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_track_default_duration(nestegg * context, unsigned int track,
                                   uint64_t * duration);

/** Reset parser state to the last valid state before nestegg_read_packet failed.
    @param context Stream context initialized by #nestegg_init.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_read_reset(nestegg * context);

/** Read a packet of media data.  A packet consists of one or more chunks of
    data associated with a single track.  nestegg_read_packet should be
    called in a loop while the return value is 1 to drive the stream parser
    forward.  @see nestegg_free_packet
    @param context Context returned by #nestegg_init.
    @param packet  Storage for the returned nestegg_packet.
    @retval  1 Additional packets may be read in subsequent calls.
    @retval  0 End of stream.
    @retval -1 Error. */
int nestegg_read_packet(nestegg * context, nestegg_packet ** packet);

/** Read the last packet for a track without affecting current parser state.
    @param context  Stream context initialized by #nestegg_init.
    @param track    Zero based track number.
    @param packet   Storage for the returned nestegg_packet.
    @retval 0       Success.
    @retval -1      Error. */
int nestegg_read_last_packet(nestegg * context,
                             unsigned int track,
                             nestegg_packet ** packet);

/** Read total frame count for a track without affecting current parser state.\
    This MUST be called before any call to nestegg_read_packet!
    @param context    Stream context initialized by #nestegg_init.
    @param frames_out Storage for the returned total frames count.
    @retval 0         Success.
    @retval -1        Error. */
int nestegg_read_total_frames_count(nestegg * context, uint64_t * frames_out);

/** Destroy a nestegg_packet and free associated memory.
    @param packet #nestegg_packet to be freed. @see nestegg_read_packet */
void nestegg_free_packet(nestegg_packet * packet);

/** Query the keyframe status for a given packet.
    @param packet Packet initialized by #nestegg_read_packet.
    @retval #NESTEGG_PACKET_HAS_KEYFRAME_FALSE   Packet contains no keyframes.
    @retval #NESTEGG_PACKET_HAS_KEYFRAME_TRUE    Packet contains keyframes.
    @retval #NESTEGG_PACKET_HAS_KEYFRAME_UNKNOWN Unknown packet keyframe content.
    @retval -1 Error. */
int nestegg_packet_has_keyframe(nestegg_packet * packet);

/** Query the track number of @a packet.
    @param packet Packet initialized by #nestegg_read_packet.
    @param track  Storage for the queried zero based track index.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_packet_track(nestegg_packet * packet, unsigned int * track);

/** Query the timestamp in nanoseconds of @a packet.
    @param packet Packet initialized by #nestegg_read_packet.
    @param tstamp Storage for the queried timestamp in nanoseconds.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_packet_tstamp(nestegg_packet * packet, uint64_t * tstamp);

/** Query the duration in nanoseconds of @a packet.
    @param packet Packet initialized by #nestegg_read_packet.
    @param duration Storage for the queried duration in nanoseconds.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_packet_duration(nestegg_packet * packet, uint64_t * duration);

/** Query the number of data chunks contained in @a packet.
    @param packet Packet initialized by #nestegg_read_packet.
    @param count  Storage for the queried chunk count.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_packet_count(nestegg_packet * packet, unsigned int * count);

/** Get a pointer to chunk number @a item of packet data.
    @param packet  Packet initialized by #nestegg_read_packet.
    @param item    Zero based chunk item number.
    @param data    Storage for the queried data pointer.
                   The data is owned by the #nestegg_packet packet.
    @param length  Storage for the queried data size.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_packet_data(nestegg_packet * packet, unsigned int item,
                        unsigned char ** data, size_t * length);

/** Get a pointer to additional data with identifier @a id of additional packet
    data. If @a id isn't present in the packet, returns -1.
    @param packet  Packet initialized by #nestegg_read_packet.
    @param id      Codec specific identifer. For VP8, use 1 to get a VP8 encoded
                   frame containing an alpha channel in its Y plane.
    @param data    Storage for the queried data pointer.
                   The data is owned by the #nestegg_packet packet.
    @param length  Storage for the queried data size.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_packet_additional_data(nestegg_packet * packet, unsigned int id,
                                   unsigned char ** data, size_t * length);

/** Returns discard_padding for given packet
    @param packet  Packet initialized by #nestegg_read_packet.
    @param discard_padding pointer to store discard padding in.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_packet_discard_padding(nestegg_packet * packet,
                                   int64_t * discard_padding);

/** Query if a packet is encrypted.
    @param packet Packet initialized by #nestegg_read_packet.
    @retval  #NESTEGG_PACKET_HAS_SIGNAL_BYTE_FALSE No signal byte, encryption
             information not read from packet.
    @retval  #NESTEGG_PACKET_HAS_SIGNAL_BYTE_UNENCRYPTED Encrypted bit not
             set, encryption information not read from packet.
    @retval  #NESTEGG_PACKET_HAS_SIGNAL_BYTE_ENCRYPTED Encrypted bit set,
             encryption infomation read from packet.
    @retval  #NESTEGG_PACKET_HAS_SIGNAL_BYTE_PARTITIONED Partitioned bit set,
             encryption and parition information read from packet.
    @retval -1 Error.*/
int nestegg_packet_encryption(nestegg_packet * packet);

/** Query the IV for an encrypted packet. Expects a packet from an encrypted
    track, and will return error if given a packet that has no signal btye.
    @param packet Packet initialized by #nestegg_read_packet.
    @param iv     Storage for queried iv.
    @param length Length of returned iv, may be 0.
                  The data is owned by the #nestegg_packet packet.
    @retval  0 Success.
    @retval -1 Error.
  */
int nestegg_packet_iv(nestegg_packet * packet, unsigned char const ** iv,
                      size_t * length);

/** Query the packet for offsets.
@param packet            Packet initialized by #nestegg_read_packet.
@param partition_offsets Storage for queried offsets.
@param num_offsets       Length of returned offsets, may be 0.
The data is owned by the #nestegg_packet packet.
@retval  0 Success.
@retval -1 Error.
*/
int nestegg_packet_offsets(nestegg_packet * packet,
                           uint32_t const ** partition_offsets,
                           uint8_t * num_offsets);

/** Returns reference_block given packet
    @param packet          Packet initialized by #nestegg_read_packet.
    @param reference_block pointer to store reference block in.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_packet_reference_block(nestegg_packet * packet,
                                   int64_t * reference_block);

/** Query the logical stream position after a packet has been fully read.
    For SimpleBlock packets this is the end of the block; for BlockGroup
    packets this is the end of the entire group including any
    BlockDuration, ReferenceBlock, and BlockAdditions elements.
    @param packet     Packet initialized by #nestegg_read_packet.
    @param end_offset Storage for the queried offset.
    @retval  0 Success.
    @retval -1 Error. */
int nestegg_packet_end_offset(nestegg_packet * packet, int64_t * end_offset);

/** Query the presence of cues.
    @param context  Stream context initialized by #nestegg_init.
    @retval 0 The media has no cues.
    @retval 1 The media has cues. */
int nestegg_has_cues(nestegg * context);

/** Try to determine if the buffer looks like the beginning of a WebM file.
    @param buffer A buffer containing the beginning of a media file.
    @param length The size of the buffer.
    @retval 0 The file is not a WebM file.
    @retval 1 The file is a WebM file. */
int nestegg_sniff_webm(unsigned char const* buffer, size_t length);

/** Try to determine if the buffer looks like the beginning of a Mkv file.
    @param buffer A buffer containing the beginning of a media file.
    @param length The size of the buffer.
    @retval 0 The file is not a Mkv file.
    @retval 1 The file is a Mkv Mkv. */
int nestegg_sniff_mkv(unsigned char const * buffer, size_t length);

/** @name Equirectangular projection sampling
    @{

    These interfaces turn the projection metadata of a mono
    equirectangular track (RFC 9559 Projection with ProjectionType 1 and
    the version 0 equi ProjectionPrivate payload defined by the Google
    Spherical Video V2 equi binary layout) into normalized coordinates in
    the stored texture.  The same descriptor and mapping are used by the
    CPU sampling path and by the shader path (the shader evaluates the
    documented equivalent formulas from the descriptor fields).

    Coordinate conventions:
    - The caller direction is a world ray in the unrotated image frame:
      the forward component points at the middle of the unrotated image,
      the up component points at its top edge and the right component at
      its right edge.  The vector only defines a direction; it is
      normalized internally and must be finite and non-zero.
    - The returned @c u coordinate grows from the left edge of the stored
      raster to the right edge and @c v grows from the top stored row to
      the bottom row (raster / CPU origin, row zero is the first decoded
      row).  A shader using a bottom-left UV origin uses @c uv_gl =
      (u, 1 - v).
    - Coordinates are edge based: 0 and 1 are the rectangle edges; texel
      centers are at (i + 0.5) / N for a sampler that needs them.
    - With the full 360 degree horizontal range (both horizontal spherical
      crops zero) longitude is half-open: the seam direction at
      +/-180 degrees is returned as @c u = 0 and the sampler must wrap on
      the u axis so the two seam columns are neighbours.  When either
      horizontal side is cropped the crop window does not wrap and the two
      ends of the longitude seam are never treated as adjacent pixels.
    - At the exact poles longitude is degenerate; the implementation
      assigns the center column (@c u_full = 0.5) and @c v is exactly 0
      at the north (top) pole and 1 at the south (bottom) pole.
    - Coverage edges are closed: a ray exactly on a spherical crop edge is
      covered and maps to the corresponding crop rectangle edge;
      @c nestegg_projection_sample_result.boundary is set for such rays.
*/

/** Distinguishable result statuses for projection descriptor construction
    and sampling. */
typedef enum {
  NESTEGG_PROJECTION_OK = 0,                     /**< Success. */
  NESTEGG_PROJECTION_E_ARGUMENT = 1,            /**< NULL pointer, invalid vector or descriptor. */
  NESTEGG_PROJECTION_E_TRACK = 2,               /**< No such track or the track is not video. */
  NESTEGG_PROJECTION_E_UNSUPPORTED = 3,         /**< Layout outside mono equirectangular scope. */
  NESTEGG_PROJECTION_E_MISSING_PRIVATE = 4,     /**< Equirectangular track has no ProjectionPrivate. */
  NESTEGG_PROJECTION_E_INVALID_PRIVATE = 5,     /**< ProjectionPrivate payload is malformed. */
  NESTEGG_PROJECTION_E_INVALID_CROP = 6,         /**< Spherical or PixelCrop values violate constraints. */
  NESTEGG_PROJECTION_E_INVALID_METADATA = 7     /**< Pose or geometry metadata is unusable (e.g. non-finite). */
} nestegg_projection_result;

/** An independent, value-only projection description.  All fields are
    copied from track metadata by #nestegg_track_projection (or supplied
    to #nestegg_projection_init); the descriptor keeps working after the
    #nestegg context is destroyed or the reader seeks. */
typedef struct nestegg_projection {
  unsigned int magic;                  /**< Internal sanity marker, do not modify. */
  unsigned int projection_type;        /**< Always #NESTEGG_VIDEO_PROJECTION_EQUIRECTANGULAR. */
  double pose_yaw_deg;                 /**< PoseYaw in degrees; positive is clockwise about up. */
  double pose_pitch_deg;               /**< PosePitch in degrees; positive is CCW about right. */
  double pose_roll_deg;                /**< PoseRoll in degrees; positive is CCW about forward. */
  double spherical_crop_top;           /**< Top spherical crop fraction (0.32 ratio), [0,1). */
  double spherical_crop_bottom;        /**< Bottom spherical crop fraction, [0,1). */
  double spherical_crop_left;          /**< Left spherical crop fraction, [0,1). */
  double spherical_crop_right;        /**< Right spherical crop fraction, [0,1). */
  unsigned int width;                  /**< Stored frame width in pixels (PixelWidth). */
  unsigned int height;                /**< Stored frame height in pixels (PixelHeight). */
  unsigned int pixel_crop_top;        /**< Container PixelCropTop in pixels. */
  unsigned int pixel_crop_bottom;      /**< Container PixelCropBottom in pixels. */
  unsigned int pixel_crop_left;        /**< Container PixelCropLeft in pixels. */
  unsigned int pixel_crop_right;       /**< Container PixelCropRight in pixels. */
  unsigned int visible_x;              /**< Visible PixelCrop rectangle left edge, in pixels. */
  unsigned int visible_y;              /**< Visible PixelCrop rectangle top edge, in pixels. */
  unsigned int visible_width;          /**< Visible PixelCrop rectangle width in pixels. */
  unsigned int visible_height;         /**< Visible PixelCrop rectangle height in pixels. */
} nestegg_projection;

/** Result of mapping one world direction through a projection descriptor. */
typedef struct nestegg_projection_sample_result {
  double u;            /**< Normalized stored-texture column, 0 = left raster edge, 1 = right edge.
                            Valid for sampling when @c covered is non-zero; for an uncovered ray
                            it holds the extrapolated two-stage coordinate (may be outside [0,1]). */
  double v;            /**< Normalized stored-texture row, 0 = top stored row, 1 = bottom row. */
  int covered;         /**< Non-zero when the direction lies inside the material's spherical coverage. */
  int boundary;        /**< Non-zero when the direction lies on (or within rounding tolerance of) a
                            spherical crop edge. */
} nestegg_projection_sample_result;

/** Build a standalone projection descriptor for @a track.
    The track must be a mono video track using equirectangular projection
    (ProjectionType 1) with a valid version 0 equi ProjectionPrivate.
    Rectangular, cubemap and mesh tracks, stereo layouts and non-video
    tracks are rejected with distinct statuses.  The descriptor is a plain
    value copy: it remains valid after #nestegg_destroy or any seek.
    @param context  Stream context initialized by #nestegg_init.
    @param track    Zero based video track number.
    @param projection Storage for the descriptor; initialized on success.
    @retval #NESTEGG_PROJECTION_OK Success.
    @retval #NESTEGG_PROJECTION_E_ARGUMENT @a context or @a projection is NULL.
    @retval #NESTEGG_PROJECTION_E_TRACK The track does not exist or is not video.
    @retval #NESTEGG_PROJECTION_E_UNSUPPORTED The projection/layout is not mono equirectangular.
    @retval #NESTEGG_PROJECTION_E_MISSING_PRIVATE The equi track lacks ProjectionPrivate.
    @retval #NESTEGG_PROJECTION_E_INVALID_PRIVATE The ProjectionPrivate payload is malformed.
    @retval #NESTEGG_PROJECTION_E_INVALID_CROP The crop constraints are violated. */
int nestegg_track_projection(nestegg * context, unsigned int track,
                             nestegg_projection * projection);

/** Initialize a projection descriptor from explicit metadata.
    This is the same validation and decoding used by
    #nestegg_track_projection, and lets CPU/shader hosts construct the
    shared description without a demuxer.  @a private_data points at the
    raw ProjectionPrivate payload (the four zero version/flag bytes
    followed by four big-endian unsigned 0.32 top/bottom/left/right crop
    ratios; no EBML id or size).  @a width/@a height are the stored raster
    dimensions and the pixel crop arguments are the container PixelCrop
    values in pixels.
    @retval #NESTEGG_PROJECTION_OK Success.
    @retval #NESTEGG_PROJECTION_E_ARGUMENT @a projection is NULL or a dimension is zero.
    @retval #NESTEGG_PROJECTION_E_INVALID_PRIVATE Payload is NULL/empty, length is not 20, or the
            version/flag prefix is non-zero.
    @retval #NESTEGG_PROJECTION_E_INVALID_CROP A spherical pair sum is not strictly below 1 or a
            PixelCrop rectangle is empty/out of range.
    @retval #NESTEGG_PROJECTION_E_INVALID_METADATA A pose value is not finite. */
int nestegg_projection_init(nestegg_projection * projection,
                            unsigned int width, unsigned int height,
                            unsigned int pixel_crop_top,
                            unsigned int pixel_crop_bottom,
                            unsigned int pixel_crop_left,
                            unsigned int pixel_crop_right,
                            double pose_yaw_deg, double pose_pitch_deg,
                            double pose_roll_deg,
                            unsigned char const * private_data,
                            size_t private_length);

/** Map one world direction to stored texture sampling coordinates.
    @param projection Descriptor initialized by #nestegg_track_projection or
                      #nestegg_projection_init.
    @param right      Direction component toward the image right.
    @param up         Direction component toward the image top.
    @param forward    Direction component toward the image center.
    @param sample     Storage for the coordinates and coverage state.
    @retval #NESTEGG_PROJECTION_OK The mapping was computed; check @c sample->covered.
    @retval #NESTEGG_PROJECTION_E_ARGUMENT @a projection/@a sample is NULL or the vector is
            non-finite or all zero. */
int nestegg_projection_sample(nestegg_projection const * projection,
                               double right, double up, double forward,
                               nestegg_projection_sample_result * sample);

/** Array form of #nestegg_projection_sample: @a direction[0] is right,
    @a direction[1] is up and @a direction[2] is forward. */
int nestegg_projection_sample_direction(nestegg_projection const * projection,
                                         double const direction[3],
                                         nestegg_projection_sample_result * sample);
/** @} */

#if defined(__cplusplus)
}
#endif

#endif /* NESTEGG_671cac2a_365d_ed69_d7a3_4491d3538d79 */
