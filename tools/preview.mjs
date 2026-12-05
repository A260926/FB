// 材料预览/应用静态服务器（保留原 tools/preview.mjs 入口，现同时服务完整演示页面）。
// 用法：node tools/preview.mjs（默认 127.0.0.1:8080，可用 PORT 覆盖）
import { createApp } from './serve.mjs';

const port = Number(process.env.PORT || 8080);
createApp().listen(port, '127.0.0.1', () => {
  console.log('Preview: http://127.0.0.1:' + port + '/');
  console.log('Materials: http://127.0.0.1:' + port + '/materials.html');
});
