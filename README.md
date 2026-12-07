附件上传服务，Node.js 18+。初始功能将multipart/form-data文件流写入独立请求目录，写入完成后返回201及文件receipt。上游Busboy和streamsearch固定源码位于vendor，生产应用是app/，未使用npm在线安装。
NODE_PATH=./vendor/runtime_modules node task_support/baseline.cjs 运行真实HTTP上传及字节检查。
NODE_PATH=./vendor/runtime_modules node app/server.cjs 启动POST /uploads，GET /health。
每个文件使用序号存储，不使用客户端filename作为磁盘路径。sinkFactory(filename)允许接入Writable；正常文件内容必须真实写入filename。成功目录由业务使用，宿主负责后续保留策略。服务没有stop/drain接口。
