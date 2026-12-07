运行 npm ci --offline --ignore-scripts --no-audit --no-fund 安装随包vendor依赖；无需全局包、账号或在线服务。
bash task_support/run.sh baseline 运行起始生产transform和浏览器HMR代码，报告已有能力与缺口。
bash task_support/run.sh target 运行未来新增 tests/hot-views.target.mjs；必须 export const groups={identity: async t=>{...},handover: async t=>{...},recovery: async t=>{...}}。
每组用 t.check(condition, message) 对真实生产入口输入输出作非零断言，正常返回。缺文件、空组、无断言、提前退出和异常失败均不能产生完整完成标记。不要修改守卫规避检查。
Node 的 --experimental-vm-modules 已由run.sh传入，node:vm的SourceTextModule支持导入真实client代码并替换WebSocket、location及dynamic import；客户端本身无需修改才能进行隔离运行。插件使用真实MagicString，vendor包含它与sourcemap-codec的完整npm发布归档和许可证。
