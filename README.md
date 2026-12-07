SoLoud 固定源码精简包。生产 core 与 NULLDRIVER 原样保留，许可证见 LICENSE。
需要 C++17 编译器、ar、bash 和系统线程库。bash task_support/run.sh baseline 编译生产路径并运行已有能力对照；不打开设备。task_support/signal.hpp 是可识别左右声道的持续测试输入和有历史的真实 Filter 实现，不替代混音器。
新增生产 .cpp 放在 src/core 下会被构建脚本编入。

## 输出交付游标（OutputCursor）

试听面板需要显示“真正送到输出端的素材位置”，而不是解码器已经预读到哪里。
SoLoud 的 Bus 会预先混好一块 PCM（512 帧），在这块声音放完前暂停子声源，
缓存里的旧声音仍会继续输出；解码器/重采样的读取位置因此始终领先于实际听到的位置。

新增的 `SoLoud::OutputCursor` 描述某个普通（非 Bus）声部最近一次**真正交给根输出**
的帧在其原始源中的零基整数帧号：

- `bool hasOutput`：是否已有该声部的来源帧抵达根输出；尚无任何来源帧时查询仍成功，
  此时 `hasOutput=false`，`sourceFrame=0`、`sourceSeconds=0`。
- `unsigned long long sourceFrame`：最近交付帧对应的原始源帧号。POINT 重采样取现有
  20 位定点坐标的整数部分；经过多层 Bus 时逐层、各自独立取整追溯缓存帧，
  而不是把多个比例先相乘再统一取整。
- `double sourceSeconds = sourceFrame / 该声部的原始采样率`。

游标只随已混好的 PCM 推进：只有真实交付才更新；一次 mix 末尾若没有该声部的来源帧，
保留上一次的交付值。源返回的零样本仍是合法来源（不靠 PCM 是否非零判断）；延迟空白与
inaudible-must-tick 分支只消费、不交付，不会发布新游标。暂停直连根输出的 Bus 时整棵
子树没有声音抵达根，游标冻结（即使 `getStreamTime` 仍在变化）；只暂停嵌套 Bus 或普通
子声源时，祖先 Bus 中已混好的缓存会继续交付，游标继续反映这些来源直到缓存耗尽。
修改普通源的正相对播放速度只影响之后新生成的声音，旧缓存的帧号不会用新速度重算。

### 与原播放时钟的区别

- `getStreamTime()` / `getStreamPosition()` 反映声部自身的播放时钟（受暂停、相对播放
  速度、混音节拍影响），是“这个声部认为自己播了多久”，可能领先于实际听到的内容，
  含义保持不变。
- `getOutputCursor()` 反映“根输出端实际已经放出到这个源的哪一帧”，跟随已混好的 PCM
  与多层缓存，预读、暂停、Bus 缓存都不会让它提前或回退。
- `getOutputStreamTime()` 是根输出自身的时钟：自最近一次成功 `init` 的零点起，按各段
  实际输出帧数 / 该段根采样率累计；静音和暂停也继续计时，采样率切换本身不加时间，
  `deinit` 后归零。

## 调用顺序

输出跟踪与现场输出率切换仅用于 NULLDRIVER，且必须在固定路由建立之后、第一次 mix 之前启用：

1. `Soloud::init(..., Soloud::NULLDRIVER, ...)`。
2. 完成全部 `play`、Bus 路由、`setResampler(RESAMPLER_POINT)`、滤镜、`setDelaySamples`
   等固定配置（本范围不支持播放中加声部、换路由或换滤镜）。
3. 调用 `prepareOutputTracking()` 准备跟踪资源。同一配置重复调用无副作用；第一次 mix
   之后再调用返回 `INVALID_PARAMETER`。未启用时保留原混音与查询行为，不另开播放器、
   不从应用层重放声音。
4. 在两次 mix 之间调用 `setOutputSamplerate(rate)` 切换根输出率，`rate` 仅接受
   32000、44100、48000、96000。成功后 `getBackendSamplerate()` 更新；源格式、每层 Bus
   的采样率、分数源坐标、512 帧缓存和滤镜实例全部保留，下一批输出按新根率取样，
   不重播、不清缓存、不统一改各 Bus 的率。未初始化、未启用跟踪或非法参数返回
   `INVALID_PARAMETER`，其他已初始化后端返回 `NOT_IMPLEMENTED`；同率重复设置成功且无副作用。
5. 每次 `mix` / `mixSigned16` 之后用 `getOutputCursor(handle, &cursor)` 查询交付游标。

跟踪按完整播放句柄绑定：普通声组（voice group）、Bus 句柄、过期句柄、空输出指针均返回
`INVALID_PARAMETER` 且不修改输出参数；显式 `stop` 使旧句柄失效，下一轮 init/play 的槽位
复用也不会发布旧来源。

## 示例与测试

- `examples/output_rate.cpp <csv 路径>`：用 `Signal(48000,2)`、POINT、默认声像与单位音量、
  `setPostClipScaler(1)`、不预热，依次在 48k 输出 513 帧、44.1k 输出 257 帧、32k 输出
  701 帧，写三行 `rate,frames,outputSeconds,sourceFrame,lastLeft,lastRight`。
- `tests/output_rate.cpp`：注册 `phase`、`cursor`、`clock`、`lifetime` 四组用例，全部经过
  真实 `Soloud::mix` / `mixSigned16`，用独立的 POINT/512 帧缓存参考模型核对实际 PCM 与
  公开游标属于同一源帧，并读回示例生成的 CSV 复核累计时间、源帧与末帧 PCM。
- `bash task_support/run.sh target` 编译生产代码、测试与示例，重新生成
  `.task-build/rate-switch.csv`，再运行四组测试及既有 baseline 对照。
