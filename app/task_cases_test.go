package app

import (
	"encoding/json"
	"fmt"
	"math"
	"net/http"
	"net/http/httptest"
	"os"
	"reflect"
	"strings"
	"testing"

	"taskapp/task_support/taskcheck"
)

// ---------- 测试辅助 ----------

func doReq(h http.Handler, method, path, body string) (int, []byte) {
	w := httptest.NewRecorder()
	h.ServeHTTP(w, httptest.NewRequest(method, path, strings.NewReader(body)))
	return w.Code, w.Body.Bytes()
}

func doJSON(h http.Handler, method, path, body string) (int, map[string]any) {
	code, raw := doReq(h, method, path, body)
	var out map[string]any
	_ = json.Unmarshal(raw, &out)
	return code, out
}

func num(m map[string]any, key string) float64 {
	v, _ := m[key].(float64)
	return v
}

func arr(m map[string]any, key string) []any {
	v, _ := m[key].([]any)
	return v
}

func obj(m map[string]any, key string) map[string]any {
	v, _ := m[key].(map[string]any)
	return v
}

func nums(m map[string]any, key string) []float64 {
	a := arr(m, key)
	out := make([]float64, len(a))
	for i, v := range a {
		out[i], _ = v.(float64)
	}
	return out
}

func scenarioBytes(t *testing.T) []byte {
	t.Helper()
	b, err := os.ReadFile("../data/scenario.json")
	if err != nil {
		t.Fatalf("读取场景输入失败: %v", err)
	}
	return b
}

// 手算小样例项目：3 波段、对角化观察者、两种照明、纯散射颜料、
// 零膜厚（R=底色）、恒 1 目标。所有期望颜色均可手算。
const tinyProject = `{
  "provenance": "人工构造的公开合成输入",
  "bands": [400, 500, 600],
  "observer": {"x": [1, 0, 0], "y": [0.5, 0.5, 0], "z": [0, 0, 1]},
  "illuminants": [
    {"id": "warm", "power": [1, 1, 1]},
    {"id": "cool", "power": [0.5, 1.5, 1]}
  ],
  "displayMatrix": [[1, 0, 0], [0, 1, 0], [0, 0, 1]],
  "pigments": [
    {"id": "p1", "costPerUnit": 1, "calibration": {"thickness": 0.5, "black": [0.5, 0.5, 0.5], "white": [1, 1, 1]}},
    {"id": "p2", "costPerUnit": 1, "calibration": {"thickness": 0.5, "black": [0.5, 0.5, 0.5], "white": [1, 1, 1]}}
  ],
  "recipe": {"totalUnits": 1, "units": [1, 0], "thickness": 0, "backing": [0.5, 0.25, 1], "maxActive": 1, "bounds": [[0, 1], [0, 1]], "locked": [null, null]},
  "targetReflectance": [1, 1, 1]
}`

// tieProjectJSON 构造三种完全相同纯散射颜料的项目：所有可行配方的
// 反射率与 ΔE 完全相同，从而把择优完全交给成本/非零数/字典序层。
func tieProjectJSON(costs [3]int, locked [3]any, bounds [][2]int, maxActive int, units [3]int) string {
	pigs := make([]any, 3)
	ids := []string{"pa", "pb", "pc"}
	for i := 0; i < 3; i++ {
		pigs[i] = map[string]any{
			"id": ids[i], "costPerUnit": costs[i],
			"calibration": map[string]any{"thickness": 0.5, "black": []any{0.5, 0.5, 0.5}, "white": []any{1, 1, 1}},
		}
	}
	lk := make([]any, 3)
	for i, v := range locked {
		lk[i] = v
	}
	bd := make([]any, len(bounds))
	for i, b := range bounds {
		bd[i] = []any{b[0], b[1]}
	}
	m := map[string]any{
		"provenance": "人工构造的公开合成输入",
		"bands":      []any{400, 500, 600},
		"observer":   map[string]any{"x": []any{1, 0, 0}, "y": []any{0.5, 0.5, 0}, "z": []any{0, 0, 1}},
		"illuminants": []any{
			map[string]any{"id": "warm", "power": []any{1, 1, 1}},
			map[string]any{"id": "cool", "power": []any{0.5, 1.5, 1}},
		},
		"displayMatrix": []any{[]any{1, 0, 0}, []any{0, 1, 0}, []any{0, 0, 1}},
		"pigments":      pigs,
		"recipe": map[string]any{
			"totalUnits": 2, "units": []any{units[0], units[1], units[2]},
			"thickness": 0.5, "backing": []any{0.1, 0.1, 0.1},
			"maxActive": maxActive, "bounds": bd, "locked": lk,
		},
		"targetReflectance": []any{0.5, 0.5, 0.5},
	}
	b, err := json.Marshal(m)
	if err != nil {
		panic(err)
	}
	return string(b)
}

func cloneProject(m map[string]any) map[string]any {
	b, _ := json.Marshal(m)
	var out map[string]any
	_ = json.Unmarshal(b, &out)
	return out
}

func deepEqualJSON(a, b string) bool {
	var x, y any
	if json.Unmarshal([]byte(a), &x) != nil || json.Unmarshal([]byte(b), &y) != nil {
		return false
	}
	return reflect.DeepEqual(x, y)
}

// ---------- TestTaskNormal：手算小样例核对 ----------

func TestTaskNormal(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// --- K/S 标定反演 ---
		// 纯散射极限手算：Rb=0.5, Rw=1, d0=0.5 → a=1 → K=0, S=Rb/((1-Rb)d0)=2
		k, s, ok := invertBand(0.5, 1.0, 0.5)
		c.Check(ok && k == 0 && math.Abs(s-2) < 1e-12,
			"纯散射极限应得 K=0,S=2，实际 K=%v S=%v ok=%v", k, s, ok)

		// 正算→反演往返（含 K=0 与 K>0）
		for _, ks := range [][2]float64{{0.3, 1.7}, {0, 2.5}, {1.2, 0.4}} {
			rb := layerReflectance(ks[0], ks[1], 0.8, 0)
			rw := layerReflectance(ks[0], ks[1], 0.8, 1)
			k2, s2, ok2 := invertBand(rb, rw, 0.8)
			c.Check(ok2 && math.Abs(k2-ks[0]) < 1e-9 && math.Abs(s2-ks[1]) < 1e-9,
				"K/S 往返不一致: (%v,%v) -> (%v,%v)", ks[0], ks[1], k2, s2)
		}

		// --- 前向模型稳定分支手算 ---
		// 纯散射薄层：q=1/(Sd)=0.625，R=(0.9+0.0625)/(0.9+0.625)=0.9625/1.525
		gotR := layerReflectance(0, 2, 0.8, 0.1)
		c.Check(math.Abs(gotR-0.9625/1.525) < 1e-12, "纯散射薄层 R=%v，期望 %v", gotR, 0.9625/1.525)
		// 零膜厚直接返回底色
		c.Check(layerReflectance(0.7, 1.3, 0, 0.42) == 0.42, "零膜厚应直接返回底色")
		// 很厚薄层：r=0.25 → a=1.25,b=0.75，R∞=1/(a+b)=0.5（tanh 饱和不溢出）
		c.Check(math.Abs(layerReflectance(0.5, 2, 60, 0)-0.5) < 1e-12,
			"厚层极限 R=%v，期望 0.5", layerReflectance(0.5, 2, 60, 0))

		// --- 场景标定值（公开消费者同口径手算锚点） ---
		scenario := scenarioBytes(t)
		hs := NewHandler(scenario)
		code, cal := doJSON(hs, "POST", "/calibrate", `{}`)
		c.Check(code == 200, "calibrate 状态码 %d", code)
		pigs := arr(cal, "pigments")
		c.Check(len(pigs) == 3, "颜料数 %d", len(pigs))
		amberK := nums(pigs[0].(map[string]any), "K")
		amberS := nums(pigs[0].(map[string]any), "S")
		c.Check(math.Abs(amberK[0]-0.2) < 1e-8 && math.Abs(amberS[0]-1) < 1e-8,
			"amber 首波段应反演出 K=0.2,S=1，实际 K=%v S=%v", amberK[0], amberS[0])
		whiteK := nums(pigs[2].(map[string]any), "K")
		whiteS := nums(pigs[2].(map[string]any), "S")
		c.Check(math.Abs(whiteK[0]) < 1e-12 && math.Abs(whiteS[0]-2) < 1e-9,
			"white 应为 K=0,S=2 纯散射极限，实际 K=%v S=%v", whiteK[0], whiteS[0])
		c.Check(num(cal, "version") == 1, "calibrate 不改版本，实际 %v", num(cal, "version"))

		// --- 非线性混合复现目标（体积分数加权 K/S，非平均反射率） ---
		code, ev := doJSON(hs, "POST", "/evaluate", `{"units":[2,2,0]}`)
		c.Check(code == 200, "evaluate 状态码 %d", code)
		var sc map[string]any
		_ = json.Unmarshal(scenario, &sc)
		target := nums(sc, "targetReflectance")
		refl := nums(ev, "reflectance")
		maxDiff := 0.0
		for j := range target {
			maxDiff = math.Max(maxDiff, math.Abs(refl[j]-target[j]))
		}
		c.Check(maxDiff < 1e-8, "混合 [2,2,0] 应复现目标光谱，最大偏差 %v", maxDiff)
		c.Check(num(ev, "worstDeltaE") < 1e-6, "复现目标时 worstDeltaE 应≈0，实际 %v", num(ev, "worstDeltaE"))

		// --- 双照明颜色手算（tiny 项目，零膜厚 R=底色 [0.5,0.25,1]） ---
		ht := NewHandler([]byte(tinyProject))
		code, tev := doJSON(ht, "POST", "/evaluate", `{"units":[1,0]}`)
		c.Check(code == 200, "tiny evaluate 状态码 %d", code)
		trefl := nums(tev, "reflectance")
		c.Check(trefl[0] == 0.5 && trefl[1] == 0.25 && trefl[2] == 1,
			"零膜厚反射率应等于底色，实际 %v", trefl)
		ils := arr(tev, "illuminants")
		c.Check(len(ils) == 2, "应有两个照明结果，实际 %d", len(ils))
		warm := ils[0].(map[string]any)
		cool := ils[1].(map[string]any)
		c.Check(warm["id"] == "warm" && cool["id"] == "cool", "照明顺序应保持输入顺序")

		// warm：k=100/1=100，XYZ=(50,37.5,100)，白点 (100,100,100)
		wx := nums(warm, "XYZ")
		c.Check(math.Abs(wx[0]-50) < 1e-9 && math.Abs(wx[1]-37.5) < 1e-9 && math.Abs(wx[2]-100) < 1e-9,
			"warm XYZ 手算值 (50,37.5,100)，实际 %v", wx)
		cbrt := math.Cbrt
		wantLabW := [3]float64{116*cbrt(0.375) - 16, 500 * (cbrt(0.5) - cbrt(0.375)), 200 * (cbrt(0.375) - 1)}
		wl := nums(warm, "Lab")
		for i := 0; i < 3; i++ {
			c.Check(math.Abs(wl[i]-wantLabW[i]) < 1e-9, "warm Lab[%d] 期望 %v 实际 %v", i, wantLabW[i], wl[i])
		}
		// 手算锚点（cbrt(0.375)=0.7211247851537042）
		c.Check(math.Abs(wl[0]-67.65047511783369) < 1e-6 && math.Abs(wl[1]-36.2878704151978) < 1e-6 && math.Abs(wl[2]+55.77504296925916) < 1e-6,
			"warm Lab 手算锚点 (67.6505,36.2879,-55.7750)，实际 %v", wl)

		// cool：k=100/1=100，XYZ=(25,31.25,100)，白点 (50,100,100)
		cx := nums(cool, "XYZ")
		c.Check(math.Abs(cx[0]-25) < 1e-9 && math.Abs(cx[1]-31.25) < 1e-9 && math.Abs(cx[2]-100) < 1e-9,
			"cool XYZ 手算值 (25,31.25,100)，实际 %v", cx)
		wantLabC := [3]float64{116*cbrt(0.3125) - 16, 500 * (cbrt(0.5) - cbrt(0.3125)), 200 * (cbrt(0.3125) - 1)}
		cl := nums(cool, "Lab")
		for i := 0; i < 3; i++ {
			c.Check(math.Abs(cl[i]-wantLabC[i]) < 1e-9, "cool Lab[%d] 期望 %v 实际 %v", i, wantLabC[i], cl[i])
		}
		c.Check(math.Abs(cl[0]-62.7181) < 1e-3 && math.Abs(cl[1]-57.5481) < 1e-3 && math.Abs(cl[2]+64.2791) < 1e-3,
			"cool Lab 手算锚点 (62.7181,57.5481,-64.2791)，实际 %v", cl)

		// 目标为全 1：两照明目标 Lab 均为 (100,0,0)
		tlabW := nums(obj(warm, "target"), "Lab")
		c.Check(tlabW[0] == 100 && tlabW[1] == 0 && tlabW[2] == 0, "目标 Lab 应为 (100,0,0)，实际 %v", tlabW)

		// ΔE76 手算锚点；worstDeltaE 为两者较大者
		deW := num(warm, "deltaE")
		deC := num(cool, "deltaE")
		c.Check(math.Abs(deW-73.9875) < 1e-3, "warm ΔE 手算锚点 73.9875，实际 %v", deW)
		c.Check(math.Abs(deC-93.9868) < 1e-3, "cool ΔE 手算锚点 93.9868，实际 %v", deC)
		c.Check(num(tev, "worstDeltaE") == math.Max(deW, deC) && num(tev, "worstDeltaE") == deC,
			"worstDeltaE 应为两照明较大者 %v，实际 %v", deC, num(tev, "worstDeltaE"))

		// 显示色块：恒等显示矩阵 → rgb=gamma(XYZ/100)，夹取不改 Lab/ΔE
		gamma := func(v float64) float64 {
			if v <= 0.0031308 {
				return 12.92 * v
			}
			return 1.055*math.Pow(v, 1.0/2.4) - 0.055
		}
		wrgb := nums(warm, "rgb")
		c.Check(math.Abs(wrgb[0]-gamma(0.5)) < 1e-12 && math.Abs(wrgb[2]-1) < 1e-12,
			"warm rgb 应为 (gamma(0.5),gamma(0.375),1)，实际 %v", wrgb)
		c.Check(math.Abs(wrgb[0]-0.7353569830524495) < 1e-9, "gamma(0.5) 手算锚点，实际 %v", wrgb[0])
		c.Check(math.Abs(wrgb[1]-0.6461) < 1e-3, "gamma(0.375) 手算锚点 0.6461，实际 %v", wrgb[1])
		c.Check(num(tev, "cost") == 1, "份数 [1,0]×单价1 成本应为 1，实际 %v", num(tev, "cost"))

		// --- /input 只读原始输入 ---
		code, raw := doReq(hs, "GET", "/input", "")
		c.Check(code == 200 && deepEqualJSON(string(raw), string(scenario)),
			"/input 应原样返回原始输入，状态码 %d", code)
	})
}

// ---------- TestTaskInteraction：交互流程与择优层次 ----------

func TestTaskInteraction(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// --- A. 锁定/约束下的全局最优与全部择优层次（相同颜料 → ΔE 全并列） ---
		type tieCase struct {
			name      string
			costs     [3]int
			locked    [3]any
			bounds    [][2]int
			maxActive int
			units     [3]int
			want      [3]int
			wantCount int
			wantCost  int
		}
		open := [][2]int{{0, 2}, {0, 2}, {0, 2}}
		cases := []tieCase{
			// 成本层：最便宜颜料独得全部份数
			{"成本择优", [3]int{5, 3, 7}, [3]any{nil, nil, nil}, open, 3, [3]int{0, 2, 0}, [3]int{0, 2, 0}, 6, 6},
			// 字典序层：[2,0,0] 与 [0,2,0] 成本/非零数并列 → 字典序最小 [0,2,0]
			{"字典序择优", [3]int{3, 3, 7}, [3]any{nil, nil, nil}, open, 3, [3]int{0, 2, 0}, [3]int{0, 2, 0}, 6, 6},
			// 非零数层：成本全并列 → 非零数最少（1）→ 字典序最小 [0,0,2]
			{"非零数择优", [3]int{3, 3, 3}, [3]any{nil, nil, nil}, open, 3, [3]int{0, 2, 0}, [3]int{0, 0, 2}, 6, 6},
			// 锁定：pb=1 → 可行 [1,1,0]/[0,1,1]，成本 8<10
			{"锁定约束", [3]int{5, 3, 7}, [3]any{nil, 1, nil}, open, 3, [3]int{1, 1, 0}, [3]int{1, 1, 0}, 2, 8},
			// 上下界：pa 禁用 → [0,2,0]/[0,1,1]/[0,0,2]，成本 6<10<14
			{"上下界约束", [3]int{5, 3, 7}, [3]any{nil, nil, nil}, [][2]int{{0, 0}, {0, 2}, {0, 2}}, 3, [3]int{0, 2, 0}, [3]int{0, 2, 0}, 3, 6},
			// 最多非零=1：仅 [2,0,0]/[0,2,0]/[0,0,2] 可行
			{"最多非零约束", [3]int{5, 3, 7}, [3]any{nil, nil, nil}, open, 1, [3]int{0, 2, 0}, [3]int{0, 2, 0}, 3, 6},
			// 当前份数 [2,0,0] 不影响最优结果
			{"与当前份数无关", [3]int{5, 3, 7}, [3]any{nil, nil, nil}, open, 3, [3]int{2, 0, 0}, [3]int{0, 2, 0}, 6, 6},
		}
		var refDeltaE float64
		for idx, tc := range cases {
			h := NewHandler([]byte(tieProjectJSON(tc.costs, tc.locked, tc.bounds, tc.maxActive, tc.units)))
			code, sol := doJSON(h, "POST", "/solve", `{}`)
			c.Check(code == 200, "%s: solve 状态码 %d (%v)", tc.name, code, sol)
			if code != 200 {
				continue
			}
			got := nums(sol, "units")
			c.Check(int(got[0]) == tc.want[0] && int(got[1]) == tc.want[1] && int(got[2]) == tc.want[2],
				"%s: 最优份数期望 %v 实际 %v", tc.name, tc.want, got)
			c.Check(int(num(sol, "feasibleCount")) == tc.wantCount,
				"%s: 可行配方数期望 %d 实际 %v", tc.name, tc.wantCount, num(sol, "feasibleCount"))
			c.Check(int(num(sol, "cost")) == tc.wantCost,
				"%s: 成本期望 %d 实际 %v", tc.name, tc.wantCost, num(sol, "cost"))
			// 两个照明各自残差都保留，worstDeltaE 为较大者
			ils := arr(sol, "illuminants")
			c.Check(len(ils) == 2, "%s: 应保留两个照明残差", tc.name)
			de0 := num(ils[0].(map[string]any), "deltaE")
			de1 := num(ils[1].(map[string]any), "deltaE")
			c.Check(num(sol, "worstDeltaE") == math.Max(de0, de1),
				"%s: worstDeltaE 应为两照明较大者", tc.name)
			if idx == 0 {
				refDeltaE = num(sol, "worstDeltaE")
			} else if tc.name != "锁定约束" && tc.name != "上下界约束" && tc.name != "最多非零约束" {
				// 颜料完全相同 → 任何配方 ΔE 相同
				c.Check(math.Abs(num(sol, "worstDeltaE")-refDeltaE) < 1e-12,
					"%s: 相同颜料下 ΔE 应完全一致", tc.name)
			}
			// solve 仅预览：当前配方与版本不变
			code2, pr2 := doJSON(h, "GET", "/project", "")
			c.Check(code2 == 200 && num(pr2, "version") == 1, "%s: solve 不应改版本", tc.name)
			curUnits := nums(obj(obj(pr2, "project"), "recipe"), "units")
			c.Check(int(curUnits[0]) == tc.units[0] && int(curUnits[1]) == tc.units[1] && int(curUnits[2]) == tc.units[2],
				"%s: solve 不应改当前份数，实际 %v", tc.name, curUnits)
		}

		// --- B. 场景流程：预览不落地、确认应用、过期拒绝 ---
		scenario := scenarioBytes(t)
		h := NewHandler(scenario)
		code, pr := doJSON(h, "GET", "/project", "")
		c.Check(code == 200 && num(pr, "version") == 1, "初始版本应为 1，实际 %v", num(pr, "version"))
		cur := nums(obj(obj(pr, "project"), "recipe"), "units")
		c.Check(cur[0] == 4 && cur[1] == 0 && cur[2] == 0, "初始份数 [4,0,0]，实际 %v", cur)

		code, sol := doJSON(h, "POST", "/solve", `{}`)
		c.Check(code == 200, "solve 状态码 %d", code)
		su := nums(sol, "units")
		c.Check(su[0] == 2 && su[1] == 2 && su[2] == 0, "场景最优应为 [2,2,0]，实际 %v", su)
		c.Check(num(sol, "worstDeltaE") < 1e-9, "精确命中目标 worstDeltaE≈0，实际 %v", num(sol, "worstDeltaE"))
		c.Check(int(num(sol, "feasibleCount")) == 15, "可行配方数 C(6,2)=15，实际 %v", num(sol, "feasibleCount"))
		_, prAfterSolve := doJSON(h, "GET", "/project", "")
		cur = nums(obj(obj(prAfterSolve, "project"), "recipe"), "units")
		c.Check(num(prAfterSolve, "version") == 1 && cur[0] == 4 && cur[1] == 0,
			"solve 预览不得改当前配方/版本，实际 version=%v units=%v", num(prAfterSolve, "version"), cur)

		code, ev := doJSON(h, "POST", "/evaluate", `{"units":[2,2,0]}`)
		c.Check(code == 200 && num(ev, "version") == 1, "evaluate 预览不改版本，实际 %v", num(ev, "version"))

		code, ap := doJSON(h, "POST", "/apply", `{"version":1,"units":[2,2,0]}`)
		c.Check(code == 200 && num(ap, "version") == 2, "确认应用后版本应为 2，实际 %v", num(ap, "version"))
		au := nums(obj(obj(ap, "project"), "recipe"), "units")
		c.Check(au[0] == 2 && au[1] == 2 && au[2] == 0, "应用后份数 [2,2,0]，实际 %v", au)
		// 应用只替换份数：标定与目标不动
		apPigs := arr(obj(ap, "project"), "pigments")
		amberCal := obj(apPigs[0].(map[string]any), "calibration")
		c.Check(nums(amberCal, "black")[0] == 0.30554866026107885, "应用不得改标定")
		c.Check(nums(obj(ap, "project"), "targetReflectance")[0] == 0.3613137565040559, "应用不得改目标")

		code, _ = doJSON(h, "POST", "/apply", `{"version":1,"units":[4,0,0]}`)
		c.Check(code == 409, "过期候选应 409，实际 %d", code)
		_, pr2 := doJSON(h, "GET", "/project", "")
		c.Check(num(pr2, "version") == 2, "失败的 apply 不得改版本，实际 %v", num(pr2, "version"))

		// --- C. 保存/重导入复现（派生 K/S 不入项目 JSON） ---
		_, savedRaw := doReq(h, "GET", "/project", "")
		var saved map[string]any
		_ = json.Unmarshal(savedRaw, &saved)
		savedProj := obj(saved, "project")
		for _, p := range arr(savedProj, "pigments") {
			pm := p.(map[string]any)
			_, hasK := pm["K"]
			_, hasS := pm["S"]
			c.Check(!hasK && !hasS, "项目 JSON 不应包含派生 K/S 字段")
		}
		projBytes, _ := json.Marshal(savedProj)
		code, re := doJSON(h, "POST", "/project", string(projBytes))
		c.Check(code == 200 && num(re, "version") == 3, "重导入后版本应为 3，实际 %v", num(re, "version"))
		_, reRaw := doReq(h, "GET", "/project", "")
		var reGot map[string]any
		_ = json.Unmarshal(reRaw, &reGot)
		reProjBytes, _ := json.Marshal(obj(reGot, "project"))
		c.Check(deepEqualJSON(string(projBytes), string(reProjBytes)),
			"保存/重导入应复现原始标定、配比与目标")
		_, cal2 := doJSON(h, "POST", "/calibrate", `{}`)
		c.Check(math.Abs(nums(arr(cal2, "pigments")[0].(map[string]any), "K")[0]-0.2) < 1e-8,
			"重导入后 K/S 仍从原始标定反演（amber K[0]=0.2）")
		_, ev2 := doJSON(h, "POST", "/evaluate", `{"units":[2,2,0]}`)
		c.Check(num(ev2, "worstDeltaE") < 1e-6, "重导入后评估仍复现目标")

		// --- D. 改标定后旧候选失效、派生参数重算 ---
		_, sol3 := doJSON(h, "POST", "/solve", `{}`)
		candUnits := nums(sol3, "units")
		candRefl := nums(sol3, "reflectance")
		c.Check(num(sol3, "version") == 3, "候选应基于版本 3，实际 %v", num(sol3, "version"))
		modProj := cloneProject(obj(reGot, "project"))
		calArr := arr(modProj, "pigments")
		cal0 := obj(calArr[0].(map[string]any), "calibration")
		black0 := nums(cal0, "black")
		black0[0] += 0.01
		cal0["black"] = black0
		code, mod := doJSON(h, "POST", "/project", mustJSON(modProj))
		c.Check(code == 200 && num(mod, "version") == 4, "改标定后版本应为 4，实际 %v", num(mod, "version"))
		code, stale := doJSON(h, "POST", "/apply",
			fmt.Sprintf(`{"version":3,"units":[%d,%d,%d]}`, int(candUnits[0]), int(candUnits[1]), int(candUnits[2])))
		c.Check(code == 409, "改标定后确认旧候选应 409，实际 %d (%v)", code, stale)
		_, ev3 := doJSON(h, "POST", "/evaluate",
			fmt.Sprintf(`{"units":[%d,%d,%d]}`, int(candUnits[0]), int(candUnits[1]), int(candUnits[2])))
		newRefl := nums(ev3, "reflectance")
		c.Check(math.Abs(newRefl[0]-candRefl[0]) > 1e-6,
			"改标定后同份数光谱应重算（旧 %v 新 %v）", candRefl[0], newRefl[0])
		_, prFinal := doJSON(h, "GET", "/project", "")
		fu := nums(obj(obj(prFinal, "project"), "recipe"), "units")
		c.Check(fu[0] == 2 && fu[1] == 2 && fu[2] == 0, "过期候选不得覆盖当前配方，实际 %v", fu)
	})
}

func mustJSON(v any) string {
	b, err := json.Marshal(v)
	if err != nil {
		panic(err)
	}
	return string(b)
}

// ---------- TestTaskFailure：非法输入与失败分支 ----------

func TestTaskFailure(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		scenario := scenarioBytes(t)
		h := NewHandler(scenario)
		_, beforeRaw := doReq(h, "GET", "/project", "")
		var before map[string]any
		_ = json.Unmarshal(beforeRaw, &before)
		baseProj := obj(before, "project")

		// 每次失败提交后：422 带 path，版本与上一份有效设计不被覆盖
		expectReject := func(proj map[string]any, wantPath, what string) {
			code, out := doJSON(h, "POST", "/project", mustJSON(proj))
			c.Check(code == 422, "%s: 应 422，实际 %d (%v)", what, code, out)
			errObj := obj(out, "error")
			c.Check(errObj != nil && obj(out, "error")["path"] == wantPath,
				"%s: 错误 path 期望 %q 实际 %v", what, wantPath, errObj)
			code2, after := doJSON(h, "GET", "/project", "")
			c.Check(code2 == 200 && num(after, "version") == 1,
				"%s: 失败后版本应保持 1，实际 %v", what, num(after, "version"))
			c.Check(deepEqualJSON(mustJSON(obj(after, "project")), mustJSON(baseProj)),
				"%s: 失败不得覆盖上一份有效设计", what)
		}

		// 非法标定：定位到颜料/波段
		m := cloneProject(baseProj)
		cal := obj(arr(m, "pigments")[1].(map[string]any), "calibration")
		bk := nums(cal, "black")
		bk[2] = 0
		cal["black"] = bk
		expectReject(m, "pigments[1].calibration.black[2]", "黑底为 0")

		m = cloneProject(baseProj)
		cal = obj(arr(m, "pigments")[1].(map[string]any), "calibration")
		wt := nums(cal, "white")
		wt[0] = nums(cal, "black")[0] // Rw <= Rb
		cal["white"] = wt
		expectReject(m, "pigments[1].calibration.white[0]", "白底不大于黑底")

		m = cloneProject(baseProj)
		cal = obj(arr(m, "pigments")[1].(map[string]any), "calibration")
		wt = nums(cal, "white")
		wt[1] = 1.5
		cal["white"] = wt
		expectReject(m, "pigments[1].calibration.white[1]", "白底超过 1")

		m = cloneProject(baseProj)
		cal = obj(arr(m, "pigments")[0].(map[string]any), "calibration")
		bk = nums(cal, "black")
		bk[0] = 1
		cal["black"] = bk
		expectReject(m, "pigments[0].calibration.black[0]", "黑底达到 1")

		// 结构非法：重复 ID / 波段非递增 / 尺寸不匹配 / 值域
		m = cloneProject(baseProj)
		arr(m, "pigments")[1].(map[string]any)["id"] = "amber"
		expectReject(m, "pigments[1].id", "颜料 ID 重复")

		m = cloneProject(baseProj)
		bands := nums(m, "bands")
		bands[1] = bands[0]
		m["bands"] = bands
		expectReject(m, "bands[1]", "bands 非递增")

		m = cloneProject(baseProj)
		obs := obj(m, "observer")
		obs["x"] = []any{0.3, 0.05}
		expectReject(m, "observer.x", "observer 尺寸不匹配")

		m = cloneProject(baseProj)
		tg := nums(m, "targetReflectance")
		tg[0] = 1.2
		m["targetReflectance"] = tg
		expectReject(m, "targetReflectance[0]", "目标超出 [0,1]")

		m = cloneProject(baseProj)
		rec := obj(m, "recipe")
		rec["units"] = []any{3, 0, 0}
		expectReject(m, "recipe.units", "份数和不等于总份数")

		m = cloneProject(baseProj)
		rec = obj(m, "recipe")
		rec["bounds"] = []any{[]any{0, 3}, []any{0, 4}, []any{0, 4}}
		expectReject(m, "recipe.units[0]", "当前份数越界")

		m = cloneProject(baseProj)
		rec = obj(m, "recipe")
		rec["locked"] = []any{3, nil, nil}
		expectReject(m, "recipe.units[0]", "当前份数未满足锁定")

		// 非有限数字（1e999）与畸形 JSON
		bad := strings.Replace(string(scenario), "0.30554866026107885", "1e999", 1)
		code, out := doJSON(h, "POST", "/project", bad)
		c.Check(code == 422 && obj(out, "error") != nil, "非有限数字应 422，实际 %d", code)
		code, _ = doJSON(h, "POST", "/project", `{"bands":`)
		c.Check(code == 422, "畸形 JSON 应 422，实际 %d", code)
		_, afterBad := doJSON(h, "GET", "/project", "")
		c.Check(num(afterBad, "version") == 1, "非有限/畸形输入不得改版本")

		// --- 空可行集：maxActive=1 且单颜料上界 2 < 总份数 4 ---
		m = cloneProject(baseProj)
		rec = obj(m, "recipe")
		rec["maxActive"] = 1
		rec["bounds"] = []any{[]any{0, 2}, []any{0, 2}, []any{0, 2}}
		rec["units"] = []any{2, 2, 0} // 当前份数满足总和/上下界/锁定即可保存
		code, okOut := doJSON(h, "POST", "/project", mustJSON(m))
		c.Check(code == 200 && num(okOut, "version") == 2, "合法项目应保存，实际 %d (%v)", code, okOut)
		code, noRec := doJSON(h, "POST", "/solve", `{}`)
		c.Check(code == 422, "空可行集应 422，实际 %d", code)
		c.Check(obj(noRec, "error")["code"] == "NO_RECIPE",
			"空可行集错误码应为 NO_RECIPE，实际 %v", obj(noRec, "error"))
		_, afterSolve := doJSON(h, "GET", "/project", "")
		c.Check(num(afterSolve, "version") == 2, "NO_RECIPE 不得改版本/配方")

		// apply 须满足全部当前约束（含 maxActive）
		code, _ = doJSON(h, "POST", "/apply", `{"version":2,"units":[2,2,0]}`)
		c.Check(code == 422, "违反 maxActive 的 apply 应 422，实际 %d", code)
		code, _ = doJSON(h, "POST", "/apply", `{"version":2,"units":[1,1,1]}`)
		c.Check(code == 422, "份数和不对的 apply 应 422，实际 %d", code)
		code, _ = doJSON(h, "POST", "/apply", `{"version":99,"units":[0,4,0]}`)
		c.Check(code == 409, "版本不符的 apply 应 409，实际 %d", code)
		_, afterApply := doJSON(h, "GET", "/project", "")
		c.Check(num(afterApply, "version") == 2, "失败 apply 不得改版本")

		// evaluate 结构校验
		code, _ = doJSON(h, "POST", "/evaluate", `{"units":[1,1]}`)
		c.Check(code == 422, "份数长度不符应 422，实际 %d", code)
		code, evBad := doJSON(h, "POST", "/evaluate", `{"units":[-1,4,1]}`)
		c.Check(code == 422 && obj(evBad, "error")["path"] == "units[0]",
			"负份数应 422 且定位 units[0]，实际 %d %v", code, evBad)
		code, _ = doJSON(h, "POST", "/evaluate", `{"units":[2,2,1]}`)
		c.Check(code == 422, "份数和超出总份数应 422，实际 %d", code)

		// 路由与方法
		code, _ = doReq(h, "GET", "/nope", "")
		c.Check(code == 404, "未知路径应 404，实际 %d", code)
		code, _ = doReq(h, "PUT", "/project", `{}`)
		c.Check(code == 405, "方法不符应 405，实际 %d", code)

		// /input 始终为原始输入，不受失败/成功提交影响
		code, raw := doReq(h, "GET", "/input", "")
		c.Check(code == 200 && deepEqualJSON(string(raw), string(scenario)),
			"/input 应保持原始输入，状态码 %d", code)

		// 页面可访问
		code, page := doReq(h, "GET", "/", "")
		c.Check(code == 200 && strings.Contains(string(page), "颜料薄层配色工作台"),
			"工作台页面应可访问，状态码 %d", code)

		// 初始输入非法：项目接口 422，/input 仍可读，POST /project 可修复
		hBad := NewHandler([]byte(`{"bands":[1,2]}`))
		code, badPr := doJSON(hBad, "GET", "/project", "")
		c.Check(code == 422 && obj(badPr, "error") != nil, "非法初始输入应 422，实际 %d", code)
		code, rawBad := doReq(hBad, "GET", "/input", "")
		c.Check(code == 200 && string(rawBad) == `{"bands":[1,2]}`, "/input 应保留原始字节")
		code, fixed := doJSON(hBad, "POST", "/project", tinyProject)
		c.Check(code == 200 && num(fixed, "version") == 2, "修复后版本应为 2，实际 %v", num(fixed, "version"))
		code, fixedCal := doJSON(hBad, "POST", "/calibrate", `{}`)
		c.Check(code == 200 && len(arr(fixedCal, "pigments")) == 2, "修复后标定可反演")
	})
}
