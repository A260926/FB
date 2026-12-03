# potpack

A tiny JavaScript library for packing 2D rectangles into a near-square container,
which is useful for generating CSS sprites and WebGL textures. Similar to [shelf-pack](https://github.com/mapbox/shelf-pack),
but static (you can't add items once a layout is generated), and aims for maximal space utilization.

A variation of algorithms used in
[rectpack2D](https://github.com/TeamHypersomnia/rectpack2D) and
[bin-pack](https://github.com/bryanburgers/bin-pack),
which are in turn based on
[this article by Blackpawn](http://blackpawn.com/texts/lightmaps/default.html).

## [Demo](https://mapbox.github.io/potpack/)

## Example usage

```js
import potpack from 'potpack';

const boxes = [
    {w: 300, h: 50},
    {w: 100, h: 200},
    ...
];

const {w, h, fill} = potpack(boxes);
// w and h are resulting container's width and height;
// fill is the space utilization value (0 to 1), higher is better

// potpack mutates the boxes array: it's sorted by height,
// and box objects are augmented with x, y coordinates:
boxes[0]; // {w: 300, h: 50,  x: 100, y: 0}
boxes[1]; // {w: 100, h: 200, x: 0,   y: 0}
```

## Install

Install with NPM: `npm install potpack`.

Potpack is provided as a ES module, so it's only supported on modern browsers, excluding IE:

```html
<script type="module">
import potpack from 'https://cdn.skypack.dev/potpack';
...
</script>
```

In Node, you can't use `require` — only `import` in ESM-capable versions (v12.15+):

```js
import potpack from 'potpack';
```

## 联合关联图集（多通道共用一套 UV）

除了上面的一次性 `potpack(boxes)` 接口（行为保持不变），本仓库新增了
`packJointAtlases(spec)`，用于把一组**固定尺寸、互相关联**的图集页
（例如 2 倍像素密度的底色页、各自带块压缩规格和留边的法线页 / 粗糙度页）
作为一个整体联合放置，让同一材质在所有通道上共用一套 UV。

- 入口：`import {packJointAtlases, verifyJointLayout} from './index.js'`，
  也可以用默认导入上的 `potpack.jointPack(spec)`；实现位于 `jointpack.js`，无依赖。
- 可运行示例：`node examples/joint-atlas.mjs`（自带断言与逐通道几何复核）。
- 自检：`node task_support/joint_check.mjs` 或 `npm run check:joint`；
  测试：`npm run test:joint`（`test/jointpack.test.mjs`，node:test）。

### 输入契约

```js
const result = packJointAtlases({
    base: {width: 600, height: 600},          // 基准页宽高（基准像素）
    channels: [
        {id: 'albedo',    scale: 2, blockW: 1, blockH: 1}, // 相对基准的正整数倍数 + 横/纵压缩块
        {id: 'normal',    scale: 1, blockW: 4, blockH: 4}, // BC5
        {id: 'roughness', scale: 1, blockW: 6, blockH: 5}, // ASTC 风格非方形块
    ],
    materials: [
        {
            id: 'mat_hero',                   // 失败时按此 ID 返回
            width: 200, height: 160,          // 基准内容尺寸（基准像素）
            rotatable: false,                 // 是否允许统一的 90° 转向
            padding: {                        // 各通道四边留边，单位为“该通道像素”
                albedo:    {left: 4, right: 4,  top: 24, bottom: 24},
                normal:    {left: 20, right: 12, top: 4,  bottom: 4},
                roughness: {left: 6, right: 6,  top: 5,  bottom: 5},
            },
            // padding 也可以写成与 channels 同序的数组：[{...}, {...}, {...}]
        },
        // ...
    ],
});
```

通道页的像素尺寸固定为 `base.width * scale` × `base.height * scale`。

### 约束如何满足

1. **一个共享基准内容框**：每个材质只在基准坐标中放置一次 `base: {x, y, w, h}`
   （旋转时宽高互换）。各通道内容框 = 基准框 × 该通道整数 `scale`，
   回到基准坐标完全重合，因此 `result.placements[i].uv` 就是所有通道的共同 UV
   （结果里每个通道也带自己算出的 `channels[id].uv`，数值逐分量相等）。
2. **90° 转向全通道一致、留边同步旋转**：旋转标记是材质级的，所有通道共用；
   四边留边按 y-down 坐标系的顺时针 90° 循环
   `{left: bottom, right: top, top: left, bottom: right}`
   （`rotatePaddingCW` 导出了同一映射，几何校验按此复核）。
3. **占用框按通道网格对齐**：先由“内容框 + 该通道（旋转后的）四边留边”得到
   `padded` 框，再向外吸附到该通道的 `blockW` / `blockH` 网格得到
   `occupied` 框——四条边都是块尺寸的整数倍，且占用框包含完整留边；
   吸附产生的外侧余量就是允许的对齐空边。因此不同通道的占用框尺寸可以不同。
4. **页内互不重叠**：放置时对每个通道分别做占用框碰撞与页界检查；
   `verifyJointLayout(spec, result)` 会独立重算并校验全部不变量
   （基准重合、UV 一致、留边旋转、网格四边、页界、包含留边、逐通道两两不重叠、
   输入顺序）。
5. **失败返回 ID**：贪心按输入顺序放置（先不转、再统一转 90°，锚点候选 +
   整数格点兜底扫描，不追求全局最优）。找不到可行位置的材质不会中断其余材质，
   其 ID 放在 `result.failed`（另有 `failedDetails` 含原因）；
   `result.ok === result.failed.length === 0`。
6. **不改写输入**：不排序、不增写 `x/y`，`spec.channels` / `spec.materials`
   及所有字段保持原样，`placements` 按输入顺序排列并带 `index`。

### 输出结构（摘要）

```js
result.ok;                 // 所有材质是否都已放置
result.placements[0] = {
    id, index, rotated,
    base: {x, y, w, h},          // 共享基准内容框
    uv:   {u0, v0, u1, v1},      // 共同 UV（左上原点；如需左下原点请把 v 换成 1-v）
    channels: {
        albedo: {
            content:  {x, y, w, h},  // 通道像素内容框（= base × scale）
            padding:  {left, right, top, bottom}, // 旋转后的有效留边
            padded:   {x, y, w, h},  // 内容 + 留边（吸附前）
            occupied: {x, y, w, h},  // 网格对齐的实际占用框
            uv:       {u0, v0, u1, v1},
        },
        // normal / roughness ...
    },
};
result.failed;             // 未能放置的材质 ID 列表（输入顺序）
result.stats.channels;     // 各通道页尺寸与占用面积利用率
```

`examples/joint-atlas.mjs` 中的示例特意构造了一组材质，使 `mat_hero`
**横向最严格的留边来自低分辨率法线页（scale=1）、纵向最严格的留边来自
高分辨率底色页（scale=2）**，并包含一个固定窄页 `mat_beam`：未旋转时
400 宽超出 240 的基准页，只有所有通道同向旋转 90° 后才能放下；脚本会打印
每层的内容框、占用框与共同 UV，并对旋转页的每个通道逐条输出几何检查结果，
还会用“禁止转向”的对照运行证明该页确实只能靠同向旋转放入。

