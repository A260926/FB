# 现有应用
Node 22+，现代Chrome/Chromium；无需npm。node tools/bundle.cjs后node app/server.cjs 4173访问http://127.0.0.1:4173/。当前只有英语SSR首屏及浏览器数量按钮。index.js的三处依赖导入改用vendor/native.cjs，是现代原生API兼容适配，原翻译算法未改。

# 新API公开契约
Polyglot.createCatalogStore({catalogs,fallbackLocale})返回store；catalogs为locale到普通嵌套字符串字典，不支持变体对象/ICU。保留Polyglot的点路径展开及插值语法，空字符串有效。locale只接受language[-Script][-Region]，用Intl.getCanonicalLocales规范化；自有键处理不从原型读取。fallbackLocale为单个locale。store.open(locale)固定当时整个目录版本，store.replaceLocale(locale,phrases)全量替换该区域、成功时revision从初始1加1；非法输入抛错且内容/revision不变。输入必须复制，调用方后改原对象不生效。快照只读；旧快照、其他请求及hydrate结果不受替换影响。

查找顺序：请求区域逐级去掉最后子标签，再追加fallbackLocale及其父级，去重保序。每个key取第一条自有字符串，按其来源locale调用现有Polyglot复数和插值逻辑，不用请求locale。视图t(key, substitutions)支持对象及数量简写；has(key)只查询。新视图缺key的t抛Error，不支持_或onMissingKey；原有Polyglot实例及静态transformPhrase不改变。

view.serializeUsed()返回JSON文本，结构固定{version:1,locale,revision,messages:{flatKey:{locale:sourceLocale,phrase:rawString}}}。记录t成功命中的key，重复t不重复，has不记录；不序列化未读目录、渲染结果或substitutions，序列化不清空已用集合。返回字符串可嵌入script[type=application/json]，小于号和U+2028/U+2029用JSON unicode转义。Polyglot.hydrate(packet)接收解析后的对象，复制并验证version、canonical locale、正整数revision及每个{locale,phrase}，未知版本/非法结构抛错。它返回同样的t/has/serializeUsed接口，只有capsule里的key可读，保留来源复数和原revision；再序列化也只含该视图实际t过的key。

app/server.cjs新增renderSnapshot(view,count)，通过共享renderCards真实调用t，返回{markup,capsule:view.serializeUsed()}；createServer({store})的根路径读locale/count，为每个请求open一次后渲染该视图，无store保留旧行为。public/client.js的PageClient.boot增加{capsule,count}输入并真实调用Polyglot.hydrate；首屏接续及+1按钮都用该视图，不能以当前目录覆盖capsule。bundle脚本递归打包生产CommonJS相对require，新增catalog-store.cjs由index.js入口接入。

# 回归及示例
新增tests/snapshot.test.cjs，导出snapshotIsolation/sourcePlural/capsuleReplay函数，每个接收{check,equal,throws}并作真实断言，不提供skip；错误抛出。固定driver独立调用新生产API和SSR函数，再运行三组。例程examples/ssr.cjs用真实store/view/renderSnapshot生成out/ssr-example.html，浏览器运行真实client后核对不同数量和来源复数，把SNAPSHOT_DEMO_OK写入output#demo-result，保留按钮可操作。node task_support/run.cjs target清空out后运行当前基线、固定消费者、新增测试、bundle与例程，再由真实Chrome核对固定页面和示例。CHROME可指定运行时路径。缺/空文件、零断言、提前exit、全skip、异常或无新输出均不能成功。

输出位置（均在out/）：固定消费者页面 out/target-page.html 标记 browser-result=CAPSULE_BROWSER_OK；例程页面 out/ssr-example.html 标记 demo-result=SNAPSHOT_DEMO_OK；driver 断言清单 out/checks.json（含 token、ok、checks）。三组回归接口 tests/snapshot.test.cjs 的导出：snapshotIsolation（两次交错请求跨目录替换的版本隔离）、sourcePlural（同一key不同数量及来源语言复数）、capsuleReplay（capsule 恢复与浏览器续传）。
