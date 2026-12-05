#!/usr/bin/env bash
# 口试追问控制台 · API 黄金演示路径
#
# 用法：
#   终端 A：make run            （默认监听 127.0.0.1:8080）
#   终端 B：bash scripts/demo-api.sh
# 可用 BASE=http://127.0.0.1:PORT bash scripts/demo-api.sh 改地址。
#
# 该脚本按真实现场顺序走一遍：双能力点证据 → 共享证据 → 退回换分支 →
# 等价追问去重 → 实际时间预算/超预算方案 → 保存并从当前问题恢复。
set -euo pipefail

BASE="${BASE:-http://127.0.0.1:8080}"
command -v curl >/dev/null 2>&1 || { echo "需要 curl"; exit 1; }
command -v node >/dev/null 2>&1 || { echo "需要 node（仓库自带材料工具也使用 node）"; exit 1; }

say() { printf '\n\033[1;36m▶ %s\033[0m\n' "$*"; }

# 从 stdin 的 JSON 中按 a.b.c 取字段（数组下标/长度也可）。
jpath() {
  node -e 'let s="";process.stdin.on("data",d=>s+=d).on("end",()=>{const o=JSON.parse(s);let v=o;for(const k of process.argv[1].split(".")){v=v==null?undefined:v[k];}process.stdout.write(v===undefined||v===null?"":(typeof v==="object"?JSON.stringify(v):String(v)));})' "$1"
}

# 打印预算与候选路线摘要。
show_plans() {
  node -e 'let s="";process.stdin.on("data",d=>s+=d).on("end",()=>{const v=JSON.parse(s).view;const b=v.budget;console.log("  预算: used="+b.usedSec+"s remaining="+b.remainingSec+"s over="+b.overSec+"s overBudget="+b.overBudget);for(const p of v.plans){console.log("  方案"+p.index+": "+p.route.join(" -> ")+" | 预计"+p.estSec+"s | fits="+p.fits+" | 超出"+p.overSec+"s | 新增覆盖=["+p.newCompIds.join(",")+"]");}if(v.branches){for(const x of v.branches){console.log("  分支 "+x.edge.to+" ("+x.edge.label+"): est="+x.estSec+" fits="+x.fits+" over="+x.overSec+" new=["+x.newCompIds.join(",")+"]");}}})'
}

api() { curl -sS -H 'Content-Type: application/json' "$@"; }

say "0. 健康检查（内置演示图应为 12 张卡）"
api "$BASE/api/health"; echo

say "1. 创建会话：演示学员，总预算 1200 秒（20 分钟）"
CREATE="$(api -X POST "$BASE/api/sessions" -d '{"candidate":"演示学员","budgetSec":1200}')"
SID="$(printf '%s' "$CREATE" | jpath view.session.id)"
echo "  SID=$SID  当前卡=$(printf '%s' "$CREATE" | jpath view.currentCard.id)"

say "2. Q01 开场回答一次给出两个能力点证据：C_DOC + C_SAFE"
R="$(api -X POST "$BASE/api/sessions/$SID/action" -d '{"op":"evidence","compIds":["C_DOC","C_SAFE"],"note":"点检记录与开工安全确认都说到了"}')"
echo "  新增覆盖: $(printf '%s' "$R" | jpath evidenceReport.addedComps)"

say "3. 进入 Q02（登记 Q01 实际 100s），Q02 证据 C_OPS + 与 Q01 共享的 C_SAFE"
api -X POST "$BASE/api/sessions/$SID/action" -d '{"op":"advance","to":"Q02","actualSec":100}' >/dev/null
R="$(api -X POST "$BASE/api/sessions/$SID/action" -d '{"op":"evidence","compIds":["C_OPS","C_SAFE"],"note":"接地、绝缘、防护罩"}')"
echo "  Q02 新增覆盖: $(printf '%s' "$R" | jpath evidenceReport.addedComps)"
echo "  当前覆盖数（应为 3）: $(api "$BASE/api/sessions/$SID" | jpath view.coverage.coveredCount)"

say "4. 退回到 Q01（Q02 实际 170s）：只撤回放弃路径独有的证据"
BACK="$(api -X POST "$BASE/api/sessions/$SID/action" -d '{"op":"back","cardId":"Q01","currentActualSec":170}')"
echo "  撤回证据条数: $(printf '%s' "$BACK" | jpath backtrackReport.withdrawn.length)（Q02 的 C_OPS 与 C_SAFE 共 2 条）"
echo "  不再覆盖的能力点: $(printf '%s' "$BACK" | jpath backtrackReport.removedCompIds)（C_OPS 为放弃路径独有）"
echo "  经其他来源保留的共享能力点: $(printf '%s' "$BACK" | jpath backtrackReport.keptSharedComps)（C_SAFE 仍由 Q01 确认）"
echo "  退回后覆盖数（应为 2）: $(printf '%s' "$BACK" | jpath view.coverage.coveredCount)"

say "5. 换分支重走 Q02 -> Q09 -> Q07：EQ-LOCKOUT 等价追问对"
api -X POST "$BASE/api/sessions/$SID/action" -d '{"op":"advance","to":"Q02","actualSec":140}' >/dev/null
api -X POST "$BASE/api/sessions/$SID/action" -d '{"op":"evidence","compIds":["C_OPS","C_SAFE"],"note":"新分支上重新确认电机检查"}' >/dev/null
api -X POST "$BASE/api/sessions/$SID/action" -d '{"op":"advance","to":"Q09","actualSec":160}' >/dev/null
api -X POST "$BASE/api/sessions/$SID/action" -d '{"op":"evidence","compIds":["C_SAFE"],"note":"配电箱验电与邻柜遮蔽"}' >/dev/null
api -X POST "$BASE/api/sessions/$SID/action" -d '{"op":"advance","to":"Q07","actualSec":150}' >/dev/null
R="$(api -X POST "$BASE/api/sessions/$SID/action" -d '{"op":"evidence","compIds":["C_SAFE"],"note":"个人锁与钥匙自持（等价情境）"}')"
echo "  Q07 新增覆盖（应为空）: [$(printf '%s' "$R" | jpath evidenceReport.addedComps)]"
echo "  等价去重标记数（应为 1）: $(printf '%s' "$R" | jpath evidenceReport.equivDuplicates.length)"
echo "  等价伙伴卡: $(printf '%s' "$R" | jpath evidenceReport.equivDuplicates.0.partnerCard)"
echo "  当前覆盖数（新路径重新确认后仍为 3：C_DOC/C_SAFE/C_OPS）: $(printf '%s' "$R" | jpath view.coverage.coveredCount)"

say "6. 当前 Q07 的剩余可问方案（liveSec=30 为现场秒表读数）"
api "$BASE/api/sessions/$SID?liveSec=30" | show_plans

say "7. 分支预算专项：15 分钟预算会话，实际耗时超预计，路线 Q07->Q10->Q12 超出 10s"
B="$(api -X POST "$BASE/api/sessions" -d '{"candidate":"预算演示学员","budgetSec":900}')"
BID="$(printf '%s' "$B" | jpath view.session.id)"
api -X POST "$BASE/api/sessions/$BID/action" -d '{"op":"advance","to":"Q02","actualSec":120}' >/dev/null
api -X POST "$BASE/api/sessions/$BID/action" -d '{"op":"advance","to":"Q09","actualSec":200}' >/dev/null
api "$BASE/api/sessions/$BID?liveSec=200" | show_plans
echo "  说明：超预算路线不会被拦截；教员仍可 POST advance 继续，界面会显示新增覆盖与超出秒数。"

say "8. 显式保存第一个会话，并模拟服务重启后从当前问题 Q07 继续"
api -X POST "$BASE/api/sessions/$SID/save"; echo
echo "  恢复后当前卡: $(api "$BASE/api/sessions/$SID" | jpath view.currentCard.id)"
echo "  会话列表条数: $(api "$BASE/api/sessions" | jpath sessions.length)"

say "完成。打开页面（把 SID 带给大屏/回看）："
echo "  控制台 : $BASE/  （会话管理中可继续 SID=$SID）"
echo "  大屏   : $BASE/screen.html?sid=$SID"
echo "  回合回看: $BASE/replay.html?sid=$SID"
echo "  图编辑 : $BASE/edit.html"
