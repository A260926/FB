/* example/bc5_normal_preview.c

   Normal-map preview of a 2x2 grid of real BC5 blocks:
     - every block is decoded into preview-space directions with its own
       per-pixel tangent frames (bcdec_normal_preview.h)
     - the directions are written as RGB to bc5_normal_preview.ppm
     - the per-block vector-average length is written as grayscale to
       bc5_normal_preview_length.ppm (blocks whose directions cancel each
       other out show up dark)

   The frame, direction and status rows all carry padding on purpose, and
   the padding is filled with sentinels that are verified afterwards:
   padding is neither read as input normals (also not across block
   boundaries) nor overwritten in the output.

   Build: cc -std=c11 example/bc5_normal_preview.c -lm
*/

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define BCDEC_BC4BC5_PRECISE
#define BCDEC_IMPLEMENTATION
#include "../bcdec.h"
#define BCDEC_NORMAL_PREVIEW_IMPLEMENTATION
#include "../bcdec_normal_preview.h"

#define IMG_W 8
#define IMG_H 8
#define BLOCKS_X 2
#define BLOCKS_Y 2

/* row pitches in bytes, with deliberate padding */
#define FRAME_PITCH  (IMG_W * (int)sizeof(bcdec_np_frame) + 32)
#define DIR_PITCH    (IMG_W * 3 * (int)sizeof(float) + 16)
#define STATUS_PITCH (IMG_W + 8)

#define PAD_FRAME 0xFF    /* reads as NaN floats if it is ever used as a frame */
#define PAD_OUT   0xEE

static void encode_bc4(uint8_t* dst, int end0, int end1, const uint8_t* indices) {
    unsigned long long bits = 0;
    int i;
    dst[0] = (uint8_t)end0;
    dst[1] = (uint8_t)end1;
    for (i = 0; i < 16; ++i) {
        bits |= (unsigned long long)(indices[i] & 7u) << (3 * i);
    }
    for (i = 0; i < 6; ++i) {
        dst[2 + i] = (uint8_t)(bits & 0xFFu);
        bits >>= 8;
    }
}

static void encode_bc5(uint8_t* dst, int x0, int x1, const uint8_t* xidx,
                       int y0, int y1, const uint8_t* yidx) {
    encode_bc4(dst, x0, x1, xidx);
    encode_bc4(dst + 8, y0, y1, yidx);
}

static bcdec_np_frame* frame_at(unsigned char* base, int x, int y) {
    return (bcdec_np_frame*)(base + y * FRAME_PITCH) + x;
}

static unsigned char direction_byte(float v) {
    int b = (int)((v * 0.5f + 0.5f) * 255.0f + 0.5f);
    if (b < 0) b = 0;
    if (b > 255) b = 255;
    return (unsigned char)b;
}

static void write_directions_ppm(const char* path, const unsigned char* dirs) {
    FILE* fp = fopen(path, "wb");
    int x, y;
    assert(fp != NULL);
    fprintf(fp, "P6\n%d %d\n255\n", IMG_W, IMG_H);
    for (y = 0; y < IMG_H; ++y) {
        const float* row = (const float*)(dirs + y * DIR_PITCH);
        for (x = 0; x < IMG_W; ++x) {
            unsigned char rgb[3];
            rgb[0] = direction_byte(row[x * 3 + 0]);
            rgb[1] = direction_byte(row[x * 3 + 1]);
            rgb[2] = direction_byte(row[x * 3 + 2]);
            fwrite(rgb, 1, 3, fp);
        }
    }
    fclose(fp);
}

static void write_length_ppm(const char* path, const bcdec_np_block_info* infos) {
    FILE* fp = fopen(path, "wb");
    int x, y;
    assert(fp != NULL);
    fprintf(fp, "P5\n%d %d\n255\n", IMG_W, IMG_H);
    for (y = 0; y < IMG_H; ++y) {
        for (x = 0; x < IMG_W; ++x) {
            const bcdec_np_block_info* bi = &infos[(y / 4) * BLOCKS_X + (x / 4)];
            int v = (int)(bi->average_length * 255.0f + 0.5f);
            if (v < 0) v = 0;
            if (v > 255) v = 255;
            fputc(v, fp);
        }
    }
    fclose(fp);
}

int main(void) {
    static uint8_t blocks[BLOCKS_X * BLOCKS_Y][16];
    static _Alignas(16) unsigned char frames[IMG_H * FRAME_PITCH];
    static _Alignas(16) unsigned char dirs[IMG_H * DIR_PITCH];
    static unsigned char status[IMG_H * STATUS_PITCH];
    bcdec_np_block_info infos[BLOCKS_X * BLOCKS_Y];
    int bx, by, x, y, i;

    /* ---- 2x2 real compressed blocks (signed BC5) ---- */
    {
        /* top-left: wide sweep of tangent-space directions */
        static const uint8_t xidx[16] = { 0,1,2,3, 4,5,6,7, 0,2,4,6, 1,3,5,7 };
        static const uint8_t yidx[16] = { 0,2,4,6, 1,3,5,7, 7,5,3,1, 6,4,2,0 };
        encode_bc5(blocks[0], 127, -127, xidx, 127, -127, yidx);
    }
    {
        /* top-right: asymmetric endpoints */
        static const uint8_t xidx[16] = { 0,5,2,7, 3,1,6,4, 2,7,0,5, 4,6,1,3 };
        static const uint8_t yidx[16] = { 7,2,5,0, 4,6,1,3, 5,0,7,2, 3,1,6,4 };
        encode_bc5(blocks[1], 100, -60, xidx, 30, -100, yidx);
    }
    {
        /* bottom-left: nearly flat surface, dominant Z */
        static const uint8_t xidx[16] = { 2,3,4,5, 3,4,5,2, 4,5,2,3, 5,2,3,4 };
        static const uint8_t yidx[16] = { 5,4,3,2, 2,3,4,5, 3,2,5,4, 4,5,2,3 };
        encode_bc5(blocks[2], 40, -40, xidx, 40, -40, yidx);
    }
    {
        /* bottom-right: left half +X, right half -X -> directions cancel */
        static const uint8_t xidx[16] = { 0,0,1,1, 0,0,1,1, 0,0,1,1, 0,0,1,1 };
        static const uint8_t yidx[16] = { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 };
        encode_bc5(blocks[3], 127, -127, xidx, 0, 0, yidx);
    }

    /* ---- per-pixel tangent frames, rows padded with poison ---- */
    memset(frames, PAD_FRAME, sizeof(frames));
    memset(dirs, PAD_OUT, sizeof(dirs));
    memset(status, PAD_OUT, sizeof(status));

    for (y = 0; y < IMG_H; ++y) {
        for (x = 0; x < IMG_W; ++x) {
            bcdec_np_frame* f = frame_at(frames, x, y);
            int block = (y / 4) * BLOCKS_X + (x / 4);
            f->tangent[0] = 1.0f; f->tangent[1] = 0.0f; f->tangent[2] = 0.0f;
            f->handedness = 1.0f;
            switch (block) {
                case 0:     /* curved surface: per-pixel normals */
                    f->normal[0] = (x - 3.5f) * 0.15f;
                    f->normal[1] = (y - 3.5f) * 0.15f;
                    f->normal[2] = 1.0f;
                    break;
                case 1:     /* mirrored UVs */
                    f->normal[0] = 0.0f; f->normal[1] = 0.0f; f->normal[2] = 1.0f;
                    f->handedness = -1.0f;
                    break;
                case 2:     /* reversed tangent */
                    f->normal[0] = 0.0f; f->normal[1] = 0.0f; f->normal[2] = 1.0f;
                    f->tangent[0] = -1.0f;
                    break;
                default:    /* tangent frame rotated 90 degrees */
                    f->normal[0] = 0.0f; f->normal[1] = 0.0f; f->normal[2] = 1.0f;
                    f->tangent[0] = 0.0f; f->tangent[1] = 1.0f;
                    break;
            }
        }
    }

    /* ---- decode every block with its own frames ---- */
    for (by = 0; by < BLOCKS_Y; ++by) {
        for (bx = 0; bx < BLOCKS_X; ++bx) {
            int block = by * BLOCKS_X + bx;
            const bcdec_np_frame* fp = frame_at(frames, bx * 4, by * 4);
            float* dp = (float*)(dirs + (by * 4) * DIR_PITCH) + bx * 4 * 3;
            unsigned char* sp = status + (by * 4) * STATUS_PITCH + bx * 4;
            bcdec_bc5_normal_preview(blocks[block], dp, DIR_PITCH,
                                     fp, FRAME_PITCH,
                                     sp, STATUS_PITCH,
                                     &infos[block], 1 /* signed BC5 */);
        }
    }

    /* ---- padding is neither read as normals nor overwritten ---- */
    for (y = 0; y < IMG_H; ++y) {
        for (x = 0; x < IMG_W; ++x) {
            const float* d = (const float*)(dirs + y * DIR_PITCH) + x * 3;
            float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            /* every frame was valid; poisoned padding read as a normal
               would have flagged the pixel instead */
            assert(status[y * STATUS_PITCH + x] == BCDEC_NP_STATUS_OK);
            assert(fabsf(len - 1.0f) < 1e-3f);
        }
        for (x = IMG_W * 3 * (int)sizeof(float); x < DIR_PITCH; ++x) {
            assert(dirs[y * DIR_PITCH + x] == PAD_OUT);
        }
        for (x = IMG_W; x < STATUS_PITCH; ++x) {
            assert(status[y * STATUS_PITCH + x] == PAD_OUT);
        }
        for (x = IMG_W * (int)sizeof(bcdec_np_frame); x < FRAME_PITCH; ++x) {
            assert(frames[y * FRAME_PITCH + x] == PAD_FRAME);
        }
    }

    /* the cancelling block is flagged, the flat one is not */
    assert(infos[3].flags & BCDEC_NP_BLOCK_CANCELLED);
    assert(infos[3].average_length < 0.01f);
    assert(infos[2].average_length > 0.9f);
    for (i = 0; i < BLOCKS_X * BLOCKS_Y; ++i) {
        assert(infos[i].valid_count == 16);
    }

    write_directions_ppm("bc5_normal_preview.ppm", dirs);
    write_length_ppm("bc5_normal_preview_length.ppm", infos);

    for (i = 0; i < BLOCKS_X * BLOCKS_Y; ++i) {
        printf("block(%d,%d): valid=%d avg_len=%.3f dir=(%+.3f, %+.3f, %+.3f)%s\n",
               i % BLOCKS_X, i / BLOCKS_X, infos[i].valid_count,
               (double)infos[i].average_length,
               (double)infos[i].direction[0], (double)infos[i].direction[1],
               (double)infos[i].direction[2],
               (infos[i].flags & BCDEC_NP_BLOCK_CANCELLED) ? " [cancelled]" : "");
    }
    printf("bc5_normal_preview: 8x8 preview from 2x2 blocks, padding verified,\n"
           "  wrote bc5_normal_preview.ppm and bc5_normal_preview_length.ppm\n");
    return 0;
}
