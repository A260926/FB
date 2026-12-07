这是 Quill 核心及其模块的固定真实源码子集。许可证见 LICENSE，上游说明见 UPSTREAM-README.md。

使用 Node.js 20 或更新版本，执行 `node --test support/*.test.cjs`（基线与 pendingImages 契约回归都会运行）。所有依赖和许可证已在 support/tools 中提供，无需 npm install。support/runtime.cjs 用固定 esbuild-wasm 构建原始 TypeScript，并装载真实 jsdom；构建临时文件在退出时清理。

基线演示默认 uploader 读取两个本地 File、按顺序插图、撤销重做以及 MIME 过滤。基线不验证图像解码、浏览器滚动和拖放坐标；scrollSelectionIntoView 被关闭以排除布局滚动，编辑模型、DOM、FileReader 和 history 均是真实实现。

## 本地图片占位模式（`uploader.pendingImages`）

`uploader` 新增 `pendingImages` 选项，**默认关闭**。关闭时 `upload(range, files)` 的行为与原来完全一致：按 `mimetypes` 过滤后调用配置的 `handler`（包括自定义 handler 与默认的 FileReader 批量插图 handler）。

开启后，选择图片会立即进入占位模式，不必等待 FileReader 读完：

- 一次 `upload(range, files)` 先按现有 `mimetypes`（默认 `image/png`、`image/jpeg`）过滤；没有可接受文件时不改正文、不产生历史步骤。
- 每个被接受的文件立即替换为一个长度为 1 的可见内嵌占位（`pendingImage` embed），整组一次性替换原 `range`，文件顺序不变，光标落在整组之后。
- 每个占位拥有全局唯一的槽位 id（Delta 值与 DOM `data-pending-id` 同源），不依赖本次调用的数字下标；后续插字、删除、多批交错、乱序完成都按身份定位。
- 读取仍使用本地 `FileReader`，不接任何上传服务。成功后只把“仍存活”的对应占位替换为普通 `image` embed，`getContents()` 随后可读到真实 data URL；失败或 abort 时该槽变为带 `ql-pending-image--error` 类的可区分错误占位，其他文件继续完成。
- 占位插入在现有 history 中是一个独立撤销步骤；读取完成只补全该步骤，不增加撤销次数，也不会把等待期间的普通输入并入该步骤。撤销插入后迟到的结果只被批次记住、不改当前正文；重做会恢复已得到的图片/错误状态，仍在读取的槽保持等待，且不会重复启动读取。被普通编辑删除的槽，其完成结果只在撤销删除、槽位恢复时可见。
- 非法 range（越界、负长度、删除末尾换行等）在启动读取和改正文之前抛出 `RangeError` 并拒绝。
- 工具栏图片按钮的文件选择、拖放（drop）和粘贴（paste）都汇聚到同一个 `uploader.upload(range, files)` 入口，因此自动适用该模式。

### 开启方式与最小演示

```html
<div id="editor"></div>
<input id="pick" type="file" accept="image/png,image/jpeg" multiple />
<script type="module">
  import Quill, { Range } from 'quill';

  const quill = new Quill('#editor', {
    modules: {
      uploader: {
        pendingImages: true, // 开启本地图片占位模式；默认 false
        // mimetypes: ['image/png', 'image/jpeg'], // 沿用现有过滤配置
      },
    },
  });

  // 工具栏图片按钮、拖放、粘贴都会自动走占位流程；也可以直接调用：
  document.querySelector('#pick').addEventListener('change', (event) => {
    const range = quill.getSelection(true) ?? new Range(quill.getLength() - 1, 0);
    quill.getModule('uploader').upload(range, event.target.files);
    event.target.value = '';
  });
</script>
```

占位与错误状态的最小样式（类名与 data 属性是稳定钩子）：

```css
.ql-editor .ql-pending-image {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  padding: 1px 8px;
  margin: 0 2px;
  border: 1px dashed #8ab4f8;
  border-radius: 6px;
  background: #eef4ff;
  color: #1a56db;
  font-size: 12px;
  line-height: 1.6;
  user-select: none;
}
.ql-editor .ql-pending-image--error {
  border-color: #e5484d;
  background: #fdebec;
  color: #c81e1e;
}
```

### 契约回归

`support/pending-image-contract.test.cjs` 使用随附的真实 jsdom、真实 Quill 构建和可控制完成顺序的 `FileReader`（测试内替换全局 `FileReader`，可按任意顺序触发 `onload`/`onerror`/`onabort`），覆盖：多文件乱序、读取错误与 abort、占位前插字（`XA` + 两张图片 + `B`）且完成不夺走选区、槽删除与撤销恢复、带格式选区替换后撤销恢复粗体、两批图片交错且第二批先完成、等待中与完成后的连续 undo/redo、迟到结果在撤销期间被记住、重做不重复读取、`userOnly` 为 true/false 两种 history 配置、非法 range 拒绝、MIME 过滤、粘贴与拖放入口、默认关闭时自定义 handler 行为不变。断言针对正文 Delta、占位身份（槽 id 与 DOM `data-pending-id`）、选区和撤销栈的独立步骤，而不只是图片个数。
