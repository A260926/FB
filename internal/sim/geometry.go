package sim

import "math"

// eps 是浮点比较容差（虚拟米）。
const eps = 1e-9

// segmentRectEntry 返回线段 P→Q 与矩形 R 的相交参数。
// tEnter/tExit 是线段参数 [0,1] 上进入/离开矩形的位置；
// ok 表示线段（含端点）与矩形闭区域有交集。
// 采用标准 Liang–Barsky 裁剪（每条边界写成 p*t <= q），确定性且无随机因素。
func segmentRectEntry(p, q Point2, r Fence) (tEnter, tExit float64, ok bool) {
	dx := q.X - p.X
	dy := q.Y - p.Y
	t0, t1 := 0.0, 1.0

	// 四个半平面约束：
	//   x >= r.X0 : -dx*t <= p.X-r.X0
	//   x <= r.X1 :  dx*t <= r.X1-p.X
	//   y >= r.Y0 : -dy*t <= p.Y-r.Y0
	//   y <= r.Y1 :  dy*t <= r.Y1-p.Y
	clips := [4][2]float64{
		{-dx, p.X - r.X0},
		{dx, r.X1 - p.X},
		{-dy, p.Y - r.Y0},
		{dy, r.Y1 - p.Y},
	}
	for _, c := range clips {
		pk, qk := c[0], c[1]
		if math.Abs(pk) < eps {
			if qk < -eps { // 线段平行于该边界且落在外侧
				return 0, 0, false
			}
			continue
		}
		rt := qk / pk
		if pk < 0 {
			if rt > t0 {
				t0 = rt // 进入侧约束
			}
		} else {
			if rt < t1 {
				t1 = rt // 离开侧约束
			}
		}
		if t0 > t1+eps {
			return 0, 0, false
		}
	}
	if t1 < -eps || t0 > 1+eps {
		return 0, 0, false
	}
	return clamp(t0, 0, 1), clamp(t1, 0, 1), true
}

// pathHitsFenceBelow 判定从 P 到目标 target 的水平航线是否穿过围栏投影，
// 且当前高度低于围栏顶部（即存在高度冲突，不能直接穿越）。
// 返回进入点参数 tEnter 与入口距离。
func pathBlockedByFence(p Pose, target Point2, f Fence) (entryT, entryDist float64, blocked bool) {
	if p.Alt >= f.Top-eps {
		return 0, 0, false // 高度已达到/超过围栏顶部，可从上方通过
	}
	te, _, ok := segmentRectEntry(Point2{X: p.X, Y: p.Y}, target, f)
	if !ok {
		return 0, 0, false
	}
	dist := math.Hypot(target.X-p.X, target.Y-p.Y)
	return te, te * dist, true
}

// approach 以最大步长 step 把 cur 向 target 逼近，不会越过 target。
func approach(cur, target, step float64) float64 {
	if step <= 0 {
		return cur
	}
	d := target - cur
	if math.Abs(d) <= step {
		return target
	}
	return cur + math.Copysign(step, d)
}

// clamp 把 v 限制在 [lo,hi]。
func clamp(v, lo, hi float64) float64 {
	if v < lo {
		return lo
	}
	if v > hi {
		return hi
	}
	return v
}
