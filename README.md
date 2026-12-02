PDMP3
=====

Public domain mp3 decoder

This project is a fork of the mp3 decoder written by Krister Lagerstrom as part of a master's thesis. This version implements a subset op the libmpg123 API which should be a 100% compatible replacement. If it's not that is considered a bug. In theory more libmpg123 compatible functions could be implemented quite easily.

Available functions for the streaming API are:

pdmp3_handle * pdmp3_new(const char *decoder,int *error);
void pdmp3_delete(pdmp3_handle * id);
int pdmp3_open_feed(pdmp3_handle * id);
int pdmp3_feed(pdmp3_handle * id,const unsigned char * in,size_t size);
int pdmp3_read(pdmp3_handle * id,unsigned char * outmemory,size_t outsize,size_t * done);
int pdmp3_decode(pdmp3_handle * id,const unsigned char * in,size_t insize,unsigned char * out,size_t outsize,size_t * done);
int pdmp3_getformat(pdmp3_handle * id,long * rate,int * channels,int * encoding);


TODO
----
  * cleanup,
  * switch to bitfields,
  * fix some of the horribly nested logic

>    License: My work is placed in the public domain. You may do whatever you wish with it, including using it for commercial applications.

The thesis and original code are available at:
 * https://sites.google.com/a/kmlager.com/www/projects

From the abstract:

>    Digital compression of audio data is important due to the bandwidth and storage limitations inherent in networks and computers. Algorithms based on perceptual coding are effective and have become feasible with faster computers. The ISO standard 11172-3 MPEG-1 layer III (a.k.a. MP3) is a perceptual codec that is presently very common for compression of CD quality music. An MP3 decoder has a complex structure and is computationally demanding.

>    The purpose of this master's thesis is to present a tutorial on the standard. We have analysed several algorithms suitable for implementing an MP3 decoder, their advantages and disadvantages with respect to speed, memory demands and implementation complexity. We have also designed and implemented a portable reference MP3 decoder in C.

If you are trying to implement an mp3 decoder and found the 11172-3 reference to be vague, the thesis is a a good read.

Some other good references are:
 * http://blog.bjrn.se/2008/10/lets-build-mp3-decoder.html
 * http://www.multiweb.cz/twoinches/mp3inside.htm
 * http://www.mp3-converter.com/mp3codec/
 * http://oreilly.com/catalog/9781565926615


---

## 损坏感知流式会话 `pdmp3_damage.h/.c`

在原 PDMP3 解码链（`pdmp3.c` 的 header/side-info 解析、Huffman、反量化、
重排、立体声、反混叠、IMDCT/重叠、QMF 子带合成）之上新增了一个逐字节
`known` 标记的流式会话，用于传输层只丢失部分主数据字节、但帧头和 side
information 仍完整的场景。核心策略是：**能解的 granule 照常解；某
granule/声道的声明范围碰到未知字节时，只取消该声道本次新谱（在反量化/
重排后的谱边界置零），随后原封不动地继续运行反混叠、IMDCT、重叠相加和
QMF，不清历史、不在 PCM 端补零或静音**。因此被取消的 granule 仍会输出
前一个 granule 留下的重叠尾音与滤波器记忆，声音连续。

### API（`pdmp3_damage.h`）

```c
pdmp3_damage_session *pdmp3_damage_new(void);
void                  pdmp3_damage_delete(pdmp3_damage_session *s);
int pdmp3_damage_feed(pdmp3_damage_session *s, const unsigned char *data,
                      const unsigned char *known, size_t bytes);
int pdmp3_damage_finish(pdmp3_damage_session *s);
int pdmp3_damage_getformat(const pdmp3_damage_session *s,
                           long *rate, unsigned *channels);
int pdmp3_damage_read(pdmp3_damage_session *s, int16_t *pcm, uint8_t *suppressed,
                      size_t frame_capacity, size_t *frames_done);
```

返回值：`OK=0`、`END=1`、`ERR=-1`、`NEED_MORE=-10`、`NO_SPACE=7`。
`frame_capacity`/`frames_done` 的单位是**完整采样帧**（一个采样时刻、每
声道一个 S16；立体声为 L/R 交错）。每个物理帧含两个 576 帧 granule，
即每个完整物理帧产出 1152 个采样帧。`suppressed[i]` 是第 `i` 个输出帧
所属源 granule 的取消掩码：bit0=L/单声道，bit1=R；它只表示“该 granule
哪些声道的**新谱**被取消”，**不表示该帧 PCM 或重叠/QMF 尾音为零**。读
取可以在任意采样处切开 granule，标记与 PCM 始终逐帧对齐。

### 标记与范围判定

- `feed` 原子复制压缩字节和逐字节 known（0/1）；`known==NULL` 表示全部
  可信；`bytes==0` 成功且不解引用 `data`。调用方之后改写输入缓冲区不
  影响会话。
- 逻辑字节带由“各物理帧主数据槽”拼接而成（不含帧头/CRC/side info）。
  设帧 `i` 之前累计主数据槽字节数为 `C`，其 `main_data_begin=m`，则该
  帧 part2_3 逻辑起点为位 `8*(C-m)`；随后按
  gr0L、gr0R、gr1L、gr1R（单声道只有两个）的 `part2_3_length` 连续
  划分范围。范围与任一未知字节相交即不可信；零位长字段不与任何字节
  相交。
- 不可信范围**绝不做 Huffman 解码**，按声明位长跳过以保证后续范围仍可
  定位；可信的长窗尺度因子组会在“Huffman 后缀损坏”时继续解析并保留。
- SCFSI 按四个长窗尺度因子组分别追踪来源：gr1 某组 `scfsi=1` 时复用
  gr0 同组；只有**被复用的那一组源位本身未知**才连带取消 gr1 该声道。
  gr0 仅 Huffman 后缀损坏不会毒化已知的尺度因子组。
- 未使用的 ancillary 字节损坏不影响任何掩码或声音。
- 联合立体声（`mode=joint_stereo` 且 `mode_extension!=0`，即启用 M/S
  或 intensity stereo）的 granule 中任一声道不可信，则在立体声重建前
  同时取消两边新谱（掩码 `0x3`）；普通立体声与 dual channel 各声道
  独立，单声道只有一路。

### 标记与 PCM 尾音的关系

取消新谱后，会话仍调用同一套生产级合成阶段：置零谱经过
`L3_Requantize`/`L3_Reorder`（零值仍算出零）→ `L3_Stereo` →
`L3_Antialias` → `L3_Hybrid_Synthesis`（IMDCT+窗+重叠相加，历史
`h_store[2][32][18]` 保留）→ `L3_Frequency_Inversion` →
`L3_Subband_Synthesis`（QMF 多相滤波历史 `q_vvec[2][1024]` 保留）。
因此被标记 granule 的 576 个输出帧通常仍有明显非零能量（前一 granule
IMDCT 第二半的重叠尾 + QMF 滤波器记忆）；连续多个 granule 取消后尾音
自然衰减，恢复可信 granule 后新谱重新进入连续链。测试
`tests/damage.c` 的 `synthesis/tail_continues`、
`synthesis/single_span_channel` 等用真实非零素材断言了抑制块的能量、
非零样本数、边界连续性以及与全可信生产解码的逐样本关系。

### 固定缓冲上限（与音频时长无关）

会话所有状态均为定长、会话持有，不保存整曲、不重新从头解码、不做
全文件缓冲：

| 存储 | 上限 | 说明 |
| --- | --- | --- |
| 压缩输入环 + 并行 known 环 | 各 `INBUF_SIZE=16384` 字节 | `feed` 在未消费字节超过 `16383` 时返回 `NO_SPACE` 且不复制；调用方分块或先 `read` 排空即可 |
| 逻辑磁带滑动窗口 | `DM_TAPE_POOL=4096` 字节 + 4096 known | 覆盖 9 位 `main_data_begin` 最大 511 字节 + MPEG-1 L3 最大主数据槽约 1404 字节 |
| 主数据储位并行 known | `2*1024` 字节 | 与原解码器 `g_main_data_vec[2*1024]` 槽对应 |
| 待交付队列 | `DM_Q_CAP=1152` 个采样帧 | 恰好一个物理帧（2×576） |
| 解码器句柄 | 固定 `pdmp3_handle`（约几十 KB） | 含输入环、储位、side info、`is[2][2][576]`、`out[2][576]` 及两级合成历史 |

两个会话各自拥有独立 `pdmp3_handle` 与全部历史；`tests/damage.c` 的
`streaming/interleaved_sessions` 交错驱动两个不同流并与各自独立运行
结果逐样本、逐掩码比对一致。

### EOF 与读取约定

- `finish()` 幂等，不添加填充帧；`finish` 后不再接受 `feed`。
- `getformat()` 在看到完整首个帧头前返回 `NEED_MORE`，之后返回
  `OK` 并给出固定采样率/声道；只窥探环上首 4 字节，不推进解码。
- `read` 在有输出时返回 `OK`（即使本次容量很大、已到达流末，终态也
  会延后到下一次空读返回）；队列空且尚无足够输入时返回 `NEED_MORE`；
  全部完整物理帧交付完毕后返回 `END`（`frames_done=0`）。
- `finish` 后若尾部是不足一个完整帧的残帧（或仅 1–3 个字节），在所有
  已完成 PCM 排空之后返回 `ERR`；半个末帧不会被伪装成正常结尾。
- `frame_capacity==0` 返回 `OK` 且 `*frames_done=0`，不推进；非零容量
  时 `pcm`/`suppressed` 均不可为 NULL。

### 构建与测试

```sh
bash task_support/run.sh baseline   # 原有单实例生产解码基线
bash task_support/run.sh target     # 编译生产源码 + tests/damage.c + examples/damage.c
```

`target` 会编译全部根目录 `*.c`（`main.c` 除外）与 `src/*.c`，链接
`task_support/driver.c tests/damage.c` 运行 14 个用例（`validity`、
`synthesis`、`streaming` 三组，共 5 万余条 `TASK_CHECK` 断言），并运行
`examples/damage.c .task-build/damage.wav` 实际写出 WAV、打印受影响
granule 掩码与恢复位置。`tests/damage.c` 包含 `task_support/check.h`，
通过 `task_cases`/`task_case_count` 注册，不定义 `main`。
`task_support/frame_fixture.h` 在原 `fixture_frame()` 之外新增了
`fx_build_sequence()` 磁带级构造器，可生成跨帧回指、非字节对齐范围、
SCFSI、长短窗/mixed、M/S/intensity/dual/mono、码率/padding/CRC 变化的
真实非零素材，并通过 `fx_map` 报告每个 span 的磁带位范围供测试独立
计算依赖。

全可信输入下，新会话的 PCM 与原生产链 `Read_Frame`+`Decode_L3`
（即旧 `pdmp3_read` 使用的同一链）逐样本完全一致（测试中 12 类配置
`diffs=0`）；旧公开符号 `pdmp3_new/delete/open_feed/feed/read/...` 与
普通单实例用法保持兼容，基线能量输出不变。为复用阶段函数，解码器
类型与阶段声明移到 `pdmp3_internal.h`，原 `L3_Hybrid_Synthesis`/
`L3_Subband_Synthesis` 的函数静态历史改为句柄字段 `h_store`/`q_vvec`，
使多个交错会话互不污染。实现、测试与例程仅使用 C 和 shell，不接声卡
或外部解码器。

> 沙箱提示：在受限沙箱中 `run.sh` 内部的裸 `mktemp` 可能因系统临时
> 目录不可写而失败；可用一个把 `mktemp` 指向 `$TMPDIR` 的 wrapper
> 前置到 `PATH` 后运行同一脚本，脚本本身与测试结论不受影响。
