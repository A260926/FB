# Horde3D 相位同步组（Phase Synchronization Group）

相位同步组用于把走路、跑步、侧移等**步长不同、落脚间隔不同**的动画锁到同一条相位上。
组内没有“主动作”：相位速度由组内所有动作当前的权重共同决定，再把同一相位按各动作自己的
标记（marker）区间映射回各自的动画时间。

实现位于 `Horde3D/Source/Horde3DEngine/egPhaseSync.h` / `egPhaseSync.cpp`，并接入
`AnimationController` 与 `ModelNode` 的实际动画/几何更新。不依赖窗口或 GPU，C++14 即可。

## 公开接口

```cpp
bool  ModelNode::configurePhaseSync( const PhaseSyncConfig &config );
bool  ModelNode::applyPhaseSync( double seconds );
double ModelNode::getPhaseSyncPhase() const;
void  ModelNode::clearPhaseSync();
```

配置结构（定义在 `egPhaseSync.h`）：

```cpp
struct PhaseSyncClip { int stage; AnimationResource *animation; double fps;
                       std::vector<double> markers; };
struct PhaseSyncKey  { double seconds; std::vector<double> weights; };
struct PhaseSyncConfig { double initialPhase;
                         std::vector<PhaseSyncClip> clips;
                         std::vector<PhaseSyncKey>  keys; };
```

## 单位与时间/相位定义

- 所有时间一律以**秒**为单位；`fps` 仅用于把动画时间换算成控制器使用的帧序号
  （控制器 stage time = 动画时间(秒) × fps）。
- 每个动作至少两帧。帧数为 N、采样率为 fps 时，周期为 `(N-1)/fps`，末帧就是周期端点，
  **不**额外添加“末帧回到首帧”的一段。
- `markers` 以秒为单位：第一项必须是 0，最后一项必须等于周期，中间项严格递增。
  所有动作的区间数 M 必须相同。
- 展开相位 q 的整数部分表示标记区间，q 每增加 M 走完一圈：
  `k = floor(q) mod M`，`f = q - floor(q)`，
  当前动作时间 = `markers[k] + f * (markers[k+1] - markers[k])`。
- `initialPhase` 必须有限且非负。配置成功后相位即取该值，但可见姿态暂不改变；
  第一次 `applyPhaseSync`（包括 0 秒）才会真正提交 stage 与姿态。

## 权重键与相位速度

- 权重键从 0 秒开始、秒数严格递增；每个键的权重数等于动作数，权重有限且非负。
- 键之间线性插值，最后一个键之后保持末值不变。
- 记当前标记区间长度为 `d_i`、瞬时权重为 `w_i`，则

  ```
  dq/dt = sum(w_i) / sum(w_i * d_i)
  ```

  引擎对权重仿射、区间固定的每一段做**闭式积分**（含对数项），并在标记边界和权重键边界
  处精确分段，而不是用末时刻权重或平均周期近似。
- 总权重为 0 时相位冻结；权重恢复后从冻结处继续前进。
- `applyPhaseSync` 接受从起点算起的绝对秒数 `0..30`，允许倒查和重复调用。每次查询都从
  同一初值重新积分，因此结果确定；拆分查询与直接查询结果一致。

## 资源寿命

- 配置时会**复制**所有标记与权重键；动画资源通过引擎的智能指针（`PAnimationResource`）
  保留一份引用，即组本身持有资源所有权。调用方随后释放自己的资源句柄
  （`h3dRemoveResource` + `h3dReleaseUnusedResources`）后，组仍可正常工作。
- 两个模型可以共享同一个 `AnimationResource`：每个模型持有独立的 `PhaseSyncGroup`、
  stage 状态和几何副本，互不修改对方状态。

## 组内阶段（stage）限制

- 阶段号在 `0..15` 内，同一配置中不得重复，且配置时这些阶段必须尚未被该模型使用，
  否则配置失败且不改动任何现有状态。
- 组内 stage 全部使用**同一层级、非加性（non-additive）、作用于全骨架**（无 startNode
  掩码）的动画；姿态混合仍走引擎既有的层级 TRS 混合、静止缺轨、常量轨、morph 与
  软件蒙皮生产路径，不提取也不额外添加根运动。
- 配置成功并首次 apply 后，普通 API（`h3dSetupModelAnimStage` /
  `h3dSetModelAnimParams`，即 `ModelNode::setupAnimStage` / `setAnimParams`）不能改写
  组内阶段；组外阶段照常使用。
- `clearPhaseSync` 释放组内阶段，使其可重新设置，但**不改变当前已经显示的姿态**。
- 配置失败或查询非法（秒数越界、非有限值）时，配置、阶段、相位、骨姿与顶点全部保持原样。

## FastAnimation

`FastAnimation` 选项保持原有定义。数值插值检查在该选项关闭（0）时运行，此时控制器会做
帧间四元数/平移/缩放插值；开启时走取整帧的快速路径。

## 构建与运行

```bash
bash task_support/run.sh baseline   # 既有动画/蒙皮基线
bash task_support/run.sh target     # 强制编译新头/源、固定 API 消费者、四组用例与示例并联跑
```

- 用例：`tests/phase_sync.cpp`（clock、mapping、pipeline、lifecycle 四组，无 main，
  由 `task_support/driver.c` 驱动，数值断言使用 `TASK_CHECK`）。
- 无窗口示例：`examples/phase_sync.cpp`，通过断言后打印 `PHASE_SYNC_DEMO_OK`。
