package elevator

import "sort"

// routeItem 是代价模拟中抽象的待服务工作项。
type routeItem struct {
	floor int
	dir   Dir // 厅呼的需求方向；轿内目的层为 ""（按扫描腿方向服务）
	hall  bool
	ref   string
}

// 调度代价以“学生在逐步视图中会看到的逻辑步数”为单位：
//   - 每层移动计 1；
//   - 一个非匹配停站的开门/服务/关门周期计 3；
//   - 候选请求被服务的匹配停站计开门+服务 2；
//   - 每次方向腿切换加 2 的换向代价。
//
// 同向直达（层级 0/1）天然只有移动与匹配停站开销；需要换向/转场的路径会因
// 错误方向停站周期与换向开销而代价更高，从而实现方向亲和分配。
//
// estimateCost 是纯读操作，不修改引擎状态。
func (e *Engine) estimateCost(c *Car, r *HallRequest) int {
	if c.Faulted {
		return 1 << 30
	}

	// 层级 0：候选与轿厢当前方向腿同向且位于前方射线，可直接插入承诺序列。
	if c.Dir != "" && r.Dir == c.Dir && rayContains(c.Dir, c.Floor, r.Floor) {
		score := absInt(r.Floor-c.Floor) + 2 // 移动步数 + 匹配停站开门/服务
		for _, s := range c.Committed {
			if s.Floor != r.Floor && stopBetweenAlong(c.Dir, c.Floor, r.Floor, s.Floor) {
				score += 3 // 候选停站之前的既有承诺停站仍需完整服务周期
			}
		}
		return score
	}

	// 层级 1：轿厢待机，且呼梯方向就是从当前层出发的扫描方向，可直接同向抵达。
	if c.Dir == "" && rayContains(r.Dir, c.Floor, r.Floor) {
		return absInt(r.Floor-c.Floor) + 2
	}

	// 层级 2：需要走完当前腿、换向或转场；先遍历绑定的当前承诺腿。
	score := 0
	p := c.Floor
	legDir := c.Dir
	prefix := append([]Stop(nil), c.Committed...)
	sortStops(prefix, c.Dir)
	for _, s := range prefix {
		score += absInt(s.Floor - p)
		p = s.Floor
		if s.Floor == r.Floor && s.Dir == r.Dir {
			return score + 2
		}
		score += 3 // 非匹配的承诺停站完整作业周期
	}

	// 构造当前腿之后仍未被承诺覆盖的工作项，并把候选 r 注入。
	covered := map[string]bool{}
	for _, s := range c.Committed {
		for _, src := range s.Sources {
			covered[src.Kind+":"+src.Ref] = true
		}
	}
	items := []routeItem{{floor: r.Floor, dir: r.Dir, hall: true, ref: r.ID + "(candidate)"}}
	for _, hr := range e.Requests {
		if hr.OwnerCar == c.ID && hr.Status == ReqWaiting && !covered["hall:"+hr.ID] {
			items = append(items, routeItem{floor: hr.Floor, dir: hr.Dir, hall: true, ref: hr.ID})
		}
	}
	for _, pax := range e.Passengers {
		if pax.CarID == c.ID && pax.Status == PaxOnboard && pax.Destination > 0 && !covered["inside:"+pax.ID] {
			items = append(items, routeItem{floor: pax.Destination, dir: "", hall: false, ref: pax.ID})
		}
	}

	// 交替方向扫描，直到候选 r 获得同方向停站。
	var dir Dir
	if legDir != "" {
		dir = legDir.Opposite()
		score += 2 // 一次换向
	}
	for guard := 0; guard < 10; guard++ {
		if dir == "" {
			dir = chooseScanDir(p, items)
			if dir == "" {
				return score + 5000
			}
		}
		// 本扫描腿包含射线内所有工作楼层（与 startNextLeg 的 sweep-all 一致）。
		floorSet := map[int][]routeItem{}
		for _, it := range items {
			if rayContains(dir, p, it.floor) {
				floorSet[it.floor] = append(floorSet[it.floor], it)
			}
		}
		if len(floorSet) == 0 {
			dir = dir.Opposite()
			score += 2
			continue
		}
		floors := make([]int, 0, len(floorSet))
		for f := range floorSet {
			floors = append(floors, f)
		}
		sort.Ints(floors)
		if dir == Down {
			sort.Sort(sort.Reverse(sort.IntSlice(floors)))
		}
		served := map[string]bool{}
		for _, f := range floors {
			score += absInt(f - p)
			p = f
			matched := false
			for _, it := range floorSet[f] {
				if it.hall && it.ref == r.ID+"(candidate)" && dir == r.Dir {
					matched = true
				}
			}
			if matched {
				return score + 2
			}
			score += 3 // 该停站对候选而言是方向不符/其他工作的完整停站周期
			// 模拟停站服务：同方向厅呼被接走；轿内目的层到达即下客。
			for _, it := range floorSet[f] {
				if it.hall {
					if it.dir == dir {
						served[it.ref] = true
					}
				} else {
					served[it.ref] = true
				}
			}
		}
		// 移除已服务项，保留方向不符的同层厅呼。
		remaining := items[:0]
		for _, it := range items {
			if !served[it.ref] {
				remaining = append(remaining, it)
			}
		}
		items = remaining
		dir = dir.Opposite()
		score += 2
	}
	return score + 10000
}

// stopBetweenAlong 判断 f 是否位于从 p 沿 d 方向到 target 的开区间内。
func stopBetweenAlong(d Dir, p, target, f int) bool {
	if d == Up {
		return p < f && f < target
	}
	return p > f && f > target
}

// chooseScanDir 在无当前腿方向（轿厢待机）时按最近可扫描楼层选择方向，同距离上行优先。
func chooseScanDir(p int, items []routeItem) Dir {
	best := Dir("")
	bestDist := 1 << 30
	for _, d := range []Dir{Up, Down} {
		nearest := 1 << 30
		for _, it := range items {
			if rayContains(d, p, it.floor) {
				if dist := absInt(it.floor - p); dist < nearest {
					nearest = dist
				}
			}
		}
		if nearest < bestDist || (nearest == bestDist && d == Up && best == Down) {
			bestDist = nearest
			best = d
		}
	}
	return best
}
