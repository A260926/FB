# DragonBones C++ Runtime
[中文 README](./README-zh_CN.md)
## [DragonBones common library](./DragonBones/)
## Highly suggest use [DragonBones Pro](http://www.dragonbones.com/) to create aniamtion.

## Supported engines
* [Cocos2d-x](http://cocos2d-x.org/) - [How to use DragoBones in Cocos2d-x](./Cocos2DX_3.x/)
* [SFML](https://www.sfml-dev.org/) - [How to use DragoBones in SFML](./SFML/)

## To learn more about
* [DragonBones offical website](http://www.dragonbones.com/)

## Animation checkpoints

`DragonBones/src/dragonBones/animation/AnimationCheckpoint.h` adds an in-memory
checkpoint of one live armature's complete blending scene: every active
`AnimationState` (playhead, fade progress, weights, layers, bone masks,
timelines), the published bone and slot pose, colours, zOrder, display selection
and display controllers, FFD deform buffers, the animation time scale / bone
offsets / flip flags, and the pending DragonBones event queue for that armature.
The checkpoint owns copies of all runtime values and is never serialised; the
old runtime objects may already be back in the object pool when it is restored.

```cpp
#include "dragonBones/animation/AnimationCheckpoint.h"

auto checkpoint = AnimationCheckpoint::capture(*armature);   // nullptr on failure
// ...branch away, dispose or restart animations...
if (checkpoint && checkpoint->restore(*armature))
{
    // Restored: re-obtain state pointers, the old ones are invalid.
    AnimationState* state = armature->getAnimation()->getState("walk");
}
```

* Capture and restore must be called outside animation updates and event
  callbacks; re-entrant calls, the wrong armature instance, stale checkpoints
  whose address the pool reused, and unsupported scenes all fail without
  changing the armature, its output, its pending events or the checkpoint.
* Supported: a single armature instance from its current initialisation
  lifetime, an ordinary bone hierarchy, Image/Mesh slots, bone animation,
  colour/display/zOrder/FFD timelines, bone masks, paused or reversed playheads,
  finite or infinite loops and in-flight fades. Constraints (IK), child
  armatures, path displays and Play actions that start new animations are
  rejected.
* `restore()` dispatches no events, runs no actions and advances no clock; the
  restored instance continues exactly where the captured scene left off. A
  restored instance evaluates its timelines privately so shared frame-cache
  state never hides the restored pose or leaks into other instances that share
  the same `DragonBonesData`.

A runnable example lives in `examples/animation_checkpoint.cpp`; build and run
the tests plus the example with:

```bash
bash task_support/run.sh target
```

## Online demos
[![PerformanceTest](https://dragonbones.github.io/demo/demos.jpg)](https://github.com/DragonBones/Demos)

Copyright (c) 2012-2018 The DragonBones team and other contributors.
