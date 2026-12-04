# Gesto Inertia 本地触屏演示

`index.html` 是一个自包含的触屏画布演示，用来直观看到：

- 虚线框是 `inertia.bounds = { left, right, top, bottom }`，与 Gesto 的
  `distX / distY` 使用同一套坐标；
- 在色块（或画布）上拖动后快速松手，色块按恒定减速度双轴独立滑行；
- 某条轴先到边界就单独钳停，另一条轴继续；
- 滑行中再次按下，旧运动以最后发出的可见位置结束（`inertiaEnd.reason = "interrupted"`），
  新拖动的 `dist` 从接住的位置继续累加；
- 右侧面板实时显示 `dist / velocity / 事件流 / reason`，边界命中时对应边标签高亮。

## 运行

直接用浏览器打开 `index.html` 即可（脚本是打包好的经典脚本，不依赖网络或模块解析）。
也可以在仓库根目录起一个静态服务器：

```sh
python3 -m http.server 8080
# 打开 http://localhost:8080/demo/inertia/
```

桌面浏览器没有触摸事件时，打开 DevTools → 设备工具栏（Toggle device toolbar）
并选择触屏模拟，再在画布上拖动/甩动。触屏设备可直接访问。

## 重新生成离线 bundle

`gesto-inertia.bundle.js` 由真实的 `src/` 编译产物和 `task_support/vendor/` 中
未修改的两个运行库归档打包而成（无网络、无额外依赖）：

```sh
npm ci --prefix task_support --ignore-scripts --offline --cache .task-npm-cache
node task_support/build.cjs
node task_support/bundle-demo.cjs
```

行为的确定性用例在 `task_support/inertia.test.cjs`
（静止抬手、两轴先后碰边、长帧、新触摸抢占、回调重入等）。
