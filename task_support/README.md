node task_support/run.cjs baseline 运行真实HTTP上传、文件字节检查和Busboy原有测试。
完成后 node task_support/run.cjs target：先清空out，执行新场景、固定consumer与新例程，再跑基线。
checks/shutdown.cjs 使用 CommonJS 导出 {cases}，数组至少包含drain、force、isolation三组，每项 {group,name,async run(check){...}}。名称唯一，不允许skip/todo，每项必须至少执行一个check(condition,message)，并在12秒内正常返回。运行器只在所有场景结束后写入完整报告，父进程同时检查退出与新报告，提前process.exit(0)不算成功。
consumer.cjs 直接调用app/upload-service.cjs，用真实Busboy、fs.WriteStream及受控HTTP边界安排自然排空与期限中止。固定调用端不是产品实现；它不会修改生产代码。
默认sinkFactory必须返回autoDestroy:true、emitClose:true且遵守Writable契约的sink，错误后最终会完成_destroy回调。自定义sink可以延迟该回调来模拟磁盘关闭；强制取消后仍要等待close，组件不承诺抢占一个永远不结束的底层系统调用。
检查目录创建等待时，可控包装store.makeRequestDir并在finally恢复；不要复制上传实现。schedule返回取消函数，受控测试可显式触发保存的callback。
