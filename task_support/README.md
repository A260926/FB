离线入口：bash task_support/run.sh baseline 验证随包已有生产能力；target 运行新增 contract/negotiated_response_test.go，不存在或无实际断言会失败。
新增 contract_test 包使用 testing，并 import "github.com/go-ozzo/ozzo-routing/v2/task_support/taskcheck"。
每个要求的 Test 函数调用 taskcheck.Run(t, func(c *taskcheck.C) { ... })，使用 c.Check(condition, "message", args...) 断言真实 HTTP 输入输出。Run 会核对执行过断言、正常返回、没有 Skip/Fail。不要通过修改 task_support 绕过检查。
所有请求可用 httptest.NewRequest/NewRecorder 进入 routing.Router.ServeHTTP；无需监听端口或下载模块。
