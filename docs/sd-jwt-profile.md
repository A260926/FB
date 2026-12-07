# 最小披露凭证使用约定

这是一项基于 RFC 9901 第4、6、7节的受限 SD-JWT Compact profile。目标为已有 jose 添加库级呈现和核验能力，沿用现存 jwtVerify、SignJWT、importJWK 和 WebCrypto。保持 src/index.ts 中普通 JWT/JWS 能力。生产不依赖 Node 专属 API；fixtures、IPC 示例、测试运行器可用 Node 原生模块。Node 24+ 可通过 scripts/register.mjs 直接运行原样 TypeScript 源码，运行时无 npm 依赖。

## API

在 src/sdjwt/present.ts 导出 async presentSDJWT(issuance, paths, issuerKey, options): Promise<string>；在 src/sdjwt/verify.ts 导出 async sdJWTVerify(presentation, issuerKey, options): Promise<{payload, protectedHeader, disclosedPaths, keyBinding}>，并从 src/index.ts 导出两者及类型。issuerKey 支持 jwtVerify 的静态 CryptoKey 或 JWK，本 profile 不要求动态 resolver。paths 是 RFC6901 JSON Pointer 字符串数组。两接口 options 都必须有非空 issuer、audience、nonce 和 Date 类型 currentDate；present 另要 holderKey（CryptoKey）及整数 now（秒），verify 另有 maxKeyBindingAge，默认60秒，必须非负。present 的 now 必须等于 floor(currentDate/1000)。keyBinding 返回已验证 KB-JWT 的 {payload,protectedHeader}，disclosedPaths 返回此次实际展开的每个 disclosure 的原坐标 Pointer，去重并按字符串排序。普通明文路径不计入此数组。

只接受签发方和持有者 ES256、EC/P-256 公钥、签发头 typ=sd+jwt 和绑定头 typ=kb+jwt，签发者 issuer 精确匹配。签发 JWT 的 iat/nbf/exp 均由原 jwtVerify 验证，三者必须存在；签发层不要求 aud。只支持 _sd_alg=sha-256 或省略时的默认值；_sd_alg 只在根有效。cnf.jwk 必须是签发 payload 中明文的持有者公钥，不能携带私钥 d。不支持 JSON Serialization、其他 cnf 方法、压缩或 detached payload。未实现 profile 外特性时明确拒绝，不能静默降级。

## 编码及还原

issuance 为 issuer-JWT~D1~D2~…~，无披露时为 issuer-JWT~；presentation 在相同前缀后直接追加 KB-JWT。输入是非空字符串，不能存在中间空段。disclosure 为未加 padding 的 base64url UTF-8 JSON 数组：对象属性是 [salt,name,value]，数组元素是 [salt,value]，salt 与 name 为字符串。摘要是原始已编码 disclosure 的 ASCII 字节的 SHA-256 再编码为无 padding base64url，不能先解析再序列化。对象 _sd 为摘要字符串数组；数组中仅有一个 ... 字段的对象是占位，值为摘要。未知摘要允许作为未披露项或 decoy；未提供的对象属性不出现，未提供的数组占位从返回数组中移除，普通元素的相对顺序保留。递归披露可继续包含 _sd 和数组占位。

必须先用已有 jwtVerify 认证签发 JWT 后再解释其承诺，完整通过后才交出 claims。相同摘要在承诺结构中被重复使用、同一 disclosure 被重复提供、提供了不可由已提供父披露到达的 disclosure、披露形状/位置不匹配、同名覆盖原有明文属性均拒绝。不允许把 _sd、_sd_alg、... 作为披露的属性名。最终 payload 递归移除协议 _sd/_sd_alg 和未披露占位，所有公开及已展开的普通值保留；创建属性使用 JSON own 属性语义，不改变对象原型。错误返回 rejected Promise，不返回任何部分结果。错误至少能区分 envelope、disclosure、key-binding 三类，可用 code 字符串 SDJWT_ENVELOPE / SDJWT_DISCLOSURE / SDJWT_KEY_BINDING；底层签名与 JWT 声明错误可保留原 code/cause。输入对象、paths、JWK 不应被修改。

## 选择及持有者绑定

paths 使用签发结构中原来的对象键和数组槽位坐标，包括仍隐藏的槽位，数组还原后的压缩下标不能改变选择目标。~0/~1 按 Pointer 解释。非法 Pointer 或目标不存在时报错；重复路径去重；paths 空数组合法。对于选中的路径，仅包含暴露该值必须提供的 disclosure 和其被披露的祖先。选择对象本身只打开该对象层，不把其可选后代全部展开；明文子属性会随其父 disclosure 自然公开。未选中的兄弟 disclosure 不发送。按 issuance 原 disclosure 顺序输出选中集合，不按请求顺序重新编码，父披露不必先于子披露。任何多余或不可达披露在 present 和 verify 都按同一规则处理，不能一边接受一边忽略。

present 每次生成新的 KB-JWT：受保护头 {alg:ES256,typ:kb+jwt}，payload 为 iat=now、aud=options.audience、nonce=options.nonce、sd_hash。sd_hash 对实际输出中 KB-JWT 之前的完整字节串计算 SHA-256（包含最后一个 ~，不含 KB-JWT 本身）。用 holderKey 签名，并确认该签名确实匹配已认证 cnf.jwk，否则 present 失败；不得要求导出不可导出的私钥。verify 用该 cnf 公钥认证绑定 JWT，要求 aud、nonce 精确字符串相等，iat 是整数且满足 0 <= floor(currentDate/1000)-iat <= maxKeyBindingAge，sd_hash 精确匹配收到的前缀。不接受省略绑定，不从调用者另借公钥，不重排披露后再核 hash。验证成功才返回清理后的 payload 和绑定结果。

## 调用与回归

fixtures/issuer-payload.json 和 disclosures.json 是公开的正常预计算承诺；issue.mjs 仅为这一份 fixture 生成临时内存密钥并签发，绝不保存私钥。baseline 经实际子进程 jwtVerify 证明旧代码能认证承诺但不还原 address。apps/presenter.mjs 与 apps/verifier.mjs 分别是真实钱包和服务端消费者，当前导入缺失的新增 API；examples/credential-demo.mjs 会串起两个子进程，请求 /address/city，核对只发送 disclosures[0] 和 [2]，仅公开 country/city、roles 保留 member，绑定到指定 audience/nonce。不要把选择或重建逻辑写在应用里绕过库。

新增 tests/sdjwt-contract.test.mjs，使用 task_support/check.mjs 的 group 与 c.check/c.equal，四个顶层组为 disclosure_graph（嵌套对象、数组、未提供项和结构错误）、minimum_presentation（父子闭包、兄弟不披露、原槽位坐标、顺序去重及空选择）、holder_binding（正常签名、不同预约 nonce、不同接收方、不同持有者、iat 时窗及实际串绑定）、compatibility（普通 JWT 仍可用、输入不变、库公开导出）。使用正常本地 fixture 和临时密钥，构造配置不匹配的拒绝断言，不连接任何真实身份服务。至少包含一份与 fixture 不同的非对称嵌套数据，不能只用自写 present 与 verify 的往返证明正确；独立计算实际前缀摘要、明确检查输出字段及披露集合。运行 node scripts/run-target.mjs；缺少文件、空组、skip、零测试、异常退出都应失败，运行前清理 reports，成功报告只记录非敏感字段。
