# H.264 Frame Packing Arrangement (D.1.26) 读写与按呈现 POC 查询布局

本目录在 `h264bitstream` 之上新增了一套面向立体片源“场景中途由左右并排（type 3）
切到上下布局（type 4）、且存在 B 帧重排”问题的实现：

- `fpa_sei.h / fpa_sei.c`：按 **ITU-T H.264 (08/2024) D.1.26**
  `frame_packing_arrangement()` 语法的**类型化读写**（payloadType = 45）。
- `fpa_resolver.h / fpa_resolver.c`：以**呈现 POC** 为轴的 Arrangement ID
  状态机，处理周期值 0（仅当前画面）/ 1（跨帧持续）、取消、同 ID 替换、
  跨 ID 隔离、CVS 切换清场与已交付结论冻结。
- `task_support/fpa_demo.c`：独立字节向量 + 手算 I/P/B 场景 + 全部不变量的
  自测/演示程序（带断言，失败返回非 0）。
- `task_support/fpa_vectors.py`：用独立 Python 位打包器复核 C 编码器产出的
  字节向量。
- `task_support/fpa_file_probe.c`：遍历真实 Annex-B 文件、经 h264bitstream
  读出并打印 FPA 的示例工具。
- `task_support/fpa_check.sh`：严格警告编译并运行 `fpa_demo` 与 Python 复核，
  成功打印 `N3036_FPA_OK`。
- `task_support/run_all.sh`：依次运行题目自带的 `task_support/baseline.sh`
  （`N3036_BASELINE_OK`）与本特性套件（`N3036_FPA_OK`）。

题目自带的 `task_support/sei_probe.c` / `baseline.sh` 未改动其行为；
仅在 `h264_sei.h` 增加了一个常量
`SEI_TYPE_FRAME_PACKING_ARRANGEMENT 45`。库原有的 SEI 原始载荷路径
（`sei_t::data / payloadSize`，未知消息逐字节保留）完全沿用。

## 1. 为什么不能沿 NAL 顺序直接更新显示配置

B 帧重排时，访问单元的解码（NAL）顺序与解码器输出（呈现）顺序不同。
切点处的新布局 FPA 随某个 AU 到达（例如切点锚定 P 帧在解码顺序中很早被读到），
若在读 NAL 的瞬间就切换全局显示布局，显示端按递增 POC 消费时，切点前后
一两张画面就会配上错误（旧）布局。

本实现把“消息到达”与“状态生效”解耦：

1. 调用方在**完整访问单元**就绪时调用 `fpa_resolver_feed_au()`，提供
   `cvs_id`（coded video sequence 标识，如活动 SPS id 或调用方序列计数器）、
   `dec_poc`（该 AU 中解码图片的 POC，即 SEI 所附着的“当前画面”）、
   `pres_poc`（该画面的呈现 POC；逐行完整帧二者相等）以及从该 AU 的 SEI
   解析出的 typed FPA 消息。事件只进入暂存日志，不改变当前状态。
2. 显示端按**递增 POC** 调用 `fpa_resolver_present(cvs, pres_poc, &decision)`。
   只有呈现到携带消息的那个 POC 时，对应 Arrangement ID 的状态才改变；
   随后可用 `fpa_resolver_query_id()` 查某个 ID 在该 POC 的冻结结论，
   或直接使用 `present` 返回的显示决策（当前最新生效且仍活跃的 ID）。
3. 每个已交付 POC 的结论写入缓存并冻结：之后迟到的 feed、重复查询都不能
   改写它；`present` 对同一 POC 直接返回缓存。

模型只处理序列内 POC 唯一的完整逐行画面，不支持独立场图。

## 2. D.1.26 语法与类型化表示

`fpa_message_t` 保存全部 D.1.26 语法元素：

| 语法元素 | 位宽/编码 | 结构字段 | 说明 |
| --- | --- | --- | --- |
| `frame_packing_arrangement_id` | ue(v) | `arrangement_id` | Arrangement ID，状态按 ID 分别维护 |
| `frame_packing_arrangement_cancel_flag` | u(1) | `cancel_flag` | 1 = 取消该 ID 的排列，其后无排列字段 |
| `frame_packing_arrangement_type` | u(7) | `arrangement_type` | 3=左右并排 SBS，4=上下 TAB；0/1/2/5 等原样保存并分类为 OTHER |
| `quincunx_sampling_flag` | u(1) | `quincunx_sampling_flag` | 为 1 时采样网格字段不出现 |
| `content_interpretation_type` | u(6) | `content_interpretation_type` | 0 未指定；**1 = frame0 为左视**；**2 = frame0 为右视**（`fpa_left_view_is_frame0()` 归一为 1/0/-1） |
| `spatial_flipping_flag` / `frame0_flipped_flag` / `field_views_flag` / `current_frame_is_frame0_flag` / `frame0_self_contained_flag` / `frame1_self_contained_flag` | u(1)×6 | 同名字段 | 全部保存 |
| `frame0_grid_position_x/y`、`frame1_grid_position_x/y` | u(4)×4 | `frame*_grid_position_*` + `grid_present` | **条件适用**：仅当 `quincunx_sampling_flag==0 && arrangement_type!=5` 时存在 |
| `frame_packing_arrangement_reserved_byte` | u(8) | `reserved_byte` | 保留字节，编码写 0 |
| `frame_packing_arrangement_repetition_period` | ue(v) | `repetition_period` | **0=仅当前画面；1=可跨帧持续；其余值解析时如实保存，但 resolver 明确拒绝（`FPA_ERR_UNSUPPORTED_PERIOD`）且不入状态** |
| `frame_packing_arrangement_extension_flag` | u(1) | `extension_flag` | 扩展位原样保存；扩展载荷不在类型化模型内，需要时仍可走 `sei_t::data` 原始访问 |

载荷字节约定：编码出的 FPA payload 在语法位之后追加 `rbsp_stop_one_bit=1`
与对齐 0 位到字节边界（与 x264 `--frame-packing` 的实际输出逐字节一致，
见下节交叉验证）；SEI RBSP 末尾的 trailing bits 仍由 h264bitstream 的
`write_nal_unit()` 在所有 SEI 消息之后添加。

### 关键状态语义（与题目要求一一对应）

- **周期 0**：消息在其附着 POC 的 `present` 时置为该 ID 的一次性状态
  （`one_shot=1`）；推进到下一 POC 时该槽位失活。它替换掉的旧状态
  （例如更早的同 ID 周期 1 持续消息）**不会被恢复**。
- **周期 1**：置为该 ID 的持续状态，直到同一 ID 的后续消息替换或取消。
- **同 ID 后续消息生效后不得恢复此前持续消息**：每个 ID 只有一个当前槽位，
  新消息整体替换；周期 0 到期只是把槽位置空，不保留历史栈（自测 4c 与
  场景 POC 6→7 验证）。
- **取消按 ID 隔离**：取消 ID 1 只清空 ID 1 槽位；ID 0 的 SBS 持续不受影响
  （场景 POC 7 与自测 4b 验证）。
- **新序列切换清场**：任何 feed/present/query 携带与当前不同的 `cvs_id`
  时，`ensure_cvs()` 释放旧序列的事件、ID 槽位与 POC 缓存（自测 4d）；
  也可显式 `fpa_resolver_reset()`。
- **暂存发布不改已交付结论**：事件按 POC 索引暂存；`present` 只应用
  `release_poc == 当前 POC` 的事件；缓存条目冻结。已交付 POC 之后到达的
  同 POC 事件不会被应用（自测 4a），重复 `present/query` 返回缓存。

## 3. 独立字节向量（手算并经独立工具复核）

`fpa_demo.c` 中以常量锁定以下 payload（SEI type=45 的 `payloadSize`
字节，不含 SEI type/size 头与外层 RBSP trailing）：

| 向量 | 含义 | 字段要点 | 字节（hex） |
| --- | --- | --- | --- |
| `G` | **有网格**：ID0，SBS type3，`quinc=0`，interp=1（frame0=左），网格 (0,0,1,0)，period=1 | 50 语法位 + stop 对齐 | `81 81 1C 00 40 01 20` |
| `N` | **无网格**：ID1，TAB type4，`quinc=1`（四个网格字段按条件不出现），interp=2（frame0=右），period=0 | 34 语法位 | `40 90 87 00 A0` |
| `C` | **cancel**：ID1，cancel=1，无排列体 | 5 语法位 | `54` |
| `E3` | 场景用：ID1 TAB+网格 interp=2 period=1 | | `40 80 87 00 10 00 48` |
| `E4` | 场景用：ID1 SBS+网格 interp=1 period=0 | | `40 60 47 00 10 00 A0` |
| `BAD` | 负例：ID2 SBS period=2（resolver 必须拒绝） | | `60 60 47 00 10 00 68` |

每个向量都在 `fpa_demo` 中执行：编码结构体 → 与常量逐字节比较 →
解码常量 → 与结构体逐字段相等 → 再编码仍等于常量。`fpa_vectors.py --check`
用独立位打包器解析 `fpa_demo` 输出的 `VECTOR ...` 行复核全部六个向量。

**独立编码器交叉验证**：用本机 x264 `--frame-packing 3/4` 生成真实流，
提取到的 FPA payload 分别为

- SBS：`81 81 00 00 00 01 20`（ID0 type3 interp1 网格全 0 period1）
- TAB：`82 01 00 00 00 01 20`（ID0 type4 interp1 period1）

本模块解码并重新编码后与这两个外部产物逐字节一致；`ffprobe` 对两条流
分别报告 `stereo_mode=left_right` 与 `stereo_mode=top_bottom`，
`fpa_file_probe` 经 h264bitstream `read_nal_unit()` 读真实文件也正确
打印 `type=3(side-by-side)` / `type=4(top-bottom)`，且相邻的 x264
user-data SEI（type 5）仍以 raw payload 访问。

## 4. 手算 I/P/B 场景与两种 Arrangement ID 的查询表

场景（cvs=1）共 8 个完整逐行画面，POC 0..7 唯一；GOP 带 B 帧重排。

**解码/NAL feed 顺序**（`fpa_resolver_feed_au` 调用顺序，可手算）：

| feed | dec_poc (=pres_poc) | 帧型 | 携带的 FPA |
| --- | --- | --- | --- |
| 1 | 0 | I | `G`：ID0 SBS+网格，frame0=L，period=1（旧场景持续） |
| 2 | 4 | P | `N`：ID1 TAB 无网格，frame0=R，period=0（切点消息，解码时很早到达） |
| 3 | 1 | B | 无 |
| 4 | 2 | B | 无 |
| 5 | 5 | P | `E3`：ID1 TAB+网格，frame0=R，period=1（同 ID 后续持续消息） |
| 6 | 3 | B | 无 |
| 7 | 6 | B | `E4`：ID1 SBS+网格，frame0=L，period=0（同 ID 一次性替换） |
| 8 | 7 | I | `C`：ID1 cancel |

**显示端按递增 POC 的消费顺序**：`POC 0(I) 1(B) 2(B) 3(B) 4(P) 5(P) 6(B) 7(I)`。
`fpa_demo` 对三次运行（A：按解码顺序喂 typed 结构；B：按呈现顺序喂；
E：每条 AU 先经 h264bitstream `write_nal_unit`→`read_nal_unit`→
`fpa_sei_decode` 的完整链路）逐 POC 断言下表，三次结果完全一致：

| POC | 帧 | ID0 查询结果 | ID1 查询结果 | 显示决策（present 返回） |
| --- | --- | --- | --- | --- |
| 0 | I | **SBS** type3 frame0=L p1 持续 | 无 | id0 SBS |
| 1 | B | SBS（p1 持续） | 无 | id0 SBS |
| 2 | B | SBS | 无 | id0 SBS |
| 3 | B | SBS | 无 | id0 SBS |
| 4 | P | SBS（仍在） | **TAB** type4 frame0=R **p0 仅本帧** | **id1 TAB**（最新生效） |
| 5 | P | SBS | **TAB** type4 frame0=R p1（E3 替换 N） | id1 TAB |
| 6 | B | SBS | **SBS** type3 frame0=L **p0 仅本帧**（E4 替换 E3） | id1 SBS |
| 7 | I | SBS（ID1 取消不影响它） | **CANCELLED**（E4 已到期，E3 旧 TAB 不恢复；C 显式取消） | **id0 SBS** |

若错误地沿 NAL 读取顺序立即改全局配置，feed#2（POC4 的切点消息）在解码
序列第 2 步就会把显示切到 TAB，而显示端此时仍在呈现 POC0..3 的旧 SBS
画面；本实现把切换严格推迟到 POC4 呈现时刻，且 POC4 的 period-0 性质、
POC5/6/7 的同 ID 替换与取消都按上表落到正确画面。

## 5. 与 h264bitstream 的集成与“旧原始载荷逐字节不变”

- 读：`read_nal_unit()` 对 type 6 NAL 走 `read_sei_rbsp()`；type 45 与
  其他未知类型一样落入 `default`，`sei_t->data` 保存**去除防竞争字节后**
  的 payload（`payloadSize` 即 SEI 头中的 size）。用 `fpa_sei_decode()`
  （或 `fpa_message_decode(sei->data, sei->payloadSize, ...)`）得到类型化
  结构；不认识/不支持的扩展或消息仍可直接用 `sei->data` 原始访问。
- 写：`fpa_sei_append(h, &m)` 把编码好的 payload 包成新的 `sei_t`
  （`payloadType=45`、`data` 为独立 malloc 的字节向量、`payloadSize=长度`）
  追加到 `h->seis`，不动既有消息；随后正常调用 `write_nal_unit()`，库会按
  原顺序序列化全部消息、写 SEI RBSP trailing、做 RBSP→NAL 防竞争转义。
- 字节保持测试（`fpa_demo` Part 2）构造 NAL：
  `06 | C8 04 | 13 00 00 03 02 | 2D 07 | 81 81 1C 00 40 01 20 | 80`
  （18 个 NAL 字节；其中 `13 00 00 02` 是 baseline 探针的原始未知 payload，
  经 EPB 变为 `13 00 00 03 02`）。`write_nal_unit` 输出（含库约定的
  前导 `0x00`，返回 19）与该手算 NAL **逐字节相同**；回读後把 FPA 从
  类型化结构重新编码并替换 `seis[1]->data` 再写一次，输出仍逐字节相同，
  未知消息的 NAL 成帧 `C8 04 13 00 00 03 02` 在输出中原样存在。
  这同时验证了“写出后旁边原始未知消息仍逐字节不变”和“保留旧的原始载荷
  访问”。

> 备注：本仓库的 `write_nal_unit()` 输出缓冲区首字节恒为 `0x00`，NAL
> 单元本体在 `out+1`（题目自带 `sei_probe.c` 的断言即依赖此约定）；
> 演示与探针均按 `written-1` 长度把 `out+1` 传回 `read_nal_unit()`。

## 6. 构建与运行

```bash
# 题目自带基线（保持通过）
bash task_support/baseline.sh            # 期望末尾 N3036_BASELINE_OK

# 本特性全套：严格警告编译 + 8 组向量/三轮场景/不变量断言 + Python 复核
bash task_support/fpa_check.sh           # 期望末尾 N3036_FPA_OK

# 两者一起
bash task_support/run_all.sh             # 期望末尾 ALL_TASK_CHECKS_OK
```

也可直接编译演示：

```bash
cc -std=c99 -O2 -DHAVE_SEI=1 -I. \
   task_support/fpa_demo.c fpa_sei.c fpa_resolver.c \
   h264_stream.c h264_sei.c h264_nal.c -lm \
   -o .task-build/fpa-demo && .task-build/fpa-demo
```

对真实文件使用读侧工具：

```bash
cc -std=c99 -O2 -DHAVE_SEI=1 -I. \
   task_support/fpa_file_probe.c fpa_sei.c \
   h264_stream.c h264_sei.c h264_nal.c -lm \
   -o .task-build/fpa-file-probe
.task-build/fpa-file-probe path/to/clip.264
```

新增代码以 C99 编写，仅依赖 `stdint/stdlib/string` 与库自带的 `bs.h`
位读写；用 `cc`(Apple clang) 与 `gcc` 的 `-std=c99 -Wall -Wextra -Wshadow
-pedantic` 编译，新文件自身无警告（仅有库既有头文件的 C11 匿名 union /
旧式原型提示）。

## 7. 公开 API 速览

```c
#include "fpa_sei.h"
#include "fpa_resolver.h"

/* 字节向量 <-> 类型化消息 */
fpa_message_t m;
fpa_message_decode(sei->data, (size_t)sei->payloadSize, &m);
uint8_t* bytes; size_t n;
fpa_message_encode(&m, &bytes, &n);          /* free(bytes) */
fpa_sei_append(h264, &m);                    /* 追加 type-45 sei_t */

/* 呈现顺序状态机 */
fpa_resolver_t* r = fpa_resolver_new();
fpa_resolver_feed_au(r, cvs_id, dec_poc, pres_poc, msgs, n); /* 完整 AU */
fpa_decision_t d;
fpa_resolver_present(r, cvs_id, pres_poc, &d);               /* 显示消费 */
fpa_resolver_query_id(r, cvs_id, pres_poc, arrangement_id, &d);
fpa_resolver_reset(r);                        /* 新序列/清空 */
fpa_resolver_free(r);
```

`fpa_decision_t.layout` 取 `FPA_LAYOUT_SBS(3)` / `FPA_LAYOUT_TAB(4)` /
`FPA_LAYOUT_OTHER` 等；`left_view_is_frame0` 为 1/0/-1；网格字段在
`grid_present` 为真时有效。错误码见 `fpa_rc_t`（周期值不支持返回
`FPA_ERR_UNSUPPORTED_PERIOD`，POC 未交付返回 `FPA_ERR_NOT_DELIVERED`）。
