# NHHall 矩形房间模式（二维截面 · 一阶镜像）

为 `NHHall` 增加一个可移动声源与听音点的二维矩形房间前级：每个声源到每个
听音点按四面墙的一阶镜像生成 **4 条早反路径**（2 路干声 × 2 个听音点 ×
4 面墙 = 16 条路径），几何早反（扩散前、可观测）送入原有 `process_early`
扩散，之后完全沿原 `process_outputs` 与 `process_late` 路由；整套模式始终
只推进原有的一套晚混响（延迟回线、LFO 调制、反馈状态均不重置）。不开模式时
`NHHall` 输出与原版逐样本一致。

## 文件

| 文件 | 作用 |
| --- | --- |
| `NHHall/room_rect.hpp` | 独立的 C++11 房间引擎 `nh_ugens::RectRoomEarly` / `RoomConfig` / `RoomPath`：镜像路径计算、线性插值读头、共享声源历史环、原子提交、N 帧交叉淡化、全部校验与状态码 |
| `NHHall/nh_hall.hpp` | 在 `NHHall<>` 中接入房间前级：`process()` 在模式开启时把几何早反作为 `process_early` 的输入；新增 `room_*` 公共 API 与 `room_early_last()` 观测点 |
| `NHHall/NHHall.cpp` | ChucK chugin 绑定：`roomEnable / roomEnabled / roomPrepare / roomSubmit / roomTransition* / roomLastStatus / roomEarlyL / roomEarlyR`；顺带修正构造里 `set_mod_depth` 误写成 `set_mod_rate` 的笔误 |
| `NHHall/nhhall-room.ck` | 可演奏的 ChucK 用法示例（adc → NHHall(room) → dac，循环移动右耳） |
| `task_room/room_headless.ck` | 无声卡 `chuck --nrt` 冒烟脚本，检查绑定返回码与过渡守卫，打印 `ROOM_HEADLESS_OK` |
| `task_room/test_room.cpp` | 无声卡 C++ 行为测试（独立 oracle + 端到端连续性），`ROOM_TESTS_OK` |
| `task_room/test_chugin_query.cpp` | 不依赖 Chuck 主机，`dlopen` 构建出的 `NHHall.chug` 并驱动 `ck_query`，校验注册面与 `roomSubmit` 的 16 个参数 |
| `task_room/run_tests.sh` | 一键构建并运行全部 C++ 测试、chugin 查询冒烟、原 baseline；若 PATH 上有 `chuck` 还会尝试 NRT 跑 `room_headless.ck` |
| `task_room/run_sanitize.sh` | 用 `-fsanitize=address,undefined` 跑同一套行为测试 |

## 几何与信号约定

矩形内部为 `(0,W) × (0,D)`（单位米），四面墙编号：

- `0` 左墙 `x=0`，镜像点 `(-sx, sy)`
- `1` 右墙 `x=W`，镜像点 `(2W-sx, sy)`
- `2` 底墙 `y=0`，镜像点 `(sx, -sy)`
- `3` 顶墙 `y=D`，镜像点 `(sx, 2D-sy)`

对声源 `s∈{0,1}`（对应左/右两路干声各自的声源坐标）与听音点
`l∈{0,1}`（左/右听音点，对应输出左右声道）：

```
distance   = hypot(lx - image_x[w], ly - image_y[w])   # 镜像路径长度
time       = distance / speed                          # 秒
delay_samp = time * sample_rate
gain       = wall[w] / max(1.0, distance)              # 墙系数 × 距离衰减
```

- **不产生直达声**；每条路径用两个相邻历史样点做线性插值。
- 每路干声各有一条连续历史环（容量在 `roomPrepare(maxDistance, speed)` /
  构造时按 `ceil(maxDistance/speed*sr)+4` 取 2 的幂确定）。每样本先写历史
  再读所有读头；提交配置与交叉淡化都**不**重启或清空历史。
- 几何输出 `geo[l] = Σ_{s,w} gain_{s,l,w} · interp(history_s, t - delay)`，
  即扩散前的两路几何早反，可经 `NHHall::room_early_last()` /
  `roomEarlyL()/roomEarlyR()` 观测。
- 路由：`geo → process_early(geo) → process_outputs(early)`（wet 中原有
  `early*0.5` 早支路与四条晚延迟抽头比例不变），同时
  `early → process_late_left/right → rotate → m_feedback`，与原版完全相同。

## 提交、校验与过渡

`room_submit(config, frames)` / ChucK `roomSubmit(..., frames)` 是原子操作：
先在局部表上完成全部校验与路径计算，通过后才替换状态；任何失败都保留当前
整套房间（含正在进行的过渡现场）。状态码：

| 码 | 含义 |
| --- | --- |
| `0 ROOM_OK` | 接受 |
| `-1 ROOM_ERR_BUSY` | 过渡未结束时再次提交（原过渡继续） |
| `-2 ROOM_ERR_NONFINITE` | 参数 NaN/Inf |
| `-3 ROOM_ERR_BAD_DIMENSION` | 宽/深非有限或 ≤ 0 |
| `-4 ROOM_ERR_BAD_SPEED` | 声速非有限或 ≤ 0 |
| `-5 ROOM_ERR_BAD_WALL` | 墙系数非有限或不在 [0,1] |
| `-6 ROOM_ERR_SOURCE_OUTSIDE` | 声源非有限或不严格在矩形内 |
| `-7 ROOM_ERR_LISTENER_OUTSIDE` | 听音点非有限或不严格在矩形内 |
| `-8 ROOM_ERR_PATH_TOO_LONG` | 某条路径超过准备时的最大路径长度 |
| `-9 ROOM_ERR_BUFFER_TOO_SMALL` | 分数延迟超出已分配环容量 |
| `-10 ROOM_ERR_BAD_FRAMES` | 过渡帧数为负 |

过渡帧数语义（严格按需求）：

- `N=0` 或 `N=1`：下一个输出样点直接使用新路径。
- `N≥2`：从下一个输出样点起编号 `k=0..N-1`，该样本输出
  `w_new=k/(N-1)`、`w_old=1-k/(N-1)` 的新旧两套路径求和结果；`k=N-1`
  时为纯新路径，随后提交新表、结束过渡。
- 过渡期间新旧两套读头渲染同一份连续声源历史。

## C++ 用法（无声卡）

```cpp
#include "nh_hall.hpp"
using namespace nh_ugens;

nh_ugens::NHHall<> hall(48000.0f);          // 原有混响，参数照旧设置
hall.set_rt60(1.2f);
hall.set_early_diffusion(0.5f);            // 原扩散/长尾保持不变

hall.room_prepare(40.0f);                  // 准备：最大路径 40 m + 历史容量
hall.room_enable(true);                    // 开启矩形房间模式

RoomConfig cfg;                            // 默认即一个合法 10x8 房间
cfg.width = 10.0f; cfg.depth = 8.0f;
cfg.speed = 343.0f;
cfg.wall[ROOM_WALL_LEFT]   = 0.90f;        // x=0
cfg.wall[ROOM_WALL_RIGHT]  = 0.85f;        // x=W
cfg.wall[ROOM_WALL_BOTTOM] = 0.90f;       // y=0
cfg.wall[ROOM_WALL_TOP]    = 0.80f;       // y=D
cfg.source[0][0] = 2.0f; cfg.source[0][1] = 3.0f;   // 左干声声源
cfg.source[1][0] = 8.0f; cfg.source[1][1] = 5.0f;   // 右干声声源
cfg.listener[0][0] = 4.0f; cfg.listener[0][1] = 2.0f; // 左听音点
cfg.listener[1][0] = 6.0f; cfg.listener[1][1] = 6.0f; // 右听音点

int status = hall.room_submit(cfg, 512);   // 512 样本交叉淡化；0 = 成功
// status < 0 时房间保持上一份配置/过渡

for (int i = 0; i < n; ++i) {
    auto wet = hall.process(in_left[i], in_right[i]); // 最终 wet（原路由）
    float geo_l = hall.room_early_left();             // 扩散前几何早反
    float geo_r = hall.room_early_right();
}
```

也可以直接使用独立引擎 `RectRoomEarly room(48000.0f, /*maxDistance=*/40.0f,
/*bufferSpeed=*/343.0f);`，并通过 `room.current_paths()` / `old_paths()` /
`new_paths()` 检查 16 条 `RoomPath{distance, delay_samples, gain,...}`。

## ChucK 用法

构建 chugin（仓库根目录）：

```bash
bash task_room/run_tests.sh        # 会构建 task_room/build/NHHall.chug 并跑测试
# 或官方方式： cd NHHall && make mac      # 产出 NHHall/NHHall.chug（universal）
```

运行示例（无需安装到系统 chugin 目录）：

```bash
chuck --chugin:task_room/build/NHHall.chug NHHall/nhhall-room.ck
# 无声卡/CI 中做 NRT 冒烟：
chuck --nrt --chugin:task_room/build/NHHall.chug task_room/room_headless.ck
```

ChucK 侧一次原子提交的参数顺序为
`roomSubmit(width, depth, speed, wallLeft, wallRight, wallBottom, wallTop,
source0x, source0y, source1x, source1y, listenerLeftX, listenerLeftY,
listenerRightX, listenerRightY, transitionFrames)`，返回 `int` 状态码；
另有 `roomEnable/roomEnabled/roomPrepare/roomTransitionActive/roomTransitionK/
roomTransitionTotal/roomLastStatus/roomEarlyL/roomEarlyR`。完整可运行示例见
`NHHall/nhhall-room.ck`（含 `submitRoom` 辅助函数与移动右耳的循环）。

## 测试与需求对照

运行 `bash task_room/run_tests.sh`（macOS/Linux，只需 c++/clang++；
`test_chugin_query` 在 Linux 链接 `-ldl`，macOS 用 libSystem）。最近一次
本机结果：行为测试 **143,447 个断言 0 失败（`ROOM_TESTS_OK`）**，
chugin 查询冒烟 `CHUGIN_QUERY_OK`，`task_baseline/baseline.sh` 输出
`BASELINE_OK`；ASan+UBSan 同样通过。

- **四个到达时刻与分数增益**（Test 1）：48 kHz、10×8 m、c=343、四面墙
  不同系数；左声道单侧冲激后，用测试内独立公式重算 `src0→listenerL` 的
  四条路径（距离/到达 ms/样本延迟 `n+f`/增益），核对引擎路径表、输出中
  `n` 与 `n+1` 两个邻接样点的分数权重 `G(1-f)`、`Gf`，并与独立解析冲激
  响应逐样本比较（最大误差 ~3e-6）；最早镜像之前严格为 0（无直达）。
  同时验证右听音点的四条到达，以及右声道冲激对 `src1` 的 2×2 矩阵。
  日志会打印完整的到达表，CSV 轨迹在
  `task_room/build/traces/room_move.csv`（60000 行，含 A/B/过渡三路）。
- **非法提交保留现场**（Test 2）：20 类非法配置（NaN/Inf、尺寸、声速、
  墙系数越界、源/听音点贴墙或出界、超最大路径、负帧数）逐一返回对应码且
  已提交路径表与 `RoomConfig` 逐字节不变；128 帧过渡中再次提交（含非法
  配置）一律 `BUSY`，`k` 照常推进，恰好 N 个样本后新表提交。
- **过渡权重**（Test 3）：恒定 1 信号填满延迟线后，N=8/16 逐 k 核对
  `w_new=k/(N-1)` 的精确混合（最大误差 ~5e-8）、单调性、端点纯新；
  N=0/1 下一采样即新配置。
- **移动一个听音点的连续性**（Test 4，完整 `NHHall` 链路、音乐化参数、
  固定 LFO 种子）：在 `t=1500` 以 N=320 把右耳从 `(6,6)` 移到 `(7.5,2.5)`。
  - 移动前与无移动参考厅的 wetR **逐样本完全相同（diff=0）**；
  - 未移动的左耳几何早反与无移动参考在整个过渡及之后 **max diff=0**；
  - 过渡中 `geoR_move` 与 `w_old·geoR_A + w_new·geoR_B` 最大误差
    **1.9e-9**，k=0 纯旧、k=N-1 纯新、过渡后与纯 B 完全一致；
  - 早反峰值报告显示 A/B 两套四个到达簇的位置随听音点移动而变化、
    交叉淡化轨迹连续（见日志与 CSV）；
  - 最终 wet 的窗口 RMS：移动边界能量与参考同量级、无塌陷；移动后
    ~0.33 s / ~0.67 s 长尾仍在并整体衰减；wetL 共享晚混响同样持续；
    过渡边界无异常跳变。
- **模式关闭保持原版**（Test 5）：房间提交但不使能的 `NHHall` 与全新
   pristine `NHHall` 在 8000 样本上 wetL/wetR 最大差异均为 **0**；
  baseline 探针（`task_baseline/probe.cpp`）继续通过。
- **ChucK 绑定面**：`test_chugin_query` 用 dlopen 加载真实构建的
  `NHHall.chug`（官方 `make mac` 产出的 x86_64+arm64 universal 也验证过），
  以记录式 `Chuck_DL_Query` 桩驱动 `ck_query`，确认类名、2-in/2-out
  tickf、原有 10 个参数方法与新增 10 个 room 方法全部注册，`roomSubmit`
  恰有 16 个参数。

## 环境说明

本任务沙箱内没有安装 `chuck` 可执行文件且外网被策略拒绝，因此两个 `.ck`
脚本未在本机实际由 Chuck 运行；ChucK 绑定代码已用与仓库相同的
`chuck/include/chugin.h` 以 `-std=c++11` 编译并链接为 `.chug`，且通过
`ck_query` 注册冒烟。C++ 行为测试不依赖 Chuck/声卡，可在任何有 C++11
编译器的环境直接运行 `bash task_room/run_tests.sh`；在装有 Chuck 1.5.x 的
环境中按上文命令运行 `room_headless.ck` 即可看到 `ROOM_HEADLESS_OK`。
