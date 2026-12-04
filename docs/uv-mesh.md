# UV / RGBA 角属性与索引网格导出

本仓库在原版 [csg.js](../csg.js) 的 BSP 布尔流程上增加了两件事：

1. 每个多边形角（corner）上的 `uv`（二维）与 `color`（四通道线性 RGBA）在
   切分、克隆、翻面和连续布尔中完整保留；
2. `CSG.exportIndexedMesh()` 把结果多边形三角化并导出为**索引三角网格**，
   去重键包含位置、法线、属性存在性与属性值，而不是只按位置合并。

无浏览器示例：

```sh
node examples/groove-uv.cjs     # 打印接缝 UV 与切面交点插值，并内置断言
node test/uv-color.test.cjs      # 19 项零依赖检查（含 vm 加载路径）
node task_support/baseline.cjs   # 原始基线冒烟测试
```

## 1. 给角带上 UV 和颜色

`CSG.Vertex(pos, normal, uv, color)` 的前两个参数与原版完全一致，只传坐标和
法线时行为不变（`uv`、`color` 为 `null`）。第三、四个参数可选，支持多种写法：

```js
var v = new CSG.Vertex(
  [0, 0, 0],            // pos（数组 / {x,y,z} / CSG.Vector 均可）
  [0, 0, 1],            // normal
  [0.25, 0.5],          // uv：[u,v]，也接受 {u,v} / {x,y} / CSG.Vector
  [1, 0, 0, 1]          // color：线性 RGBA，也接受 {r,g,b,a}；3 通道默认 alpha=1
);

// 也可以传一个属性对象，或在构造后直接赋值：
new CSG.Vertex(p, n, { uv: [0, 0], color: [1, 1, 1, 1] });
var v2 = new CSG.Vertex(p, n);
v2.uv = { u: 0, v: 1 };
v2.color = { r: 1, g: 0, b: 0 };   // alpha 缺省为 1
```

属性是**每个角各自持有**的：同一个空间点在 UV 接缝两侧、硬边两侧或不同材质
的面上可以是不同的 `Vertex`，csg 的 BSP 从不按位置合并顶点。

### BSP 切分时的插值规则

`Plane.splitPolygon()` 在跨平面的边上用交点参数 `t` 调用
`vi.interpolate(vj, t)`（`t = (w - n·vi) / n·(vj - vi)`，与原版相同）。
新增角的属性规则：

- 位置、法线：沿用原版线性插值；
- `uv` / `color`：**只有该边同一多边形的两个端点都带有该属性**时才按 `t`
  线性插值；任一端缺失，新角的该属性就是 `null`（UV 与颜色各自独立判定）；
- `clone()` 复制属性数组（值拷贝）；
- `flip()` 只反转法线（`normal.negated()`）并由 `Polygon.flip()` 反转绕序；
  UV/颜色属于“角身份”数据，翻面后仍对应同一个角，不做任何变换。

### 材质 ID

沿用 csg 原有的 `polygon.shared` 约定，并在所有切分/克隆路径上透传：

```js
new CSG.Polygon(vertices, { materialId: 1 });   // 推荐
new CSG.Polygon(vertices, 7);                     // shared 本身就是 id
new CSG.Polygon(vertices, { material: 'groove' });// 也认 material/materialIndex/id
polygon.materialId = 42;                          // 直接属性（clone/split 也会保留）
```

差集 `A.subtract(B)` 中新暴露的槽壁来自 cutter `B` 的多边形碎片，因此它们保留
`B` 一侧的 `shared.materialId` 与角 UV/颜色；布尔流水线中的两次
`invert()` 会按 CSG 语义把这些面的法线与绕序反转。

### 不修改输入

`union/subtract/intersect` 一开始就对两个输入做深克隆（`CSG.clone()` →
`Polygon.clone()` → `Vertex.clone()`，属性数组逐值复制），所有翻面与切分都
发生在工作树上。连续两次布尔后，原始积木、两个 cutter 以及第一次结果都保持
不变（示例与测试用 JSON 快照断言）。

## 2. 索引三角网格导出

```js
var mesh = result.toIndexedMesh();          // 实例方法
// 或 CSG.exportIndexedMesh(result.polygons) / CSG.toIndexedMesh(result)
```

返回对象：

| 字段 | 内容 |
| --- | --- |
| `positions` | `Float32Array`，每顶点 3 分量 xyz |
| `normals` | `Float32Array`，每顶点 3 分量 |
| `uvs` | `Float32Array`，每顶点 2 分量；缺失 UV 处填 `(0,0)` |
| `colors` | `Float32Array`，每顶点 4 分量 RGBA；缺失颜色处填白色 |
| `uvPresent` / `colorPresent` | `Uint8Array`，该角是否真实带有属性（去重键的一部分） |
| `indices` | `Uint16Array`（顶点数 ≤ 65535）或 `Uint32Array` |
| `indexType` | `'Uint16Array'` / `'Uint32Array'` |
| `vertices` | 去重后的规范角记录 `{ index, position, normal, uv, color }`（缺失为 `null`） |
| `triangles` | `[[i0,i1,i2], ...]`，扇面三角化，保持多边形绕序 |
| `triangleMaterials` | 每个三角形的材质 ID |
| `groups` | 按材质连续的索引区间 `{ materialId, start, count, byteOffset, triangleStart, triangleCount }`，可直接用于多次 `drawElements` |
| `materials` | 首次出现顺序的材质 ID 列表 |
| `stats` | `{ polygons, triangles, corners, vertices }` |

去重键 = 位置 + 法线 + UV 存在位与数值 + 颜色存在位与数值（精确比较；
`options.precision` 可只对键做小数舍入，不影响写出的数值）。因此：

- 位置/法线/属性完全相同的角共享一个索引；
- 同一空间点上 UV 接缝、硬边法线或属性存在性不同的角**不会**被合并；
- 材质不进入角键，而是通过 `groups` / `triangleMaterials` 保留，同一索引
  顶点可被不同材质组的三角形引用。

WebGL 绘制示意：

```js
gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, mesh.indices, gl.STATIC_DRAW);
for (const g of mesh.groups) {
  gl.uniform1f(uMaterial, g.materialId);
  gl.drawElements(gl.TRIANGLES, g.count,
    mesh.indexType === 'Uint32Array' ? gl.UNSIGNED_INT : gl.UNSIGNED_SHORT,
    g.byteOffset);
}
```

## 3. 示例场景

`examples/groove-uv.cjs` 构造一个带图集 UV 接缝的积木（`radius=[2,1,1]`，
六个面各占一个图集岛，公共角 `Q=(2,1,1)` 上有三套不同 UV/法线），然后：

- 从顶面 `y=+1` 切槽 A：`center=[0,1,0] radius=[1,0.5,0.25]`，材质 1，
  目标槽壁边端点 UV `[0,1]`（蓝）→ `[0,0]`（红）；
- 从前面 `z=+1` 切槽 B：`center=[0.5,-0.25,1] radius=[0.75,0.3,0.5]`；
- 两次 `subtract` 后导出网格，打印：
  - `Q=(2,1,1)` 处的三套索引/UV（并对比朴素位置合并只得到 1 个顶点）；
  - 槽 A 新切面上交点 `P=(-1,1,0.25)` 的 `t=0.5`、
    `uv=[0,0.5]`、`color=[0.5,0,0.5,1]`，以及结果中该角被反转为
    `normal=[0,0,-1]` 而 UV/颜色不变；
  - 材质组与索引统计；
  - 输入与第一次结果的不可变快照校验。

脚本末尾有断言，任何一项不满足都会以非零状态退出。
