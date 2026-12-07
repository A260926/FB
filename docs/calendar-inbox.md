日历邀请收件箱
===============

运行：Go 1.22+ 和 Node 22+，依赖完整放在 vendor，`bash task_support/run.sh baseline` 使用 GOENV=off、GOFLAGS=-mod=vendor。`go run -mod=vendor ./cmd/inbox -mode receipts` 打开普通投递页面。现有生产入口为 app.DecodeReceipt 和 app.NewHandler(mode string) (http.Handler,error)，receipts 模式逐封保存解析结果，尚无会议合并。新增 calendar 模式；每个 handler 是独立收件箱，进程中请求须正确串行发布状态。保留 receipts 模式的接口和行为。calendar 页面显示当前事件、原始发生键与参与者状态，能粘贴ICS接收、下载状态并上传状态恢复；`go run -mod=vendor ./cmd/inbox -mode calendar` 使用这个页面。不接邮件服务器、不展开重复规则。

输入与公开表示
--------------

POST /receive 的正文是一个 VCALENDAR，Content-Type text/calendar。版本为2.0，包含 PRODID、一个 METHOD（REQUEST/CANCEL/REPLY），一个或多个 VEVENT，不能有其他子组件或嵌套子组件。必须使用真实 go-ical Decoder，不能用另写的行解析器绕开它。所有事件均要求唯一且非空的 UID、ORGANIZER、SEQUENCE、DTSTAMP；SEQUENCE为0到2147483647的十进制整数，DTSTAMP 为有效 UTC `YYYYMMDDTHHMMSSZ`。RECURRENCE-ID 可无，有时同样是这个UTC格式，作为原始身份，不随 DTSTART 改期改变。日期属性不接受TZID、VALUE=DATE或RANGE，不支持RRULE/RDATE/EXDATE/DURATION。UID区分大小写；ORGANIZER和ATTENDEE支持非空 mailto 地址，只作去掉mailto前缀后小写比较，输出使用小写 `mailto:...`，不要求完整邮件地址语法检查。参数CN等保留给解析器，不影响身份。同一UID组织者一经合法接收即固定，取消和REPLY也不能换组织者。

REQUEST 还须唯一 DTSTART、DTEND，均为上述UTC格式且结束晚于开始；SUMMARY可无或一条，按 go-ical Text 解码，无时为空。ATTENDEE可零个或多个，规范化后不能重复，导入时不把它携带的PARTSTAT当作新回复。CANCEL 不要求 DTSTART/DTEND/SUMMARY/ATTENDEE；REPLY 必须恰有一个 ATTENDEE，且有一个 PARTSTAT，值为 ACCEPTED、DECLINED、TENTATIVE、NEEDS-ACTION之一。CANCEL/REPLY中可选SUMMARY和DTSTART/DTEND不参与更新，但若出现时间则要求成对合法；未知的普通文本属性忽略，上面必需/单值属性重复、格式错误或不支持的日期/重复属性均拒绝。同一封中所有组件先校验，组织者冲突也包括同封组件间冲突；整封有效后才按组件文本顺序应用。组织者归属由首次合法REQUEST/CANCEL绑定，未知UID的REPLY不绑定归属；已知UID的REPLY仍须匹配组织者，即使其序号过期。空消息、额外VCALENDAR、任何非法组件都返回400且不改变状态，之后仍能接收正常消息。成功返回200 JSON `{"ok":true}`，即使消息被版本规则忽略；不要求区分忽略数量。端点不支持的方法返回405。

GET /events 返回200 JSON数组，使用 app.EventView 的字段：uid、recurrenceId、sequence、stamp、organizer、summary、start、end、attendees。recurrenceId 为原始ICS字符串或空串，stamp/start/end为规范RFC3339的UTC Z字符串；stamp/sequence始终是组织者版本，不是最后一个REPLY。attendees元素为 `{address,partstat}`，按address排序。事件按uid、recurrenceId字典序排序，空数组必须为 []。只展示有效安排，取消记录不展示；接收重复消息不能产生第二条事件。下面的“系列”只表示同UID的版本作用域，不隐式生成、修改或取消未显式送达的发生项，master是recurrenceId为空的独立身份。

组织者版本、取消及回执
--------------------

REQUEST/CANCEL 的版本是(SEQUENCE, DTSTAMP)，先比较序号再比较时刻。对同一 `(UID,原始RECURRENCE-ID)` 只有严格更高版本可以替换，完全相等一律忽略，不按投递先后换内容；同版本不同METHOD也保留先接受的身份记录；记录是否可见还须独立应用下面的系列下限。单次CANCEL留下这个身份的版本记录，即使从未接收过它的REQUEST。高版本REQUEST可以恢复；旧的不能。

没有RECURRENCE-ID的CANCEL同时更新该UID的系列下限，取历次系列取消的最大版本。系列下限独立比较历史系列CANCEL，不受master身份记录的替换规则阻止：即使取消与已有master REQUEST完全同版本，该CANCEL仍可推进系列下限，保留的REQUEST身份记录和同版实例也因不严格高于下限而隐藏；相等REQUEST不能恢复。下限同样独立于master自身的较新版本：即便master比这封取消更新，下限仍影响较旧独立实例。现有及未来到达的同UID身份，组织者版本只有严格高于下限才可显示；较新独立实例不被较旧的系列取消吞掉。更高REQUEST只能恢复其对应身份，不清掉系列下限或其他身份的取消记录。下限之外，仍要尊重各身份自己的历史版本。

REPLY 不推进组织者版本，只能影响当前有效的同一身份、相同SEQUENCE、且仍列在REQUEST名单中的参与者；无当前安排、被取消、身份/序号不匹配的合法REPLY都忽略，不能缓存到未来。每个参与者在当前安排序号内有独立回复时钟，严格更高DTSTAMP才前进，完全相等忽略。初始无回复时钟，第一封匹配回复可接受，不与REQUEST的DTSTAMP比较。REQUEST 的SEQUENCE变高时，全部名单回复重置为NEEDS-ACTION并清时钟；同SEQUENCE但更新DTSTAMP的REQUEST修订，则保留仍在名单者的回复与时钟，移出者丢弃，新加入者NEEDS-ACTION。取消使对应安排的回复失效，取消后恢复时全部名单从NEEDS-ACTION和空时钟开始，即使恢复时SEQUENCE不变。REPLY的标题/时间不能替换安排；回执时钟晚于新REQUEST也不能跨序号沿用。

状态导出和恢复
--------------

GET /state 导出200 JSON对象，顶层 version=1；其余字段可自行设计，必须包含重建判断所需的完整状态。PUT /state 读取此对象，全部校验后原子替换当前收件箱状态，成功200 `{"ok":true}`。不合法JSON、额外JSON值、缺失/错误版本或内部状态不一致返回400，旧状态不变。相同程序创建的新handler必须能读取先前导出结果，恢复后的 /events 及所有后续投递决定相同；不能只保存当前可见事件。系列下限、单次取消版本、组织者归属、组织者版本和各参与者回复时钟都需保留。无需跨不同实现读取状态，不要求磁盘文件事务或断电恢复。

完整往返例子
------------

fixtures/request.ics 是两项正常安排：master序号2，原键20270311T090000Z的独立项序号3、实际开始11:00Z。接收 fixtures/reply.ics 后，master的Ada为ACCEPTED，原键独立项仍NEEDS-ACTION，master标题为 `Design, review`。导出再给新handler PUT，结果相同。然后接收下封信：

```text
BEGIN:VCALENDAR
VERSION:2.0
PRODID:-//Studio Inbox//EN
METHOD:CANCEL
BEGIN:VEVENT
UID:design@example.test
SEQUENCE:2
DTSTAMP:20270302T100000Z
ORGANIZER:mailto:host@example.test
END:VEVENT
END:VCALENDAR
```

此后仅留下序号3独立项；导出恢复后重放原 request.ics 的master也不能复活。再给master发送序号3、DTSTAMP为20270303T100000Z、10日开始10:00Z结束11:00Z的REQUEST，master恢复但Ada重置NEEDS-ACTION，独立项不变。投递序号2但DTSTAMP为20270330T120000Z的旧Ada回执仍不能更改它。一个陌生UID的合法REPLY被忽略后再接该UID邀请，不会继承先前回复。

新增入口
--------

新增 app/calendar_inbox_test.go，测试包可为app或app_test，导入 github.com/emersion/go-ical/task_support/taskcheck，提供 TestInboxVersions、TestInboxReplies、TestInboxRestore，各组使用 `taskcheck.Run(t,func(c *taskcheck.C){ c.Check(condition,"message") })`。涵盖单次与系列取消下限、master较新但下限仍更新、同版重复、跨序号及同序号回复保留、原始发生身份、合法忽略、非法整封回滚、重建后旧包/旧回执不生效和独立实例。允许更多测试，不能Skip或只运行空组。

新增 examples/calendar_inbox/main.go，使用 app.NewHandler("calendar") 和 httptest 读取两个fixture，经POST接收、GET导出、创建新handler、PUT重建，再GET事件写 output/calendar-inbox.json；不得写死结果。例子输出两条事件，master Ada为ACCEPTED，独立项Ada为NEEDS-ACTION。`bash task_support/run.sh target` 会执行固定consumer的真实HTTP断言、新增三组、原生产基线，清理旧output后运行例子，再校对新结果。脚本拒绝缺文件、零内容断言、跳过、异常或提前退出。核心、回归和例程用Go，页面原生HTML/JavaScript，不增加在线依赖。
