# 浮雕材质的视差交点与自遮挡

本目录是独立新项目的公开输入材料，不包含目标功能实现。REQUEST.md 是完整开发请求，fixtures/sample.json 是合成最小输入及公开参考值。所有素材原创，不引用外部仓库、服务或下载资源。

材料检查：`node tools/check-materials.mjs`。查阅页面：`node tools/preview.mjs`，默认仅监听127.0.0.1:8080，可通过PORT设置端口。该页只显示开发输入，不代表目标应用已完成。

输入材料许可：CC0-1.0。

---

## 实现（本仓库新增）

REQUEST.md 的完整实现见 [IMPLEMENTATION.md](IMPLEMENTATION.md)。要点：

- 页面：`node tools/serve.mjs` → http://127.0.0.1:8080 ，三面板并排（平面纹理 / 法线贴图 / 视差+自遮挡），可旋转灯光、改变观察角、对同一块面施加 X/Y/Z 非均匀缩放、切换高度图（程序生成的台阶/斜坡）与 UV 边界规则（clamp/repeat）。
- 视差在片元着色器中完成，网格始终是两个三角形。观察射线与高度场求交后，**光照采样与二次遮挡都从同一个交点出发**；掠射角对观察深度做下限，细化用带保护的深度差做割线步并以二分兜底；UV 越界按同一规则在两条射线路径上解析；非均匀缩放时方向与切线基在缩放后的空间中重算。
- 参考数据：`artifacts/ramp-table.{json,csv}`（解析斜坡闭式解 vs 求交，max |Δu| ≈ 7e-11）、`artifacts/occlusion-map.{json,png}`（96×96 台阶自遮挡图）、`artifacts/panels-*.png`（三面板 CPU 镜像渲染）。
- 校验：`npm run check`（材料检查 + GLSL 静态不变量 + 页面静态检查 + 12 项数值测试）。`npm test` 只跑数值测试。
