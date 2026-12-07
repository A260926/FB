# 审阅单选表单修订协议
app/template.mjs 是现有模板生产器，输入fixtures/form.json。逻辑字段FT=Btn，Ff带Radio和RadiosInUnison，Kids指向跨页widget；每个widget有唯一NM及Parent，值由manifest中的fieldId/value区分。一组的同一选项可以有多个widget，选中时全部同步。初始V/AS均为PDF Name Off，没有AP，AcroForm.NeedAppearances=true、ReviewRevision=0。初始页面的圆框是普通页面内容，不代表已具备选中外观。

createFormSession(bytes,manifest) 同步创建会话，输入为模板原件或其追加修订后的Buffer/Uint8Array及同一manifest；不得改写输入。manifest.baseLength/baseSha256约束当前字节的原件前缀，字段/widget引用和选项来自原模板。摘要或长度不符应拒绝。只支持本生产器生成的经典xref、generation0、无加密、无对象流文件；页面流不参与编辑，无需解析任意PDF语法或签名。重开要取最新xref及Prev继承下的有效对象，读取实际V和ReviewRevision，不能以manifest另存的值代替PDF状态。

snapshot()返回{revision,values}，values是按fieldId索引的选项字符串或null；bytes()返回当前完整PDF的独立Buffer。update(changes)同步接受{fieldId,value}数组，先整批验证唯一字段、已知字段、合法值或null，再一次性提交；返回新snapshot。失败抛Error子类，既有状态和字节不变。空批或全部值未变返回原状态，不增加字节/修订。每次有效批次revision+1；初始0，重开后接着PDF内版本继续。构造输入、返回bytes和snapshot及manifest均不可反向改写内部状态。

字段V必须是选项对应的PDF Name，清空为/Off。同组所有widget的AS在匹配值时为自身选项Name，否则/Off。保留原Parent/Kids/Rect/NM/字段T及所有未修改属性；字段TU中含括号、反斜杠和endobj/xref文本，它们是字符串内容，不能当对象边界。第一次有效更新时为全部widget创建完整外观，即使它们所在字段此次未改。AcroForm关闭NeedAppearances并写ReviewRevision；后续修订只改变必要状态对象，复用首次建立的全部AP引用及其不可变流。字段选项名由模板限定为ASCII字母开头的字母/数字/下划线/连字符，Off保留。

widget.AP为直接字典，N也是直接状态字典，含/Off和该widget的一个on选项名，各指向间接Form XObject。两个流Type=XObject、Subtype=Form、BBox=[0 0 w h]，Matrix=[1 0 0 1 0 0]，Resources为空字典，均不压缩；w/h取原widget.Rect差。流先保存绘图状态，末尾恢复，圆框中心(w/2,h/2)、半径min(w,h)/2-1、黑色1pt描边；On另填充黑色实心圆点，半径为圆框半径的一半，Off没有圆点。不能把选中痕迹永久画进原页面流，阅读器以后切换状态应能使用两种外观。已有页面圆框不修改。

每个更新PDF包含上一版所有字节作为精确前缀，随后追加同号generation0对象的新版本、必要的新外观对象、经典xref和trailer。xref偏移为文件绝对字节位置，Prev指向上一版xref；Size涵盖全部已分配对象，Root/Info/ID保留原身份。禁止重新创建页面、删除旧xref或使用新PDF包重写原件。外观不随选项切换重新分配；重开后也应从已写入AP恢复引用再复用。无需实现签名、加密或PDF线性化。

现有createServer(template)应建立同一会话。GET /api/state返回当前snapshot，GET /document.pdf返回当前bytes，POST /api/update接受JSON数组，成功200返回snapshot，JSON/字段验证错误400且当前PDF不变，其他运行错误500。页面已有调用这些入口的控件，接入后可显示值和下载当前文件。GET /manifest继续返回原manifest。

examples/form-revisions.mjs读取fixtures/form.json，经compileTemplate生成原件，使用新会话先选approval=Accept，再改Reject，保存后用同一manifest重开，再设delivery=Email。写output/form-original.pdf、output/form-updated.pdf及{manifest,states}到output/form-revisions.json，states含初始和每次实际snapshot，共4个，最终revision3。例程必须检查本次文件非空，失败非零退出。node tools/verify.mjs先清旧输出，拒绝新文件缺失/空、零测试/skip/todo/取消/错误退出，执行固定消费者、测试和例程，按实际PDF对象/xref核对结果。tools/inspect.mjs是有限格式检查器，不提供状态修改、属性保真序列化、外观生成或增量写入实现。

新增回归测试 test/forms.test.mjs 导出非空 cases 数组，项只能包含 name 与异步或同步 run(check)。每例必须用固定 check.ok/equal/deepEqual/throws 作实际断言；零断言、吞掉失败断言、skip/todo、提前退出或缺完成消息均失败。node tools/verify.mjs 运行固定驱动，不从 stdout 自报计数。
