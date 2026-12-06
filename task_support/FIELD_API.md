# 隔行双场平面解码入口（`dv_decode_fields`）

本目录在 libdv 原有整帧解码（`dv_decode_full_frame`，RGB / YUY2 / BGR0
行为保持不变）之外，新增一个直接把一帧 DV 写到**两套独立半高场平面视图**
的解码入口，供回采工作台把 DV 帧直接送入采集卡的双场输出缓冲。

## API（声明在 `libdv/dv.h`，实现在 `libdv/dv.c`）

```c
typedef struct dv_field_plane_s {
    uint8_t *data;      /* 调用方拥有的存储块基址（不可为 NULL） */
    size_t   offset;    /* 平面原点相对 data 的字节偏移（存储偏移） */
    size_t   capacity;  /* data 这块存储的总可用字节数（可用长度） */
    int      pitch;     /* 相邻场行之间的独立字节行距（>= 本行字节数） */
} dv_field_plane_t;

typedef struct dv_field_view_s {
    dv_field_plane_t y;  /* Y 平面  */
    dv_field_plane_t u;  /* Cb (U)  */
    dv_field_plane_t v;  /* Cr (V)  */
} dv_field_view_t;

int dv_field_grid_dimensions(const dv_decoder_t *dv, int field,
                             int *y_width, int *y_height,
                             int *c_width, int *c_height);

/* field_even = 显示行偶数行 (0,2,4,...)；field_odd = 奇数行 (1,3,5,...)。
 * 任一个 view 可为 NULL，表示只交付另一个场；但整帧所有 DIF 段 / 视频段 /
 * 宏块仍按原方式完整解析与 VLC 解码，不会按场丢弃半个压缩段。
 * 返回 0 成功；-1 参数/状态错误；-2 某个被请求的平面缺失、行距过小或容量
 * 不足。所有被请求的视图在写任何输出之前统一校验，失败时调用方缓冲不被
 * 修改（不会留下一场残图）。 */
int dv_decode_fields(dv_decoder_t *dv, const uint8_t *buffer,
                     const dv_field_view_t *field_even,
                     const dv_field_view_t *field_odd);
```

写入地址恒为：

```
data + offset + field_row * pitch + column
```

## 栅格映射规则（不做倍线 / 补帧 / 时间重排）

- 场号由**显示行奇偶**决定：帧显示行 `y` → 场 `y & 1`，场内行 `y >> 1`。
  - `field_even`（`DV_FIELD_EVEN_ROWS`）接收 0,2,4,… 行；
  - `field_odd` （`DV_FIELD_ODD_ROWS`） 接收 1,3,5,… 行。
- **NTSC 525/60 4:1:1**（720×480）：
  - 每场 Y 为 720×240；U/V 为 180×240（色度保持帧的全垂直采样率，随亮度
    一起按显示行奇偶拆场）。
  - 特别覆盖当前代码中最右侧块（`mb->x >= 704`，`dv_place_411_macroblock`
    的右缘 16×16 放置、`dv_mb411_right_YUY2` / `dv_mb411_right_rgb` 的
    8×8 色度块列拆分路径）：物理色度行 R=0..7 取编码色度列 0..3，
    R=8..15 取列 4..7。
- **PAL 625/50 IEC 4:2:0**（720×576）：
  - 每场 Y 为 720×288；帧色度栅格已是 360×288（亮度的一半），其偶数 /
    奇数色度行分别交付到两个场各自的 360×144 U/V 栅格，目标行在**色度
    坐标**内为 `yc >> 1`（`yc = mb->y/2 + 块内行`），不再对亮度/场坐标
    再套一次折半。
- U/V 顺序为标准 Y/U/V：`u = mb->b[5]`(Cb)，`v = mb->b[4]`(Cr)，
  与 YUY2 打包渲染器的 Cb/Cr 顺序一致。

采样值的 16bit 系数→8bit 映射（含 clamp、`add_ntsc_setup`、clamp 开关）
与既有 YUV 渲染器（`YUY2.c` 的 `ylut/uvlut`）完全一致，因此新入口的输出
等于把现有整帧输出按独立栅格取样。

## 测试与例子

```bash
# 原始基线（task_support/raster.c，N3030_BASELINE_OK）
bash task_support/baseline.sh

# 新功能全套：构建 libdv.a -> 准备奇偶色片段 -> 225 项断言 -> C 例子
bash task_support/field_test.sh
```

- `field_ref.h/.c`：对照 oracle——用现有 `dv_decode_full_frame(e_dv_color_yuv)`
  的 YUY2 整帧按独立栅格取样（NTSC Y/U/V 与全部 Y），并用公开低阶 API
  驱动既有 `dv_mb420_YV12()` 生成 PAL 4:2:0 平面整帧参考，再按奇偶行取样。
- `field_test.c`：
  - 随附合法片段 `fixtures/ntsc.dv`、`fixtures/pal.dv`；
  - 新增行奇偶色彩不同的小片段 `fixtures/parity_ntsc.dv`、
    `fixtures/parity_pal.dv`（由 `make_parity_clips.py` 用 ffmpeg 的
    dvvideo 编码生成，分别为 120000 / 144000 字节的单帧合法 DV；文件已
    随仓库提供，脚本仅在缺失时重新生成）；
  - 两种片段在“带 padding/offset 的独立行距布局”和“紧凑标准布局”下，
    两场所有平面与整帧参考**逐字节一致**；
  - 仅交付单场（even / odd）时整栅格仍与参考一致，且与双场调用中对应
    场完全相同；
  - 未写区域（前缀、行距 padding、尾部 slack）哨兵检查；
  - 采集卡形态：六个平面（两场 × Y/U/V）放进**同一个共享存储块**、各自
    偏移与独立行距，逐字节对照 + 保护间隙 / 行 padding 哨兵检查；
  - 校验失败的原子性（过小 U 面、行距过小、NULL 平面、两个 view 均 NULL、
    未 parse header、NULL buffer）及“失败时零写入”；
  - 奇偶片段的色彩语义断言（偶行亮黄/奇行藏青等）；
  - 原有 RGB 整帧 API 与基线条纹颜色断言的回归。
  - 成功标记：`N3031_FIELD_TEST_OK`。
- `field_example.c`：可同时运行整帧 YUY2 与双场 / 单场输出的 C 例子，
  打印每个平面的栅格大小、pitch/offset/capacity、四角取样、未写区域
  检查、与整帧参考的逐字节比对，以及过小色度面被拒绝（-2）且哨兵完好
  的演示。默认跑两个随附片段，也可传入任意 DV 路径：
  `.task-build/field_example [a.dv b.dv ...]`；成功标记
  `FIELD_EXAMPLE_OK`。

> 备注：本仓库自带的 libdv 编码器在 `task_support/build.sh` 的最小标量
> 配置（arm64、无 ARCH 宏、手写 config.h）下运行会崩溃，与本次解码入口
> 无关；因此奇偶色片段改用环境中可用的 ffmpeg DV 编码器生成，解码侧
> （本次改动）全部使用 `task_support/build.sh` 的标量库验证。
