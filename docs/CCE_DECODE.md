# FAAD2 CCE（Coupling Channel Element）解码支持说明

本目录的任务分支在浮点版 FAAD2（`libfaad.a`，`real_t == float`）中实现了
AAC-LC 裸流里的耦合声道元素（`ID_CCE = 0x2`，Table 4.4.8），使带独立时域
CCE 的普通 AAC-LC raw 音频可以通过既有的 `NeAACDecInit2` /
`NeAACDecDecode` / `NeAACDecDecode2` 正常播放。

## 1. 支持范围

严格限定在任务约定的子集内：

- 采样率 44.1 / 48 kHz，帧长 1024；对象类型 AAC-LC（ASC objectType=2）。
- 输出布局由 ASC 的 `channelConfiguration` 或 ASC 内的 PCE 固定为
  SCE/CPE 共 1–8 路；CCE **不增加公开声道数**。
- 每个 AU 至多两个 CCE；CCE tag 为 4 bit（0–15），同一 AU 内 tag 不得重复。
- 仅接受 `ind_sw_cce_flag = 1`、`cc_domain = 1`、`gain_element_sign = 0`；
  `gain_element_scale` 的四种取值（0/1/2/3）全部支持。
- CCE 自己的谱走普通反量化（`quant_to_spec`）、TNS（`tns_decode_frame`）
  和真实 filterbank（`ifilter_bank`），带**按 CCE tag 持续的 overlap
  缓冲与前窗形**；CCE 不分配、也不写入目标声道的 `time_out[]` /
  `fb_intermed[]` / `window_shape_prev[]`。
- 普通音频元素仍可使用 MS、intensity stereo 与 TNS（本实现不改动这些路径，
  回归流中包含 MS 与 TNS 素材）。
- 不扩展 SBR、PS、PNS、DRC、相关耦合或定点构建。

其它耦合形式、越界目标、重复身份等一律返回错误码并中止该帧，不再“无声
跳过”。新增错误码（接在标准 0–34 之后，消息见 `libfaad/error.c`）：

| 码值 | 宏（`libfaad/cce.h`） | 含义 |
| --- | --- | --- |
| 35 | `CCE_ERR_UNSUPPORTED` | 不支持的 CCE 形式（ind_sw/cc_domain/gain_sign） |
| 36 | `CCE_ERR_TARGET` | CCE 目标 `(类型, tag)` 在本 AU 未声明/未出现 |
| 37 | `CCE_ERR_DUP_AUDIO` | 同一 AU 内重复的 SCE/CPE 身份 `(类型, tag)` |
| 38 | `CCE_ERR_DUP_CCE_TAG` | 同一 AU 内重复的 CCE tag |
| 39 | `CCE_ERR_TOO_MANY_CCE` | 一个 AU 内超过两个 CCE |

错误帧不输出 PCM（`NeAACDecDecode` 返回 `NULL`，`NeAACDecFrameInfo.error`
为上述码），错误路径会清空 CCE 历史，后续好帧可继续解码。

## 2. 混合语义（实现与测试参照的同一套规则）

### 2.1 目标身份与顺序

- 每个普通 SCE/LFE 解码后按 `(is_cpe=0, element_instance_tag)` 注册；
  每个 CPE 按 `(is_cpe=1, tag)` 注册，并记录其合成 `time_out[]` 基址。
  `SCE0` 与 `CPE0` 是不同身份，按元素类型 + tag 查找，不按遇见序号猜测。
- CCE 可以出现在目标之前或之后；两个 CCE 也可以共同指向同一路。所有
  CCE 先完成自身重建并登记“耦合贡献”，等本 AU 的普通声道与 CCE 全部
  重建完，才在 `raw_data_block()` 末尾统一累加，随后才进入
  `output_to_PCM()` 格式转换。因此 AU 内元素顺序不影响结果。
- 每个 AU 的目标表与增益都从码流重新读取；CCE 跨 AU 换顺序、换目标时，
  其自身合成历史仍只由 tag 决定。

### 2.2 CPE 的 cc_l / cc_r 映射

| cc_l cc_r | 含义 | 贡献数 |
| --- | --- | --- |
| `10` | 只加 CPE 左路（基址 +0） | 1 |
| `01` | 只加 CPE 右路（基址 +1） | 1 |
| `00` | 左右共用同一份增益 | 1（同增益写两个声道） |
| `11` | 左右各有一份增益，按左、右顺序消费增益表 | 2 |

SCE/LFE 目标固定为 1 份贡献。多个 CCE / 多目标的贡献按码流中的目标顺序
依次累加。

### 2.3 增益表

增益表按码流目标顺序消费：**第一份贡献乘数恒为 1**（不读比特）；之后每份
贡献读一个 scalefactor Huffman 值 `t`（复用 `huffman_scale_factor()`），
令 `d = t - 60`，乘数为

```
gain = 2 ** ( -d * 2**gain_element_scale / 8 )
```

`gain_element_scale = 0..3` 分别对应指数步长 `1/8, 1/4, 1/2, 1`
（scale=3 时即 `2**(-d)`）。累加在库内部 `real_t`（float）域进行：

```
time_out[target_ch][i] += gain * cce_tag_state[tag].pcm[i]
```

随后原有的 float/16/24/32/double 输出转换路径不变（float 输出仍乘
`1/32768`）。

### 2.4 历史生命周期

- `struct cce_ctx`（`libfaad/cce.h`）挂在 `NeAACDecStruct.cce`，每个
  解码器实例独立；内含 16 个 tag 的 `overlap[1024]`、`pcm[1024]`、
  `prev_window_shape` 以及每 AU 的身份表/贡献表。
- 流中首次出现的 CCE tag 从零历史开始；已出现的 tag 在每个后续 AU 中
  随该 CCE 元素持续推进自己的 overlap 与前窗形（长窗/短窗切换由
  `ifilter_bank()` 按当前 `window_sequence` 处理，与普通声道完全一致）。
- `NeAACDecPostSeekReset()` 与再次调用 `NeAACDecInit2()` 都会清空全部
  CCE tag 历史；`NeAACDecClose()` 释放上下文。
- 两个解码器实例交错解码互不影响（状态按句柄持有）。

## 3. 代码结构

新增生产文件（CMake 的 `file(GLOB_RECURSE libfaad/*.c)` 会自动收录）：

- `libfaad/cce.h`：CCE 上下文、每-tag 状态、贡献结构与错误码、API 声明。
- `libfaad/cce.c`：上下文创建/释放/重置、每 AU 表管理、身份注册与
  `cce_apply_au()` 延迟累加。

修改的生产文件：

- `libfaad/syntax.c`：
  - 重写 `coupling_channel_element()`（原 `COUPLING_DEC` 下的跳比特桩已
    删除）：解析 CCE 头与目标表、校验受限形式、用
    `individual_channel_stream()` 解 CCE 谱、调用
    `reconstruct_cce_channel()` 重建、按公式读增益并登记贡献；
  - `raw_data_block()` 开头 `cce_begin_au()`，`ID_CCE` 直接进入实现，
    AU 末尾 `cce_apply_au()`；
  - `decode_sce_lfe()` / `decode_cpe()` 成功后注册 `(类型, tag, 合成基址)`。
- `libfaad/specrec.c` / `libfaad/specrec.h`：新增
  `reconstruct_cce_channel()`，复用 `quant_to_spec()` +
  `tns_decode_frame()` + `ifilter_bank()`，但写入 CCE tag 自己的缓冲与
  前窗形。
- `libfaad/structs.h`：`NeAACDecStruct` 增加 `struct cce_ctx *cce`。
- `libfaad/decoder.c`：Open 分配、Close 释放、Init2/PostSeekReset/错误
  出口重置 CCE 状态。
- `libfaad/error.h` / `libfaad/error.c`：错误码表扩到 40 并加入 5 条
  CCE 消息。

公开头文件 `include/neaacdec.h` 与公开 API 签名未改动。

## 4. 回归测试

测试全部用 C 编写，只用 CMake 构建出的 `libfaad.a`、C 编译器与 libm：

- `tests/cce_decode.c`：测试主体，**不写 main**；通过
  `task_support/check.h` 的 `task_cases[]` / `task_case_count` 向
  `task_support/driver.c` 注册 `gain`、`order`、`history` 三组共 11 个
  case，断言全部走 `TASK_CHECK`。
- `tests/cce_gen.c`：C 位流生成器（MSB  writer、scalefactor Huffman
  编码器（直接遍历库内 `codebook/hcb_sf.h` 树）、ASC/ PCE 构造、
  SCE/CPE/CCE 元素与长/短/TNS/MS 素材），由 `cce_decode.c` 包含。
- `tests/cce_harness.c`：`NeAACDecOpen/Init2/Decode/Decode2` 封装与
  float/16-bit 输出捕获、参照用 16 位转换，由 `cce_decode.c` 包含。

参照方法：把每份 CCE 的谱载荷原样编成一条独立的连续 SCE 流，用同一库
解码得到 CCE 声音参照；普通声道用“去掉 CCE 的对照流”解码；期望输出按
任务给定式子在 double 域叠加，再与 float 输出逐样本比较，容差
`2e-5*(1+|expected|)`；16 位输出则与“同一叠加结果经相同 clamp +
`lrintf` 转换”的参照比较（允许 ±1 LSB）。

覆盖矩阵（11 case，约 24 万次 `TASK_CHECK`）：

- gain：四种 `gain_element_scale` × 增益 2/0.5 的公式与 `11` 左右独立
  增益；`10/01/00/11` 四种 CPE 映射 + MS 目标 + 多增益表顺序；两个 CCE
  同源叠加到同一 SCE（含 coded gain 与未命中声道逐样本恒等）。
- order：CCE 在目标前/后；单一 CCE tag 跨 AU 在 SCE0/CPE-L/CPE-R 间
  切换；非零 tag 的 PCE 身份（SCE2/CPE5，且 CPE 先于 SCE 出现）；
  8 类错误（未声明 SCE/CPE 目标、重复音频身份、重复 CCE tag、第三个
  CCE、`ind_sw=0`/`cc_domain=0`/`gain_sign=1`）及错误后恢复。
- history：长窗→LONG_START→八短窗→LONG_STOP→长窗的 12 帧连续尾音
  （含两帧 TNS）；seek（`NeAACDecPostSeekReset`）与 `NeAACDecInit2`
  后用差分预言机验证 CCE 历史从零重建；两个实例交错解码（不同布局/tag/
  窗序列）；1/2/3/8 声道与 44.1/48 kHz 的声道数、字节消费、首帧抑制、
  Decode 与 Decode2 一致性、16 位入口，以及 8 声道 PCE 中 CCE 路由到
  第三个 CPE 左路。

### 运行方式

```sh
# 官方门禁：配置/构建 libfaad，编译并运行 tests/cce_decode.c（driver 提供 main），
# 校验三组 GROUP 行与 TARGET_COMPLETE，最后重建并运行 task_support/baseline.c
bash task_support/run.sh target

# 只展示普通解码基线与既有 fixture_cce 的返回值（实现后为 error=0）
bash task_support/run.sh baseline
```

`run.sh target` 成功时末尾应出现：

```
GROUP gain cases=3 checks=107188 COMPLETE
GROUP order cases=4 checks=35225 COMPLETE
GROUP history cases=4 checks=99131 COMPLETE
TARGET_COMPLETE cases=11
...
CCE_EXISTING error=0 samples=0
```

也可以手动编译测试（与 run.sh 同一命令）：

```sh
cmake -S . -B .task-build -DFAAD_BUILD_CLI=OFF -DBUILD_SHARED_LIBS=OFF
cmake --build .task-build --target faad -j2
cc -std=c99 -I. -Iinclude -I.task-build/include -Ilibfaad \
  tests/cce_decode.c task_support/aac_fixture.c task_support/driver.c \
  .task-build/libfaad.a -lm -o .task-build/target
.task-build/target
```

环境备注：在部分受限沙箱里 macOS 自带 `mktemp` 可能因默认临时目录不可写
而失败；`task_support/run.sh` 已在 `mktemp` 失败时回退到
`.task-build/tmp/` 下的日志文件，不影响任何编译与断言。

## 5. 验证状态

- `bash task_support/run.sh target` 退出码 0，三组与 `TARGET_COMPLETE`
   grep 契约全部满足；`bash task_support/run.sh baseline` 普通 8 帧
  单声道基线能量/Decode2 一致性不变，`fixture_cce` 由原来的
  `error=6（Channel coupling not yet implemented）` 变为 `error=0`。
- 测试以 `-Wall -Wextra` 编译无警告；测试二进制在
  `-fsanitize=address,undefined` 下运行全部 case 无报告。
- `libfaad/cce.c` 在 `-DFIXED_POINT`、`libfaad/syntax.c` 在
  `-DDRM_SUPPORT` 下均可单独编译（本任务不要求定点/DRM 的 CCE 行为）。
