/**
 * The MIT License (MIT)
 *
 * Copyright (c) 2012-2018 DragonBones team and other contributors
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to
 * use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
 * the Software, and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
 * FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
 * COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
 * IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */
#ifndef DRAGONBONES_ANIMATION_CHECKPOINT_H
#define DRAGONBONES_ANIMATION_CHECKPOINT_H

#include <memory>

#include "../core/DragonBones.h"

DRAGONBONES_NAMESPACE_BEGIN

class Armature;
struct AnimationCheckpointData;

/**
 * - An in-memory checkpoint of the complete blending state of one live
 *   {@link Armature}: active animation states (playhead, fade progress, weights,
 *   layers, bone masks, timelines), the published bone and slot pose, colours,
 *   FFD deform buffers, zOrder, display selection and display controllers, the
 *   animation time scale / bone offsets / flip flags, and the pending
 *   DragonBones event queue contents for that armature.
 *
 * - Scope of support: a single armature instance from its current initialisation
 *   lifetime, with an ordinary bone hierarchy, Image or Mesh slots, bone
 *   animation, colour / display / zOrder / FFD timelines, bone masks, paused or
 *   reversed playheads, finite or infinite play times and in-flight fades.
 *   Constraints (IK), child armatures, path displays and Play actions that would
 *   start new animations are NOT supported; capturing such an armature fails and
 *   returns nullptr.
 *
 * - A checkpoint owns copies of all runtime values. It never keeps shallow
 *   copies of AnimationState / Bone / Slot / EventObject instances, so the old
 *   runtime objects may already be back in the object pool when it is restored.
 *   After a successful restore, re-obtain state pointers through
 *   Animation::getState(name); any AnimationState* obtained before the restore
 *   is invalid.
 *
 * - capture() and restore() must be called outside animation updates and event
 *   callbacks. Re-entrant calls (from inside advanceTime / an event listener /
 *   another restore), calls on another armature instance, and stale checkpoints
 *   whose armature address was recycled by the object pool fail: capture returns
 *   nullptr and restore returns false without changing the armature, its output,
 *   its pending events or the checkpoint. Checkpoints are not serialised.
 *
 * - restore() itself dispatches no events, runs no actions and advances no
 *   clock. Multiple checkpoints may be restored repeatedly and in any order.
 *
 * @version DragonBones 5.6
 * @language en_US
 */
/**
 * - 一个存活骨架实例完整混合现场的内存检查点：活动动画状态（播放头、淡入淡出进度、
 *   权重、图层、骨遮罩、时间线）、已发布的骨骼与插槽姿态、颜色、FFD 变形缓冲、
 *   zOrder、显示选择与显示控制器、动画全局倍率 / 骨 offset / flip，以及该骨架
 *   在 DragonBones 中待派发的事件队列内容。
 *
 * - 支持范围：同一轮初始化中的单个骨架实例；普通骨层级、Image/Mesh 插槽、骨动画、
 *   颜色 / 显示 / zOrder / FFD 时间线、骨遮罩、暂停或倒放、有限或无限循环以及
 *   正在进行的淡入淡出。不支持约束（IK）、子 Armature、路径显示以及会播放新动作的
 *   Play action；遇到这些配置时捕获失败并返回 nullptr。
 *
 * - 检查点自行持有所有运行时数值的副本，绝不会保留 AnimationState / Bone / Slot /
 *   EventObject 实例的浅拷贝，因此恢复时旧状态对象可以早已回到对象池。恢复成功后
 *   请通过 Animation::getState(name) 重新获取状态指针；恢复前取得的 AnimationState*
 *   均已失效。
 *
 * - capture() 与 restore() 必须在动画更新和事件回调之外调用。内部重入（在 advanceTime
 *   或事件监听器、另一次 restore 中调用）、错误实例、以及地址被对象池复用的过期检查点
 *   都会失败：capture 返回 nullptr，restore 返回 false，且不改变骨架、输出、待派发事件
 *   或检查点。检查点不做文件序列化。
 *
 * - restore() 本身不派发事件、不执行动作、不推进时钟。多个检查点可按任意顺序反复恢复。
 *
 * @version DragonBones 5.6
 * @language zh_CN
 */
class AnimationCheckpoint final
{
public:
    /**
     * - Capture the current blending state of a live armature.
     * @param armature - The armature instance to capture.
     * @returns An immutable checkpoint, or nullptr when the armature is invalid,
     *          the call is re-entrant, or the configuration is unsupported.
     * @version DragonBones 5.6
     * @language en_US
     */
    /**
     * - 捕获一个存活骨架当前的完整混合现场。
     * @param armature - 要捕获的骨架实例。
     * @returns 不可变检查点；骨架无效、内部重入或配置不受支持时返回 nullptr。
     * @version DragonBones 5.6
     * @language zh_CN
     */
    static std::shared_ptr<const AnimationCheckpoint> capture(Armature& armature);
    /**
     * - Restore this checkpoint into the same armature instance it was captured
     *   from. Accepts a checkpoint whose states were already faded out and
     *   returned to the pool, or whose armature now plays another animation.
     * @param armature - The armature instance.
     * @returns Whether the restore succeeded. On failure nothing is changed.
     * @version DragonBones 5.6
     * @language en_US
     */
    /**
     * - 将本检查点恢复回捕获它的同一个骨架实例。即使旧状态已淡出回池、当前动作已
     *   reset 或换成别的动作，也仍可恢复。
     * @param armature - 骨架实例。
     * @returns 是否恢复成功；失败时不改变任何现场。
     * @version DragonBones 5.6
     * @language zh_CN
     */
    bool restore(Armature& armature) const;

    ~AnimationCheckpoint();

private:
    AnimationCheckpoint();
    AnimationCheckpoint(const AnimationCheckpoint&) = delete;
    AnimationCheckpoint& operator=(const AnimationCheckpoint&) = delete;

    std::shared_ptr<const AnimationCheckpointData> _data;

    friend class AnimationCheckpointImpl;
};

DRAGONBONES_NAMESPACE_END
#endif  // DRAGONBONES_ANIMATION_CHECKPOINT_H
