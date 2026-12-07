# 应用设置的分层解析与重启待生效值：公开输入与操作契约

输入为原创合成样例，不代表真实个人、设备、支付或生产记录。

- layers固定为default/machine/user/window，schema.layers限制哪些层可以写键，未出现的键是未覆盖。
- unset是编辑操作delete，不是JSON null值；null仅在schema明确nullable时有效。schema.when由另一个键的解析有效值判断。
- active是当前运行快照，pendingRestart不是额外覆盖层；apply同时验证当前live组合与未来restart组合。

## 顶层字段

- `schema`：对象，字段 mode, workers, endpoint。
- `layers`：对象，字段 default, machine, user, window。
- `constraints`：数组，共1项。

fixture-check.mjs只验证样例结构，不实现应用。contract-consumer.mjs固定最小API行为，完整测试、服务与页面由实现者补齐。

## apply/restart公开接口

createSettingsRuntime(input)返回{state,errors}，初始generation=0，active与pendingRestart均为完整初始解析值。applySettings(state,{layer,changes})对一个层批量改值，{unset:true}为删除覆盖；失败返回原state及非空errors，不改变layers/active/pendingRestart。成功active只更新live键，pendingRestart是重新分层解析后的完整未来组合，两份都须验证。restartSettings(state)重新解析已保存layers并整体切换active，pendingRestart与active一致，generation+1；都不修改调用者状态。

固定反例：初始mode=remote且workers=6，user同时改mode=local与workers=7。未来local组合可行，但当前active仍remote，live的workers=7违反remote-workers，因此整次apply失败，不允许先提交workers或pending。合法改mode=local、workers=5后，重启前仍remote/5，重启后local/5。
