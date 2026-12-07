// Package app 实现颜料薄层配色工作台：黑/白底标定反演 K/S、
// 体积分数加权混合、有限厚度单层模型、双照明色度与全局配方求解。
//
// 输入为人工构造的公开合成输入，所有数学见 CONTRACT.md。
package app

import (
	"fmt"
	"math"
)

// ---------- 项目数据结构（与输入 JSON 同构） ----------

// Observer 为观察者三色权重，长度与 bands 相同。
type Observer struct {
	X []float64 `json:"x"`
	Y []float64 `json:"y"`
	Z []float64 `json:"z"`
}

// Illuminant 为照明功率分布。
type Illuminant struct {
	ID    string    `json:"id"`
	Power []float64 `json:"power"`
}

// Calibration 为某颜料在厚度 Thickness 下黑底/白底反射率原始观测。
type Calibration struct {
	Thickness float64   `json:"thickness"`
	Black     []float64 `json:"black"`
	White     []float64 `json:"white"`
}

// Pigment 为一种颜料及其原始标定；派生 K/S 不落盘、不进项目 JSON。
type Pigment struct {
	ID          string      `json:"id"`
	CostPerUnit int         `json:"costPerUnit"`
	Calibration Calibration `json:"calibration"`
}

// Recipe 为当前配方与求解约束。
type Recipe struct {
	TotalUnits int       `json:"totalUnits"`
	Units      []int     `json:"units"`
	Thickness  float64   `json:"thickness"`
	Backing    []float64 `json:"backing"`
	MaxActive  int       `json:"maxActive"`
	Bounds     [][]int   `json:"bounds"`
	Locked     []*int    `json:"locked"`
}

// Project 为内存项目：原始标定 + 配方 + 目标，版本化保存。
type Project struct {
	Provenance        string       `json:"provenance,omitempty"`
	Bands             []float64    `json:"bands"`
	Observer          Observer     `json:"observer"`
	Illuminants       []Illuminant `json:"illuminants"`
	DisplayMatrix     [][]float64  `json:"displayMatrix"`
	Pigments          []Pigment    `json:"pigments"`
	Recipe            Recipe       `json:"recipe"`
	TargetReflectance []float64    `json:"targetReflectance"`
}

// ---------- API 错误（422 带 path） ----------

type apiError struct {
	Code    string `json:"code"`
	Message string `json:"message"`
	Path    string `json:"path"`
}

func (e *apiError) Error() string {
	return fmt.Sprintf("%s at %s: %s", e.Code, e.Path, e.Message)
}

func invalid(path, msg string) *apiError {
	return &apiError{Code: "INVALID", Message: msg, Path: path}
}

func noRecipe() *apiError {
	return &apiError{Code: "NO_RECIPE", Message: "在固定总和/锁定/上下界/最多非零约束下不存在可行配方", Path: "recipe"}
}

func stale(want, got int) *apiError {
	return &apiError{Code: "STALE", Message: fmt.Sprintf("候选基于版本 %d，当前版本 %d，请重新求解", want, got), Path: "version"}
}

func finite(x float64) bool { return !math.IsNaN(x) && !math.IsInf(x, 0) }

// ---------- 项目校验 ----------

// validateProject 完整校验项目：结构/尺寸/重复 ID 先拒绝，再值域，
// 最后确认标定可反演。失败返回带 path 的 *apiError。
func validateProject(p *Project) *apiError {
	// bands：3..31 个正的严格递增有限数
	if len(p.Bands) < 3 || len(p.Bands) > 31 {
		return invalid("bands", fmt.Sprintf("bands 数量须为 3..31，实际 %d", len(p.Bands)))
	}
	nb := len(p.Bands)
	for j, b := range p.Bands {
		path := fmt.Sprintf("bands[%d]", j)
		if !finite(b) || b <= 0 {
			return invalid(path, "波段必须为正的有限数")
		}
		if j > 0 && b <= p.Bands[j-1] {
			return invalid(path, "bands 必须严格递增")
		}
	}
	// observer：与 bands 等长、非负有限
	for _, f := range []struct {
		name string
		v    []float64
	}{{"x", p.Observer.X}, {"y", p.Observer.Y}, {"z", p.Observer.Z}} {
		path := "observer." + f.name
		if len(f.v) != nb {
			return invalid(path, fmt.Sprintf("长度须等于 bands 数 %d，实际 %d", nb, len(f.v)))
		}
		for j, x := range f.v {
			if !finite(x) || x < 0 {
				return invalid(fmt.Sprintf("observer.%s[%d]", f.name, j), "观察者权重须为非负有限数")
			}
		}
	}
	// illuminants：恰好 2 个、ID 唯一、与 y 内积为正
	if len(p.Illuminants) != 2 {
		return invalid("illuminants", fmt.Sprintf("须恰好 2 个照明，实际 %d", len(p.Illuminants)))
	}
	seen := map[string]bool{}
	for i, il := range p.Illuminants {
		if seen[il.ID] {
			return invalid(fmt.Sprintf("illuminants[%d].id", i), "照明 ID 重复")
		}
		seen[il.ID] = true
		if len(il.Power) != nb {
			return invalid(fmt.Sprintf("illuminants[%d].power", i), fmt.Sprintf("长度须等于 bands 数 %d", nb))
		}
		dot := 0.0
		for j, x := range il.Power {
			if !finite(x) || x < 0 {
				return invalid(fmt.Sprintf("illuminants[%d].power[%d]", i, j), "照明功率须为非负有限数")
			}
			dot += x * p.Observer.Y[j]
		}
		if !(dot > 0) {
			return invalid(fmt.Sprintf("illuminants[%d].power", i), "照明与 observer.y 的内积必须为正")
		}
	}
	// displayMatrix：3x3 有限
	if len(p.DisplayMatrix) != 3 {
		return invalid("displayMatrix", "须为 3x3 矩阵")
	}
	for i := 0; i < 3; i++ {
		if len(p.DisplayMatrix[i]) != 3 {
			return invalid(fmt.Sprintf("displayMatrix[%d]", i), "须为 3x3 矩阵")
		}
		for j := 0; j < 3; j++ {
			if !finite(p.DisplayMatrix[i][j]) {
				return invalid(fmt.Sprintf("displayMatrix[%d][%d]", i, j), "须为有限数")
			}
		}
	}
	// pigments：2..6 个、ID 唯一、成本整数范围、标定值域
	if len(p.Pigments) < 2 || len(p.Pigments) > 6 {
		return invalid("pigments", fmt.Sprintf("颜料数量须为 2..6，实际 %d", len(p.Pigments)))
	}
	seen = map[string]bool{}
	for i, pg := range p.Pigments {
		if seen[pg.ID] {
			return invalid(fmt.Sprintf("pigments[%d].id", i), "颜料 ID 重复")
		}
		seen[pg.ID] = true
		if pg.CostPerUnit < 0 || pg.CostPerUnit > 1000000 {
			return invalid(fmt.Sprintf("pigments[%d].costPerUnit", i), "成本须为 0..1000000 整数")
		}
		c := pg.Calibration
		if !finite(c.Thickness) || c.Thickness < 0.001 || c.Thickness > 10 {
			return invalid(fmt.Sprintf("pigments[%d].calibration.thickness", i), "标定厚度须在 [0.001,10]")
		}
		if len(c.Black) != nb {
			return invalid(fmt.Sprintf("pigments[%d].calibration.black", i), fmt.Sprintf("长度须等于 bands 数 %d", nb))
		}
		if len(c.White) != nb {
			return invalid(fmt.Sprintf("pigments[%d].calibration.white", i), fmt.Sprintf("长度须等于 bands 数 %d", nb))
		}
		for j := 0; j < nb; j++ {
			rb, rw := c.Black[j], c.White[j]
			if !finite(rb) || rb <= 0 || rb >= 1 {
				return invalid(fmt.Sprintf("pigments[%d].calibration.black[%d]", i, j), "黑底反射率须在 (0,1) 开区间")
			}
			if !finite(rw) || rw > 1 || rw <= rb {
				return invalid(fmt.Sprintf("pigments[%d].calibration.white[%d]", i, j), "白底反射率须满足 Rb<Rw<=1")
			}
		}
	}
	// recipe：总和固定、非负整数份数、厚度/底色/目标值域
	r := p.Recipe
	np := len(p.Pigments)
	if r.TotalUnits < 1 || r.TotalUnits > 24 {
		return invalid("recipe.totalUnits", "总份数须为 1..24 整数")
	}
	if len(r.Units) != np {
		return invalid("recipe.units", fmt.Sprintf("份数长度须等于颜料数 %d", np))
	}
	sum := 0
	for i, u := range r.Units {
		if u < 0 {
			return invalid(fmt.Sprintf("recipe.units[%d]", i), "份数须为非负整数")
		}
		sum += u
	}
	if sum != r.TotalUnits {
		return invalid("recipe.units", fmt.Sprintf("份数之和 %d 须等于 totalUnits %d", sum, r.TotalUnits))
	}
	if !finite(r.Thickness) || r.Thickness < 0 || r.Thickness > 10 {
		return invalid("recipe.thickness", "膜厚须在 [0,10]")
	}
	if len(r.Backing) != nb {
		return invalid("recipe.backing", fmt.Sprintf("底色长度须等于 bands 数 %d", nb))
	}
	for j, x := range r.Backing {
		if !finite(x) || x < 0 || x > 1 {
			return invalid(fmt.Sprintf("recipe.backing[%d]", j), "底色反射率须在 [0,1]")
		}
	}
	if len(p.TargetReflectance) != nb {
		return invalid("targetReflectance", fmt.Sprintf("目标长度须等于 bands 数 %d", nb))
	}
	for j, x := range p.TargetReflectance {
		if !finite(x) || x < 0 || x > 1 {
			return invalid(fmt.Sprintf("targetReflectance[%d]", j), "目标反射率须在 [0,1]")
		}
	}
	if r.MaxActive < 1 || r.MaxActive > 3 {
		return invalid("recipe.maxActive", "最多非零颜料数须为 1..3")
	}
	if len(r.Bounds) != np {
		return invalid("recipe.bounds", fmt.Sprintf("上下界长度须等于颜料数 %d", np))
	}
	for i, b := range r.Bounds {
		if len(b) != 2 {
			return invalid(fmt.Sprintf("recipe.bounds[%d]", i), "每种颜料须为 [下界,上界] 两个整数")
		}
		lo, hi := b[0], b[1]
		if lo < 0 || hi > r.TotalUnits || lo > hi {
			return invalid(fmt.Sprintf("recipe.bounds[%d]", i), "上下界须为 [0,totalUnits] 内闭区间")
		}
	}
	if len(r.Locked) != np {
		return invalid("recipe.locked", fmt.Sprintf("锁定长度须等于颜料数 %d", np))
	}
	for i, lk := range r.Locked {
		if lk != nil && (*lk < r.Bounds[i][0] || *lk > r.Bounds[i][1]) {
			return invalid(fmt.Sprintf("recipe.locked[%d]", i), "锁定值须在上下界内")
		}
	}
	// 当前份数须满足固定总和/上下界/锁定；maxActive 只约束求解与确认，
	// 否则空可行集永远无法出现（当前份数本身就构成一个可行解）。
	for i, u := range r.Units {
		if u < r.Bounds[i][0] || u > r.Bounds[i][1] {
			return invalid(fmt.Sprintf("recipe.units[%d]", i), "当前份数超出上下界")
		}
		if lk := r.Locked[i]; lk != nil && u != *lk {
			return invalid(fmt.Sprintf("recipe.units[%d]", i), "当前份数未满足锁定值")
		}
	}
	// 标定必须能反演出物理参数（有限、S>0、K>=0）
	for i, pg := range p.Pigments {
		for j := 0; j < nb; j++ {
			if _, _, ok := invertBand(pg.Calibration.Black[j], pg.Calibration.White[j], pg.Calibration.Thickness); !ok {
				return invalid(fmt.Sprintf("pigments[%d].calibration.black[%d]", i, j), "黑/白底标定无物理解（须有限、S>0、K>=0）")
			}
		}
	}
	return nil
}

// checkUnitsStructural 校验临时份数：长度、非负整数、固定总和（评估用）。
func checkUnitsStructural(p *Project, units []int, path string) *apiError {
	if len(units) != len(p.Pigments) {
		return invalid(path, fmt.Sprintf("份数长度须等于颜料数 %d", len(p.Pigments)))
	}
	sum := 0
	for i, u := range units {
		if u < 0 {
			return invalid(fmt.Sprintf("%s[%d]", path, i), "份数须为非负整数")
		}
		sum += u
	}
	if sum != p.Recipe.TotalUnits {
		return invalid(path, fmt.Sprintf("份数之和 %d 须等于 totalUnits %d", sum, p.Recipe.TotalUnits))
	}
	return nil
}

// checkUnitsFull 校验可应用份数：结构约束 + 上下界 + 锁定 + 最多非零。
func checkUnitsFull(p *Project, units []int, path string) *apiError {
	if aerr := checkUnitsStructural(p, units, path); aerr != nil {
		return aerr
	}
	active := 0
	for i, u := range units {
		if u < p.Recipe.Bounds[i][0] || u > p.Recipe.Bounds[i][1] {
			return invalid(fmt.Sprintf("%s[%d]", path, i), fmt.Sprintf("份数 %d 超出上下界 [%d,%d]", u, p.Recipe.Bounds[i][0], p.Recipe.Bounds[i][1]))
		}
		if lk := p.Recipe.Locked[i]; lk != nil && u != *lk {
			return invalid(fmt.Sprintf("%s[%d]", path, i), fmt.Sprintf("份数 %d 未满足锁定值 %d", u, *lk))
		}
		if u > 0 {
			active++
		}
	}
	if active > p.Recipe.MaxActive {
		return invalid(path, fmt.Sprintf("非零颜料数 %d 超过 maxActive %d", active, p.Recipe.MaxActive))
	}
	return nil
}
