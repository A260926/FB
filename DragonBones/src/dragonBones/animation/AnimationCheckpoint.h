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
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef DRAGONBONES_ANIMATION_CHECKPOINT_H
#define DRAGONBONES_ANIMATION_CHECKPOINT_H

#include "../DragonBonesHeaders.h"

#include <memory>
#include <map>
#include <string>
#include <vector>

DRAGONBONES_NAMESPACE_BEGIN

class AnimationCheckpoint;

/**
 * - A re-entrable memory checkpoint of the full animation mixing scene of an Armature.
 *
 * The checkpoint owns deep copies of everything it needs. Nothing is serialized to
 * files and no pointer (except pointers to shared, caller-kept DragonBonesData assets)
 * to the live runtime objects is retained. Multiple checkpoints can be restored in any
 * order and any number of times. The cost of one capture or restore only depends on the
 * number of bones, slots, active AnimationStates and their timelines; it never depends on
 * how many loops have already played.
 *
 * Support scope (capture is rejected, returning an empty pointer, whenever the live
 * scene leaves it):
 * - Plain bone hierarchies, Image and Mesh slots, bone animation, slot color, display
 *   switching, zOrder timelines, FFD/deform, bone masks, pause, reverse playback,
 *   finite or infinite play times, fade in / fade out blending on multiple layers.
 * - Not supported and therefore rejected: constraints (IK), child Armatures, path
 *   displays, and any Play action (frame/armature default action) that would start a new
 *   animation.
 *
 * Lifetime / identity rules:
 * - A checkpoint only restores onto the very same living Armature instance and the same
 *   initialization generation it was captured on. After Armature::dispose() the object
 *   may return to the pool and be reinitialized at the same address; the generation
 *   changes, so such a checkpoint is always rejected even when the address matches.
 * - AnimationState objects are allowed to be rebuilt. Pointers obtained before a restore
 *   (including AnimationState* carried by queued events) must not be used afterwards;
 *   call Animation::getState(name) again and use the fresh pointer. The checkpoint
 *   itself re-links queued events to the rebuilt states internally.
 * - Shared DragonBonesData, packed arrays and shared cache configuration are never
 *   modified. The restored instance may evaluate through a private uncached path, but
 *   stale cachedFrameIndices can never mask the restored pose and shared cache frames
 *   are never polluted.
 *
 * Calling rules:
 * - capture()/restore() must be called outside Armature::advanceTime() and outside event
 *   callbacks. Re-entrant calls from inside an update or a callback are rejected.
 * - capture() never mutates the live scene. restore() dispatches no callback, runs no
 *   action and advances no clock. On failure the live scene, outputs, queued events and
 *   the checkpoint are all left untouched; other objects in the pools are not affected.
 * - The caller keeps the assets and external display objects alive and structurally
 *   unchanged for the whole life of the checkpoint.
 *
 * @version DragonBones 5.7
 * @language en_US
 */
/**
 * - 可反复回到的动画混合现场内存检查点。
 *
 * 检查点自持全部所需状态的深拷贝，不做文件序列化，除共享资产（DragonBonesData）的
 * 只读指针外不保留运行时对象指针。多个检查点可以任意顺序、任意次数恢复；一次捕获或
 * 恢复的开销只与骨、槽、活动 AnimationState 及其时间线数量有关，与已经播放的圈数无关。
 *
 * 支持范围（现场超出范围时 capture 返回空指针）：
 * - 普通骨层级、Image/Mesh 槽、骨动画、槽颜色、显示切换、zOrder 时间线、FFD 变形、
 *   骨遮罩、暂停、倒放、有限或无限循环以及多层淡入淡出混合。
 * - 不支持并拒绝捕获：约束（IK）、子 Armature、路径显示，以及任何会播放新动作的
 *   Play action（帧动作/骨架默认动作）。
 *
 * 寿命与身份规则：
 * - 检查点只能恢复到捕获它的同一个存活 Armature 实例、同一轮初始化上。dispose() 后
 *   对象可能回池并在同一地址重新初始化，代际编号已变化，即使地址相同也必须拒绝。
 * - 允许重建 AnimationState 对象。恢复前取得的指针（包括待派发事件携带的
 *   AnimationState*）恢复后不得继续使用，应重新调用 Animation::getState(name) 获取；
 *   检查点内部会把队列事件重新关联到重建后的真实状态。
 * - 共享 DragonBonesData、packed 数组与共享缓存配置绝不修改；恢复后的实例可走私有的
 *   未缓存求值路径，但陈旧 cachedFrameIndices 不会遮住恢复姿态，也不会污染共享帧。
 *
 * 调用规则：
 * - capture()/restore() 必须在 Armature::advanceTime() 与事件回调之外调用；更新或回调
 *   内部的重入调用会被拒绝。
 * - capture() 不改变现场；restore() 不派发回调、不执行动作、不推进时钟。失败时当前
 *   状态、输出、待派发事件与检查点均保持不变，也不影响对象池中的其他对象。
 * - 调用方负责在检查点生命周期内保持资产与外部显示对象存活且结构不变。
 *
 * @version DragonBones 5.7
 * @language zh_CN
 */
class AnimationCheckpoint
{
public:
    /**
     * - Capture the full current animation scene of the armature.
     * @returns The immutable checkpoint, or an empty shared_ptr when the armature is
     * disposed, the scene uses an unsupported feature, or the call is re-entrant.
     * @language en_US
     */
    /**
     * - 捕获骨架当前的完整动画现场。
     * @returns 不可变检查点；骨架已释放、现场包含不支持的特性或调用重入时返回空指针。
     * @language zh_CN
     */
    static std::shared_ptr<const AnimationCheckpoint> capture(Armature& armature);
    /**
     * - Restore the captured scene onto the same living armature instance.
     * @returns true on success; false (without mutating anything) on a wrong armature,
     * stale generation, re-entrant call, structural change or unsupported scene.
     * @language en_US
     */
    /**
     * - 将捕获现场恢复到同一个存活骨架实例上。
     * @returns 成功返回 true；错误实例、过期代际、重入、结构变化或不支持的现场返回
     * false，且不修改任何内容。
     * @language zh_CN
     */
    bool restore(Armature& armature) const;

private:
    struct StateSnapshot;
    struct BoneSnapshot;
    struct SlotSnapshot;
    struct EventSnapshot;

public:
    /**
     * - Construction passkey: only AnimationCheckpoint itself can mint a token, so
     * the public constructor is effectively reachable only through capture().
     */
    struct Token
    {
    private:
        Token() = default;
        friend class AnimationCheckpoint;
    };

    explicit AnimationCheckpoint(Token);
    ~AnimationCheckpoint();

    static EventObject* _buildEvent(
        const EventSnapshot& snapshot, Armature& armature,
        const std::map<std::string, AnimationState*>& stateByName
    );

    bool _capture(Armature& armature);
    bool _restore(Armature& armature) const;
    bool _isSupported(const Armature& armature) const;
    bool _validate(const Armature& armature) const;
    static bool _isReentrant(const Armature& armature);

    Armature* _armature;
    const ArmatureData* _armatureData;
    unsigned _armatureHash;
    unsigned _generation;

    bool _flipX;
    bool _flipY;
    bool _slotsDirty;
    bool _zOrderDirty;
    float _animationTimeScale;

    std::vector<BoneSnapshot> _bones;
    std::vector<SlotSnapshot> _slots;
    std::vector<StateSnapshot> _states;
    std::vector<EventSnapshot> _events;
    std::vector<EventSnapshot> _actions;
    std::string _lastStateName;
};

DRAGONBONES_NAMESPACE_END
#endif // DRAGONBONES_ANIMATION_CHECKPOINT_H
