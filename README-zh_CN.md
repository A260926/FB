# DragonBones C++ 运行时
[README in English](./README.md)
## [DragonBones 公共库](./DragonBones/)
## 强烈建议使用 [DragonBones Pro](http://www.dragonbones.com/) 制作动画。

## 支持的引擎
* [Cocos2d-x](http://cocos2d-x.org/) - [如何在 Cococs2d-x 中使用 DragonBones](./Cocos2DX_3.x/)
* [SFML](https://www.sfml-dev.org/) - [如何在 SFML 中使用 DragonBones](./SFML/)

## 了解更多
* [DragonBones 官网](http://www.dragonbones.com/)

## 动画检查点

`DragonBones/src/dragonBones/animation/AnimationCheckpoint.h` 为单个存活骨架提供
完整混合现场的内存检查点：所有活动 `AnimationState`（播放头、淡入淡出进度、权重、
图层、骨遮罩、时间线）、已发布的骨骼与插槽姿态、颜色、zOrder、显示选择与显示
控制器、FFD 变形缓冲、动画全局倍率 / 骨 offset / flip，以及该骨架待派发的
DragonBones 事件队列。检查点自行持有所有运行时数值的副本，不做文件序列化；恢复时
旧运行时对象可以早已回到对象池。

```cpp
#include "dragonBones/animation/AnimationCheckpoint.h"

auto checkpoint = AnimationCheckpoint::capture(*armature);   // 失败返回 nullptr
// ...分支播放、释放或重新开始动画...
if (checkpoint && checkpoint->restore(*armature))
{
    // 恢复成功：重新获取状态指针，旧指针已失效。
    AnimationState* state = armature->getAnimation()->getState("walk");
}
```

* 捕获与恢复必须在动画更新和事件回调之外调用；内部重入、错误骨架实例、地址被
  对象池复用的过期检查点以及不受支持的现场都会失败，且不改变骨架、输出、待派发
  事件或检查点。
* 支持：同一轮初始化中的单个骨架实例、普通骨层级、Image/Mesh 插槽、骨动画、
  颜色 / 显示 / zOrder / FFD 时间线、骨遮罩、暂停或倒放、有限或无限循环以及正在
  进行的淡入淡出。约束（IK）、子 Armature、路径显示以及会播放新动作的 Play action
  会被拒绝。
* `restore()` 不派发事件、不执行动作、不推进时钟；恢复后的实例会从捕获现场继续。
  恢复后的实例私有地求值时间线，共享帧缓存既不会遮住恢复的姿态，也不会污染共享
  同一 `DragonBonesData` 的其他实例。

可运行示例见 `examples/animation_checkpoint.cpp`；编译并运行测试与示例：

```bash
bash task_support/run.sh target
```

## 在线示例
[![PerformanceTest](https://dragonbones.github.io/demo/demos.jpg)](https://github.com/DragonBones/Demos)

Copyright (c) 2012-2018 The DragonBones team and other contributors.
