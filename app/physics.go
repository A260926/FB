package app

import (
	"math"
	"strconv"
)

// ---------- 标定反演（黑/白底 -> 每波段 K、S） ----------

// invertBand 由同一厚度 d0 下黑底反射率 rb、白底反射率 rw 反演单波段
// 吸收 K 与散射 S。要求 0<rb<1 且 rb<rw<=1。
// T²=(Rw-Rb)(1-Rb)，a=(1+Rb²-T²)/(2Rb)；
// |a-1|<=1e-12 为 K=0 极限：S=Rb/((1-Rb)d0)；
// 否则 b=sqrt((a-1)(a+1))，S=asinh(b·Rb/T)/(b·d0)，K=(a-1)S。
// a<1-1e-12 或结果非有限/S<=0/K<0 时拒绝（不把负 K 夹成 0）。
func invertBand(rb, rw, d0 float64) (k, s float64, ok bool) {
	if !finite(rb) || !finite(rw) || !(rb > 0 && rb < 1) || !(rw > rb && rw <= 1) {
		return 0, 0, false
	}
	t2 := (rw - rb) * (1 - rb)
	t := math.Sqrt(t2)
	a := (1 + rb*rb - t2) / (2 * rb)
	if a < 1-1e-12 {
		return 0, 0, false
	}
	if math.Abs(a-1) <= 1e-12 {
		k, s = 0, rb/((1-rb)*d0)
	} else {
		b := math.Sqrt((a - 1) * (a + 1))
		s = math.Asinh(b*rb/t) / (b * d0)
		k = (a - 1) * s
	}
	if !finite(k) || !finite(s) || s <= 0 || k < 0 {
		return 0, 0, false
	}
	return k, s, true
}

// deriveKS 从当前项目的原始标定逐波段反演 K/S。
// 每次请求现算，保证改标定后不会沿用旧派生参数。
func deriveKS(p *Project) (K, S [][]float64, aerr *apiError) {
	nb := len(p.Bands)
	K = make([][]float64, len(p.Pigments))
	S = make([][]float64, len(p.Pigments))
	for i, pg := range p.Pigments {
		K[i] = make([]float64, nb)
		S[i] = make([]float64, nb)
		for j := 0; j < nb; j++ {
			k, s, ok := invertBand(pg.Calibration.Black[j], pg.Calibration.White[j], pg.Calibration.Thickness)
			if !ok {
				return nil, nil, invalid(bandPath(i, j), "黑/白底标定无物理解（须有限、S>0、K>=0）")
			}
			K[i][j], S[i][j] = k, s
		}
	}
	return K, S, nil
}

func bandPath(i, j int) string {
	return "pigments[" + strconv.Itoa(i) + "].calibration.black[" + strconv.Itoa(j) + "]"
}

// ---------- 有限厚度单层前向模型 ----------

// layerReflectance 单层均匀颜料：r=K/S，a=1+r，b=sqrt(r(r+2))，
// q=b/tanh(b·S·d)，R=(1-Rg·a+Rg·q)/(a-Rg+q)。
// K=0 时 q=1/(S·d)；d=0 直接 R=Rg。用 tanh 而非 exp，厚层不溢出。
func layerReflectance(k, s, d, rg float64) float64 {
	if d == 0 {
		return rg
	}
	r := k / s
	a := 1 + r
	var q float64
	if r <= 0 {
		q = 1 / (s * d)
	} else {
		b := math.Sqrt(r * (r + 2))
		q = b / math.Tanh(b*s*d)
	}
	R := (1 - rg*a + rg*q) / (a - rg + q)
	// 正确范围内的 1e-12 舍入夹回 [0,1]
	if R < 0 && R > -1e-12 {
		R = 0
	} else if R > 1 && R < 1+1e-12 {
		R = 1
	}
	return R
}

// mixReflectance 体积分数（份数/总份数）加权 K、S 后过有限厚度模型；
// 不平均反射率或 RGB。
func mixReflectance(p *Project, K, S [][]float64, units []int) []float64 {
	nb := len(p.Bands)
	out := make([]float64, nb)
	U := float64(p.Recipe.TotalUnits)
	for j := 0; j < nb; j++ {
		var km, sm float64
		for i := range p.Pigments {
			f := float64(units[i]) / U
			km += f * K[i][j]
			sm += f * S[i][j]
		}
		out[j] = layerReflectance(km, sm, p.Recipe.Thickness, p.Recipe.Backing[j])
	}
	return out
}

// ---------- 色度 ----------

// xyzOf 在照明 illum 下对反射率 R 积分 XYZ：k=100/Σ(I·ȳ)，
// XYZ=k·Σ_j I_j·R_j·[x̄,ȳ,z̄]。
func xyzOf(R []float64, illum []float64, obs Observer) [3]float64 {
	var sx, sy, sz, norm float64
	for j := range R {
		norm += illum[j] * obs.Y[j]
		sx += illum[j] * R[j] * obs.X[j]
		sy += illum[j] * R[j] * obs.Y[j]
		sz += illum[j] * R[j] * obs.Z[j]
	}
	k := 100 / norm
	return [3]float64{k * sx, k * sy, k * sz}
}

// labOf 白点归一 Lab：f(t)=cbrt(t)（t>(6/29)³），否则 t/(3(6/29)²)+4/29。
func labOf(xyz, white [3]float64) [3]float64 {
	const d = 6.0 / 29.0
	f := func(t float64) float64 {
		if t > d*d*d {
			return math.Cbrt(t)
		}
		return t/(3*d*d) + 4.0/29.0
	}
	fx, fy, fz := f(xyz[0]/white[0]), f(xyz[1]/white[1]), f(xyz[2]/white[2])
	return [3]float64{116*fy - 16, 500 * (fx - fy), 200 * (fy - fz)}
}

// deltaE76 为两个 Lab 的欧氏距离。
func deltaE76(a, b [3]float64) float64 {
	d0, d1, d2 := a[0]-b[0], a[1]-b[1], a[2]-b[2]
	return math.Sqrt(d0*d0 + d1*d1 + d2*d2)
}

// rgbOf 仅供色块显示：displayMatrix×(XYZ/100)，逐分量夹 [0,1] 后 gamma。
// 显示夹取不回写 XYZ/Lab/色差。
func rgbOf(xyz [3]float64, m [][]float64) [3]float64 {
	var out [3]float64
	for i := 0; i < 3; i++ {
		v := (m[i][0]*xyz[0] + m[i][1]*xyz[1] + m[i][2]*xyz[2]) / 100
		if v < 0 {
			v = 0
		} else if v > 1 {
			v = 1
		}
		if v <= 0.0031308 {
			out[i] = 12.92 * v
		} else {
			out[i] = 1.055*math.Pow(v, 1.0/2.4) - 0.055
		}
	}
	return out
}

// ---------- 评估 ----------

// colorInfo 为某照明下一组 XYZ/Lab/rgb。
type colorInfo struct {
	XYZ [3]float64 `json:"XYZ"`
	Lab [3]float64 `json:"Lab"`
	RGB [3]float64 `json:"rgb"`
}

// illumResult 为某照明下当前配方的颜色与对目标的 ΔE76，附带目标颜色。
type illumResult struct {
	ID     string     `json:"id"`
	XYZ    [3]float64 `json:"XYZ"`
	Lab    [3]float64 `json:"Lab"`
	RGB    [3]float64 `json:"rgb"`
	DeltaE float64    `json:"deltaE"`
	Target *colorInfo `json:"target"`
}

// evalResult 为评估输出：反射光谱、双照明结果、最差 ΔE 与成本。
type evalResult struct {
	Reflectance []float64     `json:"reflectance"`
	Illuminants []illumResult `json:"illuminants"`
	WorstDeltaE float64       `json:"worstDeltaE"`
	Cost        int           `json:"cost"`
}

// evaluateUnits 用临时份数与当前项目其余设置求值，不修改项目。
func evaluateUnits(p *Project, units []int) (*evalResult, *apiError) {
	K, S, aerr := deriveKS(p)
	if aerr != nil {
		return nil, aerr
	}
	R := mixReflectance(p, K, S, units)
	res := &evalResult{Reflectance: R}
	ones := make([]float64, len(p.Bands))
	for j := range ones {
		ones[j] = 1
	}
	for _, il := range p.Illuminants {
		white := xyzOf(ones, il.Power, p.Observer)
		xyz := xyzOf(R, il.Power, p.Observer)
		lab := labOf(xyz, white)
		txyz := xyzOf(p.TargetReflectance, il.Power, p.Observer)
		tlab := labOf(txyz, white)
		de := deltaE76(lab, tlab)
		res.Illuminants = append(res.Illuminants, illumResult{
			ID: il.ID, XYZ: xyz, Lab: lab, RGB: rgbOf(xyz, p.DisplayMatrix), DeltaE: de,
			Target: &colorInfo{XYZ: txyz, Lab: tlab, RGB: rgbOf(txyz, p.DisplayMatrix)},
		})
		if de > res.WorstDeltaE {
			res.WorstDeltaE = de
		}
	}
	for i, u := range units {
		res.Cost += u * p.Pigments[i].CostPerUnit
	}
	return res, nil
}

// ---------- 全局求解 ----------

// solveProject 在全部可行整数向量中最小化 max(两照明 ΔE76)，
// 同值（绝对 1e-9）依次按成本、非零颜料数、份数字典序择优。
// 返回最优份数、搜索过的可行配方数与最优评估结果。
func solveProject(p *Project) (best []int, feasibleCount int, res *evalResult, aerr *apiError) {
	n := len(p.Pigments)
	total := p.Recipe.TotalUnits
	lo := make([]int, n)
	hi := make([]int, n)
	for i := 0; i < n; i++ {
		lo[i], hi[i] = p.Recipe.Bounds[i][0], p.Recipe.Bounds[i][1]
		if lk := p.Recipe.Locked[i]; lk != nil {
			lo[i], hi[i] = *lk, *lk
		}
	}
	// 后缀和用于剪枝
	sufLo := make([]int, n+1)
	sufHi := make([]int, n+1)
	for i := n - 1; i >= 0; i-- {
		sufLo[i] = sufLo[i+1] + lo[i]
		sufHi[i] = sufHi[i+1] + hi[i]
	}
	if sufLo[0] > total || sufHi[0] < total {
		return nil, 0, nil, noRecipe()
	}
	units := make([]int, n)
	var bestUnits []int
	var bestRes *evalResult
	var bestObj float64
	bestActive := 0
	var walk func(i, remaining, active int)
	walk = func(i, remaining, active int) {
		if i == n {
			if remaining != 0 {
				return
			}
			feasibleCount++
			r, e := evaluateUnits(p, units)
			if e != nil {
				return // 项目已校验，不会发生
			}
			obj := r.WorstDeltaE
			act := 0
			for _, u := range units {
				if u > 0 {
					act++
				}
			}
			if bestUnits == nil || candidateBetter(obj, bestObj, r.Cost, bestRes.Cost, act, bestActive, units, bestUnits) {
				bestObj, bestRes, bestActive = obj, r, act
				bestUnits = append([]int(nil), units...)
			}
			return
		}
		for v := lo[i]; v <= hi[i] && v <= remaining; v++ {
			na := active
			if v > 0 {
				na++
			}
			if na > p.Recipe.MaxActive {
				continue
			}
			rem := remaining - v
			if rem < sufLo[i+1] || rem > sufHi[i+1] {
				continue
			}
			units[i] = v
			walk(i+1, rem, na)
		}
	}
	walk(0, total, 0)
	if bestUnits == nil {
		return nil, feasibleCount, nil, noRecipe()
	}
	return bestUnits, feasibleCount, bestRes, nil
}

// candidateBetter 实现择优层次：主目标（绝对 1e-9 同值）→ 成本 →
// 非零颜料数 → 份数向量原顺序字典序最小。不按遍历顺序择优。
func candidateBetter(obj, bestObj float64, cost, bestCost, active, bestActive int, units, best []int) bool {
	if obj < bestObj-1e-9 {
		return true
	}
	if obj > bestObj+1e-9 {
		return false
	}
	if cost != bestCost {
		return cost < bestCost
	}
	if active != bestActive {
		return active < bestActive
	}
	for i := range units {
		if units[i] != best[i] {
			return units[i] < best[i]
		}
	}
	return false
}
