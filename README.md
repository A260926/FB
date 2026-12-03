# DragonBones C++ Runtime
[中文 README](./README-zh_CN.md)
## [DragonBones common library](./DragonBones/)
## Highly suggest use [DragonBones Pro](http://www.dragonbones.com/) to create aniamtion.

## Supported engines
* [Cocos2d-x](http://cocos2d-x.org/) - [How to use DragoBones in Cocos2d-x](./Cocos2DX_3.x/)
* [SFML](https://www.sfml-dev.org/) - [How to use DragoBones in SFML](./SFML/)

## To learn more about
* [DragonBones offical website](http://www.dragonbones.com/)

## Online demos
[![PerformanceTest](https://dragonbones.github.io/demo/demos.jpg)](https://github.com/DragonBones/Demos)

## Animation checkpoint (re-entrable in-memory scene snapshots)

`dragonBones/animation/AnimationCheckpoint.h` adds a memory checkpoint of an
armature's full animation mixing scene. It captures the active
`AnimationState`s (layer/group, fade in/out progress, playhead, loop scene,
bone mask), the published bone and slot poses (display choice, color, zOrder,
mesh FFD), the armature/animation scalars, flip state and the events still
queued for the next `DragonBones::advanceTime()`.

### Usage

```cpp
#include "dragonBones/animation/AnimationCheckpoint.h"

// Take a checkpoint outside any advanceTime()/event callback. Capture never
// mutates the live scene and returns nullptr when the scene is unsupported.
auto checkpoint = dragonBones::AnimationCheckpoint::capture(armature);

// ... play preview branches, swap/reset animations, cross loop boundaries ...

// Rewind any number of times, in any order, onto the same living armature.
// No callback is dispatched, no action is executed and no clock is advanced.
if (!checkpoint->restore(armature)) {
    // wrong armature, stale generation after pool reuse, or re-entrant call
}
```

Run `bash task_support/run.sh target` to compile everything and execute the
checkpoint tests (`tests/animation_checkpoint.cpp`), the standalone example
(`examples/animation_checkpoint.cpp`) and the original runtime baseline.

### Scope and guarantees

* Supported: plain bone hierarchies, Image/Mesh slots, bone animation, slot
  color, display switching, zOrder timelines, sparse FFD, bone masks, pause,
  reverse playback, finite/infinite loops and multi-layer fade in/out.
* Rejected (capture returns nullptr): constraints (IK), child armatures, path
  displays, and Play actions that would start another animation.
* A checkpoint is bound to one living armature instance and one initialization
  generation. After `dispose()` the storage can be reused from the pool at the
  same address, but the generation token changes and restore is refused.
* The checkpoint owns deep copies and keeps no runtime object pointers (only
  read-only pointers to the shared, caller-kept `DragonBonesData`). Old
  `AnimationState*` values, including those carried by queued events, are
  invalid after restore; call `Animation::getState(name)` again. Queued events
  are re-linked to the rebuilt states internally.
* Shared `DragonBonesData`, packed arrays and cache configuration are never
  modified. A restored instance evaluates through a private uncached path, so
  stale `cachedFrameIndices` cannot mask the restored pose and shared cache
  frames are never polluted; sibling armatures keep using the shared cache.
* Capture/restore cost depends only on the number of bones, slots, active
  states and their timelines — never on how many loops have already played.
  Re-entrant calls from inside `advanceTime()` or an event callback are
  rejected, and a failed restore leaves the live scene untouched.

Copyright (c) 2012-2018 The DragonBones team and other contributors.
