mp4-muxer生产TypeScript精简包，src六个模块及MIT许可证原样保留。

需要Node.js 22或更新版本和bash。无需npm install。vendor/typescript是固定5.7.3编译器的单文件运行闭包、包元数据及许可证/第三方声明，不包含整棵开发依赖树。task_support/build.cjs只用本地transpileModule编译src中的.ts，测试引用.task-build/src/index.js；不从上游build目录运行旧产物。

bash task_support/run.sh baseline会从真实raw chunk入口封装随附的AVC/AAC输入，并独立读取样本时间表及实际媒体地址。fixtures/recording.json是由作者用本地testsrc2与sine编码取得的六个16x16 AVC包及六个32kHz单声道AAC包，含真实avcC/AudioSpecificConfig，base64为原压缩字节。video保持原负DTS，audio平移到20ms共同输入时钟；这只是样本时间戳，不改变编码字节。不要求运行编码器或解码器。

新增测试tests/edit-timeline.test.mjs用node:test，通过task_support/taskcheck.mjs的group(name,fn)包裹timeline/layout/validation/compat四组；实际行为断言用check(condition,message)。测试、示例都从本轮编译后的生产index导入，task_support/inspect.mjs只为独立读盒对照，不执行时间修正。新增生产模块放src下会自动编译。
