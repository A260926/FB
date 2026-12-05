#!/usr/bin/env bash
# 可控消息顺序的 API 演示脚本，与浏览器页面「完整演示剧本」15 步同序。
# 用法：
#   终端 A：bash scripts/run.sh            # 启动服务（默认 http://127.0.0.1:8080）
#   终端 B：bash scripts/demo-sequence.sh  # 按固定顺序发消息并断言关键行为
# 本脚本只使用 curl 与 python3（macOS 自带），不访问任何外部服务。
set -euo pipefail
BASE="${1:-${BASE:-http://127.0.0.1:8080}}"
PY="${PYTHON:-python3}"
PASS=0
FAIL=0

say() { printf '\n\033[1;36m== %s ==\033[0m\n' "$*"; }
ok()   { printf '  \033[32m✓ %s\033[0m\n' "$*"; PASS=$((PASS+1)); }
bad()  { printf '  \033[31m✗ %s\033[0m\n' "$*"; FAIL=$((FAIL+1)); }

# req METHOD PATH [JSON_BODY] —— 输出 body，并把 HTTP 状态码存入 CODE。
req() {
  local method="$1" path="$2" body="${3:-}"
  local tmp; tmp="$(mktemp -t relais-demo)"
  local -a args=(-sS -o "$tmp" -w '%{http_code}' -X "$method" -H 'Content-Type: application/json')
  if [ -n "$body" ]; then args+=(-d "$body"); fi
  CODE="$(curl "${args[@]}" "$BASE$path")"
  BODY="$(cat "$tmp")"
  rm -f "$tmp"
}

j() { "$PY" -c 'import sys,json; d=json.load(sys.stdin); print(eval("d"+sys.argv[1]))' "$1" <<<"$BODY" 2>/dev/null || echo "<parse-error>"; }
jlen() { "$PY" -c 'import sys,json; d=json.load(sys.stdin); print(len(eval("d"+sys.argv[1])))' "$1" <<<"$BODY" 2>/dev/null || echo 0; }

assert_code() { local want="$1" label="$2"; if [ "$CODE" = "$want" ]; then ok "$label (HTTP $CODE)"; else bad "$label：期望 HTTP $want，实际 $CODE —— $BODY"; fi; }
assert_eq()  { local want="$1" got="$2" label="$3"; if [ "$got" = "$want" ]; then ok "$label = $got"; else bad "$label：期望 [$want]，实际 [$got]"; fi; }

if ! curl -sf "$BASE/api/health" >/dev/null; then
  echo "服务未就绪：$BASE/api/health 不可达。请先在另一个终端运行 bash scripts/run.sh" >&2
  exit 2
fi

say "① 重置环境 → r1"
req POST /api/reset '{"operator":"demo-sequence"}'
assert_code 200 "reset"
assert_eq 1 "$(j '["revision"]')" "初始 revision"

say "② P1：JA→EN 合法接力（base r1）"
req POST /api/plans '{"operator":"演示员·甲","baseRevision":1,"changes":[{"seat":"ja","source":"en"}]}'
assert_code 200 "P1 提交"
assert_eq 2 "$(j '["revision"]')" "生效 revision"
assert_eq en "$(j '["resolved"]["ja"]["audibleSource"]')" "JA 实际听到 EN"

say "③ P2：EN↔JA 相互接力成环（base r2）→ 422 完整环路 [en,ja,en]"
req POST /api/plans '{"operator":"演示员·乙","baseRevision":2,"changes":[{"seat":"en","source":"ja"},{"seat":"ja","source":"en"}]}'
assert_code 422 "环方案整单拒绝"
assert_eq cycle-detected "$(j '["code"]')" "错误码"
assert_eq 'en -> ja -> en' "$("$PY" -c 'import sys,json; d=json.load(sys.stdin); print(" -> ".join(d["cycles"][0]))' <<<"$BODY")" "完整环路"
req GET /api/state
assert_eq 2 "$(j '["revision"]')" "拒绝后 revision 不变"
assert_eq en "$(j '["routes"]["ja"]')" "原通路 JA→EN 继续"

say "④ P3：三环 EN→DE→FR→EN，对齐 fixtures/sample.json"
req POST /api/plans '{"operator":"演示员·丙","baseRevision":2,"changes":[{"seat":"en","source":"de"},{"seat":"de","source":"fr"},{"seat":"fr","source":"en"}]}'
assert_code 422 "三环拒绝"
assert_eq '["en","de","fr","en"]' "$("$PY" -c 'import sys,json; print(json.dumps(json.load(sys.stdin)["cycles"][0],separators=(",",":")))' <<<"$BODY")" "expectedCycle"

say "⑤ 主持人开始插话 → 全部席位临时回原声"
req POST /api/host '{"active":true,"operator":"主持人"}'
assert_code 200 "host.start"
assert_eq True "$(j '["host"]["active"]')" "host.active"
assert_eq floor "$(j '["resolved"]["ja"]["audibleSource"]')" "JA 被覆盖到原声"

say "⑥ 插话期间提交 JA→FR（base r2）→ r3，但听觉仍是原声"
req POST /api/plans '{"operator":"演示员·甲","baseRevision":2,"changes":[{"seat":"ja","source":"fr"}]}'
assert_code 200 "插话中换源生效保存"
assert_eq 3 "$(j '["revision"]')" "revision r3"
assert_eq fr "$(j '["routes"]["ja"]')" "配置已改为 JA→FR"
assert_eq floor "$(j '["resolved"]["ja"]["audibleSource"]')" "插话覆盖优先，听到的仍是原声"

say "⑦ 结束插话 → 恢复当前通道 FR（440Hz），不是旧 EN"
req POST /api/host '{"active":false,"operator":"主持人"}'
assert_code 200 "host.end"
assert_eq fr "$(j '["resolved"]["ja"]["audibleSource"]')" "恢复到插话期间配置的 FR"
assert_eq 440.0 "$(j '["resolved"]["ja"]["heardFreq"]')" "FR 频率"

say "⑧ 建链 原声→EN→JA→FR（base r3）→ r4"
req POST /api/plans '{"operator":"演示员·甲","baseRevision":3,"changes":[{"seat":"ja","source":"en"},{"seat":"fr","source":"ja"}]}'
assert_code 200 "整链提交"
assert_eq 4 "$(j '["revision"]')" "revision r4"
assert_eq ja "$(j '["resolved"]["fr"]["audibleSource"]')" "FR 听到即时上游 JA(392Hz)"

say "⑨ EN 下线 → JA 直接、FR 间接依赖者全部退回原声 → r5"
req POST /api/presence '{"seat":"en","online":false,"operator":"讲师"}'
assert_code 200 "EN 下线"
assert_eq 5 "$(j '["revision"]')" "级联回退推进 revision"
assert_eq floor "$(j '["routes"]["ja"]')" "JA 回退原声"
assert_eq floor "$(j '["routes"]["fr"]')" "FR 间接回退原声"
assert_eq 2 "$(jlen '["fallbacks"][0]["rewrites"]')" "回退记录条数"

say "⑩ EN 重新上线 → 旧接力不恢复，版本仍 r5"
req POST /api/presence '{"seat":"en","online":true,"operator":"讲师"}'
assert_code 200 "EN 上线"
assert_eq True "$(j '["seats"][0]["online"]')" "EN online=true"
assert_eq floor "$(j '["routes"]["ja"]')" "JA 仍为原声"
assert_eq floor "$(j '["routes"]["fr"]')" "FR 仍为原声"
assert_eq 5 "$(j '["revision"]')" "上线不推进方案版本"

say "⑪ 显式恢复方案（base r5）→ r6，FR 回到 JA 392Hz"
req POST /api/plans '{"operator":"讲师","baseRevision":5,"changes":[{"seat":"ja","source":"en"},{"seat":"fr","source":"ja"}]}'
assert_code 200 "显式恢复"
assert_eq 6 "$(j '["revision"]')" "revision r6"
assert_eq ja "$(j '["resolved"]["fr"]["audibleSource"]')" "FR 恢复听到 JA"
assert_eq 392.0 "$(j '["resolved"]["fr"]["heardFreq"]')" "JA 频率 392Hz"

say "⑫ 冲突演练：重置到共同基点 r1"
req POST /api/reset '{"operator":"冲突演练"}'
assert_code 200 "reset"
assert_eq 1 "$(j '["revision"]')" "共同基点 r1"

say "⑬ 译员 A 先提交 DE→EN（base r1）→ r2"
req POST /api/plans '{"operator":"译员A","baseRevision":1,"changes":[{"seat":"de","source":"en"}]}'
assert_code 200 "A 提交成功"
assert_eq 2 "$(j '["revision"]')" "revision r2"

say "⑭ 译员 B 仍持 base r1 提交 DE→JA → 409 明确拒绝，A 的路由不变"
req POST /api/plans '{"operator":"译员B","baseRevision":1,"changes":[{"seat":"de","source":"ja"}]}'
assert_code 409 "B 过时方案被拒绝"
assert_eq revision-conflict "$(j '["code"]')" "冲突错误码"
assert_eq 2 "$(j '["currentRevision"]')" "服务端当前版本 r2"
req GET /api/state
assert_eq en "$(j '["routes"]["de"]')" "B 的草稿未污染生效路由（DE 仍是 A 的 EN）"

say "⑮ B 基于 r2 保留自己的选择合并重提 → r3，DE→JA 392Hz"
req POST /api/plans '{"operator":"译员B","baseRevision":2,"changes":[{"seat":"de","source":"ja"}]}'
assert_code 200 "B rebase 重提成功"
assert_eq 3 "$(j '["revision"]')" "revision r3"
assert_eq ja "$(j '["routes"]["de"]')" "DE 最终为 JA"
assert_eq 392.0 "$(j '["resolved"]["de"]["heardFreq"]')" "DE 听到 392Hz"

printf '\n\033[1m消息顺序序列完成：%d 通过 / %d 失败\033[0m\n' "$PASS" "$FAIL"
if [ "$FAIL" -ne 0 ]; then exit 1; fi
echo "提示：打开 $BASE ，在「完整演示剧本」面板点「执行下一步」可听到对应的音高变化。"
