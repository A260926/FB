公开接口（在 ass.h 声明，包含 stddef.h）：

    typedef struct ass_hit_snapshot ASS_HitSnapshot;
    typedef struct { int read_order; size_t byte_start, byte_end; } ASS_Hit;
    ASS_HitSnapshot *ass_render_hit_snapshot(ASS_Renderer *, ASS_Track *, long long now);
    int ass_hit_snapshot_query(const ASS_HitSnapshot *, int x, int y, ASS_Hit *out);
    void ass_hit_snapshot_free(ASS_HitSnapshot *);

now 与 ass_render_frame 相同，使用活跃事件的 [Start,Start+Duration)。快照覆盖配置的 frame_width × frame_height；越界、空白返回0且不改out，free(NULL)可用。输入有效但无事件/无文字也返回有效空快照。分配失败返回NULL，不能交付部分命中图。快照持有必要数据，不能借轨道 Text、GlyphInfo、ASS_Image bitmap 或 renderer。

区间是 ASS_Event.Text 的原始 UTF-8 半开字节范围。read_order来自实际事件ReadOrder，不是当前事件数组下标。连字/组合附标共属一个HarfBuzz簇时，返回该簇所有消耗源字符的最小起始到最大结束；簇内若跨过override字节，区间包含中间字节。视觉重排不能改变来源。\h与\{等转义覆盖原文两个字节，\N及换行不产生字形来源；绘图模式内容无来源。保留原有shaping策略，不能禁用连字、双向或文字合并以简化对应。

以最终屏幕像素中心对应的现有8位填充覆盖为准，填充coverage乘颜色不透明度后按 (coverage*(255-alpha)+127)/255 取整，大于0才参与。不透明度采用该时刻karaoke/淡入淡出/override的真实选择。只取fill，不取outline/shadow。按现有ASS_Image等价绘制序覆盖来源，最后一个有效fill拥有该像素；即使半透明也用最后一个，不按最大alpha选。非文字drawing的有效fill将该像素标为无来源。clip/iclip与帧裁边之后才判断有效覆盖；一个字形孔洞不能命中包围盒。背景/outline/shadow不产生或覆盖来源。位置包含move、行对齐、双向重排、缩放旋转、碰撞避让与视频边距。几何必须来自原生产整形和渲染路径；不允许把原文拆成单字逐个渲染推测来源。

调用可以重新渲染该帧，但不能改变普通渲染的图像值、图像顺序或原有碰撞历史规则。重复/倒序采样以同一renderer相同调用历史的普通路径为对照。缓存内容不得持有上一事件的来源标识。新增内部.h要被实际生产编译包含，新增.c与已有渲染/整形模块链接进同一个库。示例参数只有输出PGM路径，必须使用真实快照生成像素。测试三组至少一例，例内TASK_CHECK，使用固定fonts目录的三种字体，禁止系统字体回退。
