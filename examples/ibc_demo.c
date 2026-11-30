/*
 * Shared intra block copy entry point example.
 *
 * This is deliberately free of main(); task_support/fixed_consumer.c links it
 * and calls thor_ibc_example().  It exercises the production entry point on a
 * small, deterministic legal sample and verifies the copied planes.
 */
#include <string.h>
#include "ibc.h"

int thor_ibc_example(void)
{
  uint8_t y[32 * 16], u[16 * 8], v[16 * 8];
  uint8_t ay[32 * 16], au[16 * 8], av[16 * 8];
  uint8_t py[8 * 8], pu[4 * 4], pv[4 * 4];
  uint8_t *dst[3];
  ptrdiff_t dst_stride[3];
  const uint8_t *samples[3];
  ptrdiff_t stride[3];
  thor_ibc_plane planes[3];

  /* Deterministic luma/chroma texture in the committed left half. */
  for (int i = 0; i < 16; i++) {
    for (int j = 0; j < 32; j++) {
      y[i * 32 + j] = (uint8_t)((j * 7 + i * 5 + 3) & 0xff);
      ay[i * 32 + j] = (uint8_t)(j < 16);
    }
  }
  for (int i = 0; i < 8; i++) {
    for (int j = 0; j < 16; j++) {
      u[i * 16 + j] = (uint8_t)((j * 11 + i * 3 + 1) & 0xff);
      v[i * 16 + j] = (uint8_t)((j * 2 + i * 9 + 7) & 0xff);
      au[i * 16 + j] = (uint8_t)(j < 8);
      av[i * 16 + j] = (uint8_t)(j < 8);
    }
  }

  memset(py, 0xA5, sizeof(py));
  memset(pu, 0xA5, sizeof(pu));
  memset(pv, 0xA5, sizeof(pv));

  samples[0] = y; samples[1] = u; samples[2] = v;
  stride[0] = 32; stride[1] = 16; stride[2] = 16;
  planes[0].samples = samples[0];
  planes[0].available = ay;
  planes[0].stride = stride[0];
  planes[0].available_stride = 32;
  planes[0].width = 32;
  planes[0].height = 16;

  planes[1].samples = u;
  planes[1].available = au;
  planes[1].stride = 16;
  planes[1].available_stride = 16;
  planes[1].width = 16;
  planes[1].height = 8;

  planes[2].samples = v;
  planes[2].available = av;
  planes[2].stride = 16;
  planes[2].available_stride = 16;
  planes[2].width = 16;
  planes[2].height = 8;

  dst[0] = py; dst[1] = pu; dst[2] = pv;
  dst_stride[0] = 8; dst_stride[1] = 4; dst_stride[2] = 4;

  /* Copy the committed left half of an 8x8 luma block to its right half. */
  if (thor_ibc_predict8(planes, 8, 0, 8, 8, -8, 0, dst, dst_stride) != 0)
    return 1;

  for (int i = 0; i < 8; i++)
    for (int j = 0; j < 8; j++)
      if (py[i * 8 + j] != y[i * 32 + j])
        return 2;
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++) {
      if (pu[i * 4 + j] != u[i * 16 + j])
        return 3;
      if (pv[i * 4 + j] != v[i * 16 + j])
        return 4;
    }

  /* An overlapping source must be rejected without touching the output. */
  memset(py, 0x5A, sizeof(py));
  if (thor_ibc_predict8(planes, 8, 0, 8, 8, 0, 0, dst, dst_stride) == 0)
    return 5;
  for (int i = 0; i < (int)sizeof(py); i++)
    if (py[i] != 0x5A)
      return 6;

  return 0;
}
