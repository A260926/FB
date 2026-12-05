# vline~ × block~ overlap 宿主时间对齐修复与 headless libpd 验证

## 1. 问题

同一份包络消息（`env` 值 + `envdur` 持续时间 + `envdel` 延迟）通过 Pd 的
bindlist 广播同时驱动两个 `vline~`：

- 链 A（参考）：顶层普通增益链，`vline~` 跑在宿主块（libpd 固定 64 采样、
  48 kHz，每拍 64/48000 s ≈ 1.3333 ms）；
- 链 B（被测）：位于 `[pd ovl]` 子补丁内的 `[block~ M O U D]`（FFT 式
  overlap 子块），例如 `[block~ 1024 4]`。

原生 Pd 0.57.0 的 `vline~` 用两类错误映射把局部样点挂到时间轴：

1. `vline_tilde_dsp()` 直接信任信号的 `s_sr`。而 DSP 核心在
   `ugen_done_graph()` 中把 overlap 倍数乘进了局部上下文采样率
   （`srate = parent_srate * realoverlap * upsample/downsample`），
   于是 `[block~ 1024 4]` 里 `sp[0]->s_sr == 192000`，
   `x_msecpersamp = 1000/192000`，把每个局部样点的物理间隔缩短了 4 倍。
   overlap 的语义是“同一物理样点被 O 个重叠窗口重复执行”，并不改变相邻
   局部样点的物理间隔；只有整数上/下采样才改变该间隔。
2. `vline_tilde_perform()` 的块对齐启发式
   （`x_nextblocktime = logicaltimenow - max(n,64)*msecpersamp`，把块尾
   锚到“当前宿主时刻”）对 `M != 64` 的大窗口/overlap 窗口错位最多
   `M - hop` 个宿主样点；而且同一个有状态 vline 实例被多个重叠窗口依次
   调用时，段链表被破坏性消费、`x_value` 停在上一窗口末端，重叠区域无法
   给出同一物理时刻的同值。

表现就是：不同子块尺寸下同一物理时刻在链 B 上落在包络的不同位置；跳变后
立刻接斜坡时，4 倍 overlap 的重复窗口在同一宿主样点上给出相差接近 1.0 的
值，频谱门控因而多听到一条边。`doc/5.reference/vline~-help.pd` 的 details
页本身也标注了 “!!! BUG: [vline~] objects inside reblocked subpatches can
have slightly incorrect timing !!!”。

## 2. 修复（仅改 Pd 核心 4 个文件，+250/-1）

### `src/m_pd.h`

- 新增 `t_dsp_timemap`：DSP 局部上下文到宿主逻辑时钟的映射
  （`tm_dt_ms` 相邻局部样点的物理毫秒间隔、`tm_origin_offset` 本窗口样点
  0 相对当前宿主时刻的毫秒偏移、`tm_n`、`tm_active`、`tm_gen`）。
- `t_signal` 末尾增加 `t_dsp_timemap *s_timemap`（末尾追加，既有字段偏移
  不变）。
- 声明 `clock_tickduration_ms(void)`。

### `src/m_sched.c`

- 新增 `clock_tickduration_ms()`：返回一个宿主 DSP tick 的毫秒数
  （`st_schedblocksize / st_dacsr * 1000`，libpd 下即 64/48000*1000）。

### `src/d_ugen.c`（DSP 局部上下文时间映射）

- `t_block` 内嵌 `x_timemap`（对象随补丁存活、跨图重建保留）；
  `_dspcontext` 增加 `dc_timemap`；per-instanceugen 增加顶层恒等映射
  `u_defaulttimemap`。
- `ugen_start_graph()`：子上下文继承最近外层 block~ 的映射指针；顶层使用
  实例默认恒等映射。
- `ugen_done_graph()`：block~ 上下文把 `dc_timemap` 指向 `&blk->x_timemap`，
  并写入
  `tm_dt_ms = 1000 * totaloverlap / srate`——`srate` 已含累乘的 overlap
  与重采样因子，除以 `totaloverlap` 后 overlap 被消去，只剩整数
  上/下采样对应的真实局部样点间隔；`tm_active = reblock`（即几何相对宿主
  块非恒等时才启用新路径；`[block~ 64 1 1]` 等恒等配置仍走旧路径）。
- `block_prolog()` 在每个真正执行窗口的相位 0 分支发布
  `tm_origin_offset = -clock_tickduration_ms()`：窗口样点 0 对齐到当前
  宿主 tick 的起点（与 reblocker 的 hop/相位网格一致）；跳过的 tick 不运行
  子图，无需更新。
- `block_epilog()` 的 `frequency>1` 小分块回环中，按 `calcsize*tm_dt_ms`
  推进 origin，覆盖 `[block~ 32 1]` 这类同一 tick 内多次子块执行。
- `signal_new / signal_newlike / signal_setborrowed /
  signal_setmultiout / signal_newfromcontext / ugen_doit` 把映射指针
  传播到所有信号（含借用、多通道、标量提升信号）。

### `src/d_ctl.c`（vline~）

- 原 `vline_tilde_perform()` 原样保留为恒等/普通补丁路径；
  `vline_tilde_dsp()` 按 `sp[0]->s_timemap->tm_active` 选择例程。
  **常规无重叠补丁的样点级输出与原来逐位一致**（同一算术、同一分支）。
- 新增 `vline_tilde_perform_hostmap()`：用
  `base = clock_gettimesince(x_referencetime) + tm_origin_offset` 与
  `dt = tm_dt_ms` 建立本窗口样点标签网格
  （样点 i 的判定时刻为 `base + (i+1)*dt`，与旧循环的标签约定一致）。
- 新增纯函数 `vline_host_eval_at(x, T)`：对保留的有序段链表做绝对时刻
  分段求值（零长段严格在 `ts < T` 时跳变；斜坡从链上一段在其起点留下的
  值线性插值，超过 `te` 吸附到目标；同刻“跳变后接斜坡”按链表顺序链式
  衔接，与旧循环的 `goto checknext` 语义一致）。hostmap 路径**只读**
  段链表、不释放节点，因此多个重叠窗口对同一宿主标签得到完全相同的值；
  消息处理器的追加/顶替/删除、`stop`、负延迟分支全部复用未改。
- `stop` 同时把 `x_basevalue` 置为当前值：stop 冻结与负延迟即时跳变后，
  新段链从正确基线开始。
- 图重建时 vline 对象与 `x_list` 存活；blockset 触发的
  suspend/resume 重建会重新调用 `vline_tilde_dsp()`。若发生
  恒等路径 → hostmap 路径的模式切换（例如运行时把无参数/`64 1` 的
  block~ `set` 成大 overlap 块），`vline_adopt_legacy_state()` 用旧引擎
  残留的 `x_value/x_inc/x_target/x_stoptime` 在重建边界重建一条延续同一
  直线的保留段，并把仍在链表中的未来段接上——未结束的斜坡与未来段继续
  运行；旧 DSP 链随 `ugen_stop()` 释放，旧局部窗口不可能再推动时钟。

边界语义由此落实：消息在宿主 tick 之间被接纳，接纳时刻就是排程分界；
每个窗口只按其执行时已接纳的排程计算一次，已产出/已记录的窗口向量不被
追溯修改；同一排程世代内的重叠窗口在共享宿主样点上同值；分界之后执行的
窗口使用新排程。

## 3. headless libpd 验证设施（`task_verify/`）

- `gen_patches.py`：生成 8 个配置的 `cmp_*.pd`。补丁中
  `[r env] / [r envdur] / [r envdel] / [r stopall] / [r blkctl]`
  在顶层与子补丁内各绑定一次，Pd 的 bindlist 把一次 `libpd_float`
  广播到两条链；链 A 为顶层 `vline~ → [tap~ 1] → [dac~ 1]`；
  链 B 为 `[pd ovl]` 内 `[block~ M O U D] + 同名接收 + `vline~`
  → `[tap~ 2]`（并接 `[outlet~]` 保持 FFT 子补丁图形状）；
  `[r blkctl] → [msg set $1 $2 $3 $4] → block~` 可在运行时重建 DSP 图。
- `tap_tilde.c/.h`：测试专用 `[tap~ <id>]`，每次 DSP 执行把输入向量连同
  `s_sr/s_overlap`、宿主逻辑毫秒和核心发布的 map 字段记入全局日志。
- `verify_probe.c`：headless libpd 驱动（`libpd_init` +
  `libpd_init_audio(0,2,48000)`，每拍 `libpd_process_float(1,...)`），
  确定性脚本共 240 个宿主 tick（320 ms）：
  tick 2 同刻跳变到 1 并立即 6 ms 斜坡到 0；tick 34 跳 .3；
  tick 44 延迟 2 ms 的 10 ms 斜坡到 .8；tick 70 `stop`；
  tick 76 负延迟即时跳 .5；tick 88 开始 200 ms 长斜坡 0.5→1，
  并排队 30 ms 后 5 ms 到 .2 的未来段；tick 100 发 `block~ set`
  重建图；tick 106 重建后同刻跳 .9 + 8 ms 滑到 .1；tick 150 跳 .7。
  输出 `<name>_taps.csv`（每窗口记录+样点）、`<name>_dac.csv`
  （链 A 的 dac 通道）、`<name>_events.csv`（动作/tick 时间线）。
- `analyze.py`：解析 CSV，把链 B 窗口按 map（或规范推导）对齐到宿主
  48 kHz 样点网格，链 A（tap id=1，且与 dac 通道逐样一致，误差 0）
  作为独立时间参考。
- `verify_invariants.py`：世代感知的两条硬性不变量（阈值 1e-4，远大于
  float32 量化误差）：
  - **I1 同刻映射**：链 B 每个窗口落在本宿主 tick 标签跨度内的样点，
    与链 A 同一物理标签（分数重采样用线性插值）比较；
  - **I2 同世代重复覆盖**：把所有 B 窗口映射到共享标签坐标，仅比较
    执行 tick 之间没有消息/重建边界的窗口对，同一宿主样点的值必须一致。
- `run_matrix.sh`：构建 libpd、生成补丁、编译 tap/probe 并跑全部配置。

复现：

```bash
bash task_baseline/baseline.sh            # 任务自带探针：BASELINE_OK
bash task_verify/run_matrix.sh task_verify/out/repro
for n in normal ovl256_o4 ovl512_o4 ovl1024_o4 ovl1024_o2 \
         blk1024_o1 up2 down2; do
  python3 -I task_verify/verify_invariants.py task_verify/out/repro/$n
done
```

## 4. 结果

配置（初始 `block~` → tick100 `set` 重建参数）：

| 配置 | 初始块 | 重建后 | 覆盖类型 |
|---|---|---|---|
| normal | `64 1 1` | `128 1 1` | 恒等→大模块切换（含旧斜坡接续） |
| ovl256_o4 | `256 4 1` | `512 4 1` | 4× overlap |
| ovl512_o4 | `512 4 1` | `1024 4 1` | 4× overlap |
| ovl1024_o4 | `1024 4 1` | `512 4 1` | 4× overlap（主场景） |
| ovl1024_o2 | `1024 2 1` | `1024 4 1` | 2×→4× overlap |
| blk1024_o1 | `1024 1 1` | `2048 1 1` | 无 overlap 大子块 |
| up2 | `1024 1 2` | `1024 1 4` | 整数上采样 2→4 |
| down2 | `1024 1 0.5` | `1024 1 0.25` | 整数下采样 2→4 |

修复前（`task_verify/out/before_matrix/`，未改的 Pd 0.57.0；
汇总 `out/INVARIANTS_BEFORE.txt`）：8/8 OVERALL FAIL。
overlap 配置 I2 同世代重复覆盖最大分歧 0.60–0.89（全配对口径最高
0.999），I1 对参考链最大误差 0.60–0.9965；非 overlap/重采样配置 I1
最大误差 0.60。典型现象：`[block~ 1024 4]` 下宿主样点 512 处三个重叠
窗口分别给出 0.0 / 0.999 / 0.332（跳变+斜坡被放到不同位置）。

修复后（`task_verify/out/final_matrix/`，汇总
`out/INVARIANTS_FINAL.txt`）：8/8 OVERALL PASS。

| 配置 | I1 样点数 | I1 最大误差 | I2 窗口对 | I2 最大分歧 |
|---|---:|---:|---:|---:|
| normal | 10810 | 2.00e-7 | 0（无重叠） | 0 |
| ovl256_o4 | 10711 | 2.00e-7 | 83904 | 6.00e-8 |
| ovl512_o4 | 5356 | 2.00e-7 | 76288 | 6.00e-8 |
| ovl1024_o4 | 5986 | 2.00e-7 | 72704 | 6.00e-8 |
| ovl1024_o2 | 3025 | 2.00e-7 | 49408 | 6.00e-8 |
| blk1024_o1 | 694 | 3.51e-8 | 0 | 0 |
| up2 | 10459 | 2.45e-7 | 0（ contiguous） | 0 |
| down2 | 474 | 3.51e-8 | 0 | 0 |

误差均在 `t_sample = float` 的量化量级（~1e-7）。链 A 的 tap 与
`dac~` 输出逐样一致（最大误差 0），证明独立时间参考本身可信。

边界语义的直接例证（ovl1024_o4，tick 150 在宿主样点 9600 接纳
`跳变到 .7`）：覆盖 hs=9600 的四个 4× 重叠窗口中，tick 144/146/148
执行的三个窗口（分界前排程）给出 0.1，tick 150 执行的窗口（分界起新
排程）给出 0.7；这正是“严格早于分界的样点沿用当时排程、分界起使用
新排程、已交付窗口不追改”。同一排程世代内的重叠窗口在该点同值
（I2 ≤ 6e-8）。

任务自带 `task_baseline/baseline.sh`（`task_baseline/probe.c`）在修复后
仍输出 `BASELINE_OK`（普通 vline 常量路径断言不变）；
`libpd/test_libpd` 也可正常编译。

## 5. 备注

- 所有新增 C 代码均为标准 C，随 `libpd/Makefile` 的既有源列表编译
  （无需改构建脚本）；`t_signal` 仅在末尾追加字段，全量干净重建通过。
- `task_verify/out/` 保留了修复前矩阵（`before_matrix/`）、修复后最终
  矩阵（`final_matrix/`）、单次主场景（`after_test/`、`before/`）的
  原始 CSV/日志与 JSON，可供复核。
- 验证在沙箱内完成：网络与 lldb 不可用，未依赖任何外部资源。
