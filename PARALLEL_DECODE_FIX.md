# CineForm RGB444 并行解码颜色分量丢失 —— 问题说明与修复报告

日期：2026-12-02
环境：arm64 macOS（Darwin 27.0.0），SDK 为 x86_64 指令，经机器已安装的 Rosetta 运行；
生产库与测试均用系统 clang（`-arch x86_64 -std=c++11`）+ CMake + pthread + libm 构建，无任何下载。

本报告区分三类内容：**已证实的现象**（可复现的观测）、**根因**（源码调用链与竞态条件）、
**验证范围**（实际运行的命令与覆盖的场景）。

---

## 1. 已证实的现象

### 1.1 原始失败可稳定复现，且只在 `TAG_CPU_MAX >= 2` 时出现

按任务要求先运行 `bash task_support/run.sh baseline`（默认 cap=1）：

```
API_PRECONDITIONS width=128 height=64 pitch=768 size=49152 pixel=6 alignment16=1 cpu_limit=1
CPUM_PROBE cpu_limit=1 frame=0 mismatches=0 max=0
CPUM_PROBE cpu_limit=1 frame=1 mismatches=0 max=0
PROBE_FINISHED ... changed_values=24576
```

退出码 0，串行路径完全稳定。

运行 `bash task_support/run.sh witness`（内部以 `TAG_CPU_MAX=4` 再跑一遍
`task_support/baseline.cpp`，同一编码样本用两个独立句柄各解码一次并逐项比较），
**修复前**退出码为 2，典型输出：

```
CPUM_PROBE cpu_limit=4 frame=0 mismatches=8112  max=40928
CPUM_PROBE cpu_limit=4 frame=1 mismatches=16384 max=48288
PROBE_FINISHED ... changed_values=24575
```

重复运行（同一二进制、同一输入）失败数量逐次变化，具有典型竞态特征：

| cap | 多次运行中观测到的 mismatches（frame0 / frame1） |
|-----|--------------------------------------------------|
| 1   | 恒为 0 / 0 |
| 2   | 1612/0、0/1426、1272/3326 …（间歇性） |
| 3   | 8192/6684、8190/12602、12420/24385 … |
| 4   | 8112/16384、22677/12248、6094/1792、14831/16271 … |
| 8   | 16152/8192、15616/19828、9101/8594 … |

cap 越大、worker 越多，出现大片分量错误的概率与规模越高；cap=1 从不失败。
调用方侧的前提（Prepare 返回 RG48、SDK 查询尺寸/pitch、16 字节对齐、压缩数据不变）
均已由 `task_support/baseline.cpp` 与新增测试核对，不是调用方用法问题。

### 1.2 错误像素的形态：整 plane / 顶部条带被错误系数覆盖

用逐行、逐平面（R/G/B 各 128×64=8192 个分量）的诊断程序对比独立 cap=1 参照，
失败时观察到：

- 最常见的是**一整个颜色平面全部错误**（例如 `planeBad G=8192` 或 `B=8192`），
  错误值呈未完成反变换的系数量级（如 `65520(0xFFF0)`、`48448(0xBD00)` 等），
  而另外两个平面完全正确；
- 部分失败只影响顶部若干输出行（rows 0..5 等），与小波顶层/边界行的交接位置吻合；
- 在**同一持久句柄连续换帧**的诊断中，还观测到某一帧的某个平面混入了上一帧的
  正确分量（例如 frame1 的 R 平面整面等于 frame0 的 R 值），说明该竞态也会表现为
  跨帧/跨级缓冲的状态污染。

### 1.3 线程池记账没有丢任务，问题在变换队列的依赖判定

对线程池派发/领取加只读跟踪后，一次 cap=4 解码中熵解码池
（`entropy_worker_new.pool`，4 个 worker）的 27 个 band 作业
（3 通道 × 9 个池化 highpass band）被**恰好各领取一次**（unit 0..26），
4 个 worker 都走到 `SIGNALDONE`，`ThreadPoolWaitAllDone` 正常返回。
因此不是“作业没人做”或“等待提前返回”那么简单。

但在变换队列（`transform_queue`，每通道入队 index=2 与 index=1 两个重建任务）的
跟踪中，捕获到如下危险交错（失败运行 `.task-build/qt_fail2.log`）：

```
RWband enter ch=0 idx=1 allocOnly=0 validFlags=0xe tid=0x305778000   # level-1 重建已开始，wavelet[1] 只有 0xe（缺 band0）
RWband enter ch=0 idx=2 allocOnly=0 validFlags=0xf tid=0x305672000   # 同一通道的 level-2 重建在另一线程并发执行（它负责产出 wavelet[1].band0）
RWband enter ch=1 idx=1 allocOnly=0 validFlags=0xe tid=0x305672000   # 同一线程还在跑 ch0 idx2，却又派发了 ch1 idx1
RWband enter ch=1 idx=2 allocOnly=0 validFlags=0xf tid=0x3057fb000
...
ONESHOT_RESULT ... bad_values=13559 ... planeBad R=5367 G=8192 B=0
```

即：**下一级（index=1）反变换在其上一级（index=2）尚未把中间小波的 band0
重建/置位时就被派发，两个层级并发读写同一块 wavelet band0 缓冲。**

### 1.4 多尺寸覆盖时还发现一个独立的 Apple 对齐缺陷

新增测试要求覆盖多组尺寸。在加入 64×64 等更小尺寸后，原始库在**编码 64×64** 时
确定性触发：

```
Assertion failed: (ISALIGNED(wavelet->band[0], _CACHE_LINE_SIZE)),
function InitWaveletStack, file wavelet.c, line 353.
```

根因见 §2.3。该缺陷与并行竞态相互独立，但会让规定的多尺寸测试直接 abort，
因此一并修复。非 16 整倍数尺寸（如 130×70、17×17、200×100）会被编码器的
`IsFrameTransformable()` 前置条件断言拒绝（`Codec/codec.c:3347`，
要求宽高被 `1 << (num_spatial+1)` 整除，本配置为 16）；这是 SDK 既有的编码
尺寸约束，测试改用 16 对齐的合法尺寸。

---

## 2. 根因：源码调用链与同步缺陷

### 2.1 `TAG_CPU_MAX` 如何进入解码链

1. `task_support/baseline.cpp:25` 调用
   `CFHD_SetActiveMetadata(d, md, TAG_CPU_MAX, METADATATYPE_HIDDEN, &cpus, 4)`。
2. `DecoderSDK/CFHDDecoder.cpp` 的 `CFHD_SetActiveMetadata` 把该 tag 加入
   `CSampleMetadata` 的 override 缓冲，并调用
   `CSampleDecoder::SetDecoderOverrides`（`DecoderSDK/SampleDecoder.cpp:1727`）
   →  codec 层 `DecodeOverrides`（`Codec/decoder.c:1729`）把 override 复制到
   `decoder->overrideData`。
3. `CFHD_DecodeSample` → `CSampleDecoder::DecodeSample`
   （`DecoderSDK/SampleDecoder.cpp:1558`）→  codec 入口 `DecodeSample`
   （`Codec/decoder.c:10078`）。
4. `DecodeSample` 在 `Codec/decoder.c:10277` 调用 `OverrideCFHDDATA`；
   该函数（`Codec/lutpath.cpp:2380-2401`）对 `decoder->overrideData` 执行
   `UpdateCFHDDATA(..., METADATA_PRIORITY_OVERRIDE)`。
5. tag 分发在 `Codec/DemoasicFrames.cpp:5636` 的 `case TAG_CPU_MAX`：
   写入 `cfhddata->cpu_limit`，并把 `thread_cntrl.capabilities` 高 16 位的
   CPU 数收紧为 `min(检测核数, cpu_limit)`。
6. `DecodeSample` 在 `Codec/decoder.c:10839` 调用 `DecodeEntropyInit`
   （`Codec/decoder.c:1689`）：按收紧后的 cpus，当 `cpus > 1` 且熵池尚未创建时，
   创建 `entropy_worker_new.pool`（线程数 `min(cpus,4)`，过程见
   `Codec/decoder.c:1710-1723`）。cap=1 时**不创建熵池**。

### 2.2 并行小波重建链与失效的依赖判定（主因）

对本样本（progressive RGB 4:4:4、RG48、全分辨率、三级空间金字塔）：

- `DecodeSampleIntraFrame`（`Codec/decoder.c:11584`）解析码流，
  每个 subband 经 `DecodeSampleSubband`（`Codec/decoder.c:11920`）→
  `DecodeSampleHighPassBand`（`Codec/decoder.c:12565`）→
  `DecodeFastRunsFSM16s` 中的线程分支（`Codec/decoder.c:20716` 起）：
  把每个 highpass band 的参数复制进 `entropy_data[next_queue_num]`，
  首个作业 `ThreadPoolSetWorkCount(pool,1)`，其余 `ThreadPoolAddWorkCount`；
  实际熵解码由 worker 完成。
- 当一个 wavelet 的已启动 band 齐全时，`DecodeSampleSubband`
  （`Codec/decoder.c:12109-12147`）在线程池存在时先以 `allocations_only=1`
  预分配下一级 wavelet，再 `QueueThreadedTransform(decoder, channel, index)`
  （`Codec/decoder.c:24225`）把重建任务放入 `transform_queue`。
  每个通道因此入队 `index=2`（用 wavelet[2] 的 4 个 band 重建 wavelet[1].band0）
  和 `index=1`（用 wavelet[1] 的 4 个 band 重建 wavelet[0].band0）两个任务。
- 解析全部完成后，`ReconstructSampleFrameToBuffer`（`Codec/decoder.c:13387`）
  在最开头调用 `WaitForTransformThread`（`Codec/decoder.c:24283`，调用点
  `decoder.c:13425`）：发送 `THREAD_MESSAGE_START` 并
  `ThreadPoolWaitAllDone` 等待熵池全部 worker 结束。
- worker 过程 `EntropyWorkerThreadProc`（`Codec/entropy_threading.c:345`）
  领取 band 作业并执行 `DecodeEntropy`（`Codec/entropy_threading.c:139`）；
  每个 band 解码完成后，`DecodeEntropy` 会排空 `transform_queue`
  （`entropy_threading.c:270-340`）：在 `entropy_worker_new.lock` 下挑选
  `done==0 && BANDS_ALL_VALID(wavelet)` 的队列项，置 `done=1`，
  解锁后调用 `ReconstructWaveletBand`（`Codec/decoder.c:12984`），
  后者执行 `TransformInverseSpatialQuantLowpass` 并通过
  `UpdateWaveletBandValidFlags` 置位目标 wavelet 的 band 有效标志。
- 池 join 之后，`ReconstructSampleFrameRGB444ToBuffer`
  （`Codec/decoder.c:26565`，RG48/full/未启用 active-metadata 分支在
  `decoder.c:26896-26900`）调用**串行**的
  `TransformInverseRGB444ToRGB48`（`Codec/wavelet.c:4947`）做最后一级反变换
  并 `ConvertPlanarRGB16uToPackedRGB48` 写入调用方 RG48 缓冲。

问题出在队列就绪判定宏（`Codec/image.h:228-231`，未改动的上游原始定义）：

```c
#define BAND_VALID_MASK(band)        (1 << (band))
#define BANDS_ALL_VALID(wavelet)     ((wavelet)->band_valid_flags == (wavelet)->band_started_flags)
#define BANDS_ALL_STARTED(wavelet)   (((wavelet)->band_started_flags & ((1 << (wavelet)->num_bands) - 2)) \
                                      == ((1 << (wavelet)->num_bands) - 2))
```

`BANDS_ALL_STARTED` 的掩码 `(1<<num_bands)-2` **刻意不含 bit0**：
中间 wavelet 的 band0 不是码流里的 highpass/lowpass 作业，而是由上一级队列
重建产生；解析阶段主线程只把 1/2/3 号 highpass band 标记为 started。
于是对 wavelet[1] 而言，解析结束时 `band_started_flags = 0xE`；
当它的 3 个 highpass band 被 worker 解码完，`band_valid_flags` 也升到 `0xE`，
`BANDS_ALL_VALID`（`valid == started`）立刻为真——**尽管由 index=2 任务负责
重建的 band0（bit0）尚未完成、甚至正在另一个 worker 上被写入**。
队列因此提前派发 index=1 任务，两个层级并发访问同一块 `wavelet[1].band[0]`：

- index=1 的反变换读到未初始化/半写入的低通系数 → 重建出的 wavelet[0].band0
  是垃圾 → 最终串行打包出的整个 R/G/B 平面错误（与 §1.2 的观测完全对应）；
- 调度时序决定竞态是否命中，所以同一输入时好时坏、cap 越大窗口越多；
- cap=1 时熵池不存在，`DecodeSampleSubband` 走 `decoder.c:12141-12146` 的
  串行 else 分支，按 subband 顺序当场完成 index=2 再做 index=1，依赖天然有序，
  因此 cap=1 永远正确。

这是一个**真实的状态/同步缺陷**：变换队列用“已启动 band 是否都已有效”的流式
判据，错误地替代了“源 wavelet 的全部 band（含重建出的 band0）都已完成”的
数据依赖判据。

### 2.3 Apple 对齐分配 shim 忽略对齐参数（多尺寸测试暴露的独立缺陷）

`Codec/config.h` 在 `__APPLE__` 下把 `MEMORY_ALIGNED_ALLOC` 定义为
`malloc22`，而原实现是：

```c
static void *malloc22(size_t size, size_t align) { return malloc(size); }
```

`align` 被完全忽略。macOS 的 `malloc` 只保证 16 字节对齐，而
`InitWaveletStack`（`Codec/wavelet.c:353-356`）断言每个 band 起始于
`_CACHE_LINE_SIZE=64` 边界，库内 SSE 路径也依赖该对齐。128×64 的各波带
分配尺寸恰好落入返回 64 对齐的 size class（或大分配走页对齐），所以原样本
侥幸通过；64×64 等更小帧的分配落到 16 字节对齐的 size class，确定性触发
assert abort（§1.4）。

---

## 3. 修复内容与修复如何阻止错误

### 3.1 主修复：变换队列使用严格的“全 band 完成”判据

文件：`Codec/entropy_threading.c`

新增文件内静态判据 `TransformQueueSourceComplete()`（`entropy_threading.c:154`），
要求源 wavelet 的 `band_valid_flags` 覆盖 `num_bands` 的完整掩码
（含重建产生的 band0）：

```c
static int TransformQueueSourceComplete(const IMAGE *wavelet)
{
    uint32_t full_mask;
    if (wavelet == NULL || wavelet->num_bands <= 0 || wavelet->num_bands >= 32)
        return 0;
    full_mask = (uint32_t)((1u << wavelet->num_bands) - 1u);
    return (wavelet->band_valid_flags & full_mask) == full_mask;
}
```

并把 `DecodeEntropy` 排空 `transform_queue` 的三处交接判定
（选条目加锁检查 `entropy_threading.c:301`、解锁后调用前复查 `:317`、
do-while 重扫条件 `:337`）从 `BANDS_ALL_VALID(wavelet)` 改为
`TransformQueueSourceComplete(wavelet)`。

修复后的执行顺序：

- index=2 队列项的源 wavelet[2] 四个 band（band0 为码流低通、1..3 为池化
  highpass）全部有效后才被领取；其 `ReconstructWaveletBand` 完成并经
  `UpdateWaveletBandValidFlags(wavelet[1], 0)` 置位 bit0 后，wavelet[1]
  才满足完整掩码，index=1 项才会被派发。
- 队列项的 `done` 标志仍在 `entropy_worker_new.lock` 下原子领取，同一任务
  不会被两个 worker 执行；同一通道的层级依赖被严格串行化，而**不同通道、
  已满足依赖的层级仍由 4 个 worker 并行处理**——并行工作路径完整保留
  （修复后的跟踪显示 cap=4 时 4 个 worker 仍领取全部 27 个 band 作业，
  index=1 进入时 `validFlags=0xf`）。
- `WaitForTransformThread` 的 `ThreadPoolWaitAllDone` 仍保证所有 worker
  （含队列排空里的重建）结束后才返回；之后才执行最终串行 RG48 打包，
  因此 `CFHD_DecodeSample` 返回时帧所需工作确实全部完成。
- 所有池/队列/波带状态都属于具体 `DECODER` 实例；每帧开始时
  `DecodeSample` 在 `Codec/decoder.c:11060` 重置
  `entropy_worker_new.next_queue_num`，首个入队 band 又通过
  `ThreadPoolSetWorkCount` 重置各级 work 计数/索引，故同一实例连续换帧、
  关闭再打开、两个独立实例交错都不会带入上一帧或另一实例的平面。

没有使用题目禁止的任何绕过手段：没有固定单线程（cap=4 依旧创建 4 worker）、
没有复用旧画面、没有改输入、没有加 sleep/重试掩盖竞态，也没有改动公开 SDK 用法。

### 3.2 附带修复：Apple 对齐分配真正按请求对齐

文件：`Codec/config.h`（`malloc22`）

改为用 `posix_memalign(&ptr, align, size)` 按调用方请求的对齐分配，
失败时回退 `malloc`；对应的 `MEMORY_ALIGNED_FREE` 在 Apple 下仍是 `free`，
对 `posix_memalign` 块合法。该改动只影响 `__APPLE__` 的分配 shim，
Windows/Linux 路径（`_mm_malloc` 等）不变。修复后 64×64 等合法尺寸的
编码/解码不再触发缓存行对齐断言。

### 3.3 新增回归测试

新增 `tests/parallel_decode.cpp`（约 950 行，C++11，**不定义 main**），
`#include "task_support/check.h"`，定义 `task_cases[]` 与 `task_case_count`，
由 `task_support/driver.c` 的 main 驱动，注册三组共 7 个用例、231 个
`TASK_CHECK` 内容断言：

- **frames（2 用例，108 checks）**：8 组尺寸（48×32、64×64、96×48、
  128×64、144×80、192×96、256×128、320×160）× cap=2/4，外加 5 组
  不同内容（梯度、16×16 棋盘+移动亮块、高频条纹、208×112、80×80）；
  全部用 SDK 查询 pitch、16 字节对齐缓冲，只逐项比较有效 `w*h*3` 个 RG48
  分量，行尾填充不参与。参照一律由**独立的新建 cap=1 句柄**现场解码产生，
  绝不拿并行结果反填期望。
- **lifecycle（3 用例，78 checks）**：新建 cap=4 句柄的第一帧（5 种尺寸）；
  同一编码器产出 4 个连续帧、**同一个持久 cap=4 句柄**（CPUM 只安装一次、
  池跨帧复用）逐帧对比独立 cap=1 参照，并断言相邻帧绝大多数分量变化
  （防止复用旧画面）；6 个尺寸各做 2 次关闭→重开周期。
- **schedule（2 用例，45 checks）**：两个几何不同的独立实例（128×64 与
  144×80）在单一控制线程上严格串行交错（A0→B0→A1→B1→关闭 A→
  B 在 A 关闭后再解码→重开 A），每步像素对比；另一个用例跑 4 轮
  双实例 open/decode/close 交接。场景线程由**有界条件变量握手**
  （120s/180s 超时）守候，交接/关闭死锁会直接判失败而不是挂死驱动；
  同时用互斥保护的只读 phase 记录校验
  `open → decode-returned → close` 的规定先后顺序。控制调用始终串行，
  同一 handle 不从多个线程使用；证据是实际像素逐分量一致与阶段顺序，
  不是耗时/线程数，也不以概率压力循环作为唯一回归手段。

`task_support/check.h`、`task_support/driver.c`、`task_support/run.sh`、
`task_support/checks.sh` 均未修改；普通构建没有新增任何公开测试接口
（测试只使用 `Common/` 下既有公开 SDK 头与 `task_support/check.h`）。

---

## 4. 验证范围与结果

### 4.1 规定命令（修复后）

| 命令 | 结果 |
|------|------|
| `bash task_support/run.sh baseline` | 退出 0；cap=1 两帧 `mismatches=0` |
| `bash task_support/run.sh witness` | 退出 **0**（修复前为 2）；cap=4 frame0/frame1 均 `mismatches=0 max=0` |
| `bash task_support/run.sh target` | 退出 0；输出 `GROUP frames cases=2 checks=108 COMPLETE`、`GROUP lifecycle cases=3 checks=78 COMPLETE`、`GROUP schedule cases=2 checks=45 COMPLETE`、`TARGET_COMPLETE cases=7`，末尾 cap=1 探针亦干净 |

说明：在本代理的 Seatbelt 沙箱内，`checks.sh target` 自身的
`output_log=$(mktemp)` 会因 macOS `mktemp` 无模板模式使用 Darwin 用户临时目录
（`/var/folders/.../T`）而被沙箱拒绝（`mkstemp ... Operation not permitted`），
这是**沙箱临时目录限制，与代码无关**。为完成规定的官方脚本验证，我仅在调用
`run.sh target` 时通过 `PATH` 前置了一个把 `mktemp` 重定向到仓库内
`.task-build/tmp` 的包装脚本（脚本内容与 `checks.sh` 的构建/编译/运行/grep
逻辑完全未变）；此外也用 `checks.sh` 中完全相同的编译/链接命令手工构建并
运行了 `.task-build/target`，结果同上。在普通 shell（无该沙箱限制）中可直接
运行 `bash task_support/run.sh target`。

### 4.2 重复性/压力验证（修复后的最终二进制）

- `.task-build/target` 连续运行 **12 次**，全部退出 0；
- `.task-build/baseline 4` 连续运行 **40 次**（每次 2 帧、每帧两个独立
  句柄，即 160 次 cap=4 解码对比），全部 `mismatches=0`、退出 0；
- 最终库下 `baseline 2/3/8` 各 10 次全部退出 0；
- 修复开发期间还做过 cap 1/2/3/4/8 各 25 轮的 baseline 扫描，以及
  新鲜句柄 + 持久句柄连续帧诊断 30 轮（每轮 8 次试验），修复后全部无行级
  差异；带跟踪的 60 次单帧复现中，修复后所有 `idx=1` 重建入口均为
  `validFlags=0xf`（依赖已满足）。

### 4.3 覆盖的场景与未覆盖范围

已覆盖：题目要求的新建句柄第一帧、同一实例连续换帧（4 帧、池跨帧复用）、
关闭再打开（多轮）、两个独立实例交错（含一个实例关闭后另一个继续、关闭后
重开）；cap=1/2/4（并额外验证 3/8）；8 种尺寸与 5 类内容；RG48 有效分量
逐项一致性（不含填充）；x86_64/Rosetta 环境。

未覆盖/不在本次范围：原生 arm64 移植（题目明确排除）；Windows/Linux 构建；
YUV/BAYER/RGBA_4444/3D（`parallelDecoder`）等其他像素/立体路径；
编码器多线程（`_THREADED_ENCODER=0`，未启用）；GOP/fieldplus 的
`transform_queue` 入队点（`Codec/decoder.c:11344`）虽复用同一严格判据，
但未做运行时场景验证。修复为最小针对性改动，未改变公开 API、编码格式与
SDK 用法。

---

## 5. 变更文件清单

- `Codec/entropy_threading.c`：**主修复**——新增 `TransformQueueSourceComplete()`
  严格全 band 就绪判据，并替换变换队列三处 `BANDS_ALL_VALID` 交接判定，
  消除层级重建之间的数据竞争。
- `Codec/config.h`：**附带修复**——Apple `malloc22` 对齐分配 shim 改用
  `posix_memalign` 真正满足缓存行对齐，消除小尺寸波带的对齐断言 abort。
- `tests/parallel_decode.cpp`：**新增回归测试**——frames/lifecycle/schedule
  三组 7 用例、231 项像素/阶段断言，注册 `task_cases`/`task_case_count`，
  无 main、无公开测试接口。
- `PARALLEL_DECODE_FIX.md`：本说明。
