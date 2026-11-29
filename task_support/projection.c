#define main original_dump_main
#include "../test/dump.c"
#undef main
#define main original_indexing_main
#include "../test/indexing.c"
#undef main

static void rectangular_source(void)
{
    FILE *file = fopen("test/media/projection.webm", "rb");
    assert(file);
    nestegg_io io = {stdio_read, stdio_seek, stdio_tell, file};
    nestegg *context = NULL;
    assert(nestegg_init(&context, io, NULL, -1) == 0);
    assert(nestegg_track_type(context, 0) == NESTEGG_TRACK_VIDEO);
    nestegg_video_params video = {0};
    assert(nestegg_track_video_params(context, 0, &video) == 0);
    assert(video.width == 638 && video.height == 480);
    assert(video.projection_type == 0 && video.projection_pose_roll == -90.0);
    printf("NESTEGG_RECTANGULAR_BASELINE raster=%ux%u projection=%u roll=%.0f\n",
        video.width, video.height, video.projection_type, video.projection_pose_roll);
    nestegg_destroy(context);
    fclose(file);
}

static void put_angle(struct buffer *buffer, uint32_t id, double value)
{
    uint64_t bits;
    assert(sizeof(bits) == sizeof(value));
    memcpy(&bits, &value, sizeof(bits));
    buffer_put_id(buffer, id);
    buffer_put_size(buffer, 8);
    buffer_put_be(buffer, bits, 8);
}

static void equirectangular_source(void)
{
    struct buffer file = {0}, segment = {0}, tracks = {0}, entry = {0};
    struct buffer video = {0}, projection = {0}, cluster = {0};
    buffer_put_uint(&entry, ID_TRACK_NUMBER, 1);
    buffer_put_uint(&entry, ID_TRACK_UID, 10);
    buffer_put_uint(&entry, ID_TRACK_TYPE, 1);
    buffer_put_string(&entry, ID_CODEC_ID, "V_VP8");
    buffer_put_uint(&video, 0xb0, 320);
    buffer_put_uint(&video, 0xba, 192);
    buffer_put_uint(&video, 0x54cc, 4);
    buffer_put_uint(&video, 0x54dd, 6);
    buffer_put_uint(&projection, 0x7671, 1);
    buffer_put_id(&projection, 0x7672);
    buffer_put_size(&projection, 20);
    buffer_put_be(&projection, 0, 4);
    buffer_put_be(&projection, 0x20000000, 4);
    buffer_put_be(&projection, 0x10000000, 4);
    buffer_put_be(&projection, 0x40000000, 4);
    buffer_put_be(&projection, 0x10000000, 4);
    put_angle(&projection, 0x7673, 33.0);
    put_angle(&projection, 0x7674, -12.0);
    put_angle(&projection, 0x7675, 18.0);
    buffer_put_master(&video, 0x7670, &projection);
    buffer_put_master(&entry, 0xe0, &video);
    buffer_put_master(&tracks, ID_TRACK_ENTRY, &entry);
    buffer_put_master(&segment, ID_TRACKS, &tracks);
    buffer_put_uint(&cluster, ID_TIMECODE, 0);
    put_simple_block(&cluster, 1, 0x80, 1);
    buffer_put_master(&segment, ID_CLUSTER, &cluster);
    put_ebml_header(&file);
    buffer_put_master(&file, ID_SEGMENT, &segment);

    struct buffer_io io;
    nestegg *context = NULL;
    assert(init_from_buffer(&context, &file, &io) == 0);
    nestegg_video_params params = {0};
    assert(nestegg_track_video_params(context, 0, &params) == 0);
    assert(params.width == 320 && params.height == 192);
    assert(params.crop_left == 4 && params.crop_right == 6);
    assert(params.projection_type == 1 && params.projection_pose_yaw == 33.0);
    assert(params.projection_pose_pitch == -12.0 && params.projection_pose_roll == 18.0);
    printf("NESTEGG_EQUIRECTANGULAR_BASELINE raster=%ux%u projection=%u yaw=%.0f pitch=%.0f roll=%.0f crop_left=%u\n",
        params.width, params.height, params.projection_type, params.projection_pose_yaw,
        params.projection_pose_pitch, params.projection_pose_roll, params.crop_left);
    nestegg_destroy(context);
    struct buffer *buffers[] = {&file, &segment, &tracks, &entry, &video, &projection, &cluster};
    for (size_t i = 0; i < sizeof(buffers) / sizeof(buffers[0]); ++i)
        buffer_destroy(buffers[i]);
}

int main(void)
{
    rectangular_source();
    equirectangular_source();
}
