package app

import (
	"errors"
	"testing"

	"fencing-camp/internal/bracket"
)

func TestPreviewDoesNotMutate(t *testing.T) {
	svc := New()
	if _, err := svc.Create("t", demoPlayers(8)); err != nil {
		t.Fatal(err)
	}
	// 对同一场连续预览两次，结果必须一致，证明试算不落库。
	e := bracket.Entry{Round: 1, Index: 0, ScoreA: 15, ScoreB: 10}
	p1, err := svc.PreviewEntry("t", e)
	if err != nil {
		t.Fatal(err)
	}
	p2, err := svc.PreviewEntry("t", e)
	if err != nil {
		t.Fatal(err)
	}
	if !p1.Allowed || !p2.Allowed {
		t.Fatal("合法录入预览应允许")
	}
	b, _ := svc.Get("t")
	if b.Rounds[0][0].Status != bracket.StatusPending {
		t.Error("预览不得修改真实签表")
	}
}

func TestPreviewBlockedThenRevertFlow(t *testing.T) {
	svc := New()
	if _, err := svc.Create("t", demoPlayers(13)); err != nil {
		t.Fatal(err)
	}
	// 构造一条上半区确认链：r1m1 → r2m0 → r3m0。
	chain := []bracket.Entry{
		{Round: 1, Index: 1, ScoreA: 13, ScoreB: 15}, // 9 号胜
		{Round: 1, Index: 2, ScoreA: 15, ScoreB: 12},
		{Round: 1, Index: 3, ScoreA: 15, ScoreB: 11},
		{Round: 1, Index: 5, ScoreA: 15, ScoreB: 9},
		{Round: 1, Index: 7, ScoreA: 11, ScoreB: 15},
		{Round: 2, Index: 0, ScoreA: 15, ScoreB: 10},
		{Round: 2, Index: 1, ScoreA: 14, ScoreB: 15},
		{Round: 2, Index: 2, ScoreA: 15, ScoreB: 9},
		{Round: 2, Index: 3, ScoreA: 10, ScoreB: 15},
		{Round: 3, Index: 1, ScoreA: 15, ScoreB: 13},
		{Round: 3, Index: 0, ScoreA: 15, ScoreB: 12},
	}
	for _, e := range chain {
		if _, err := svc.SubmitEntry("t", e); err != nil {
			t.Fatalf("链路录入失败 r%dm%d: %v", e.Round, e.Index, err)
		}
	}

	// 改判 r1m1：预览被阻塞，提交也被拒绝。
	correction := bracket.Entry{Round: 1, Index: 1, ScoreA: 15, ScoreB: 13}
	p, err := svc.PreviewEntry("t", correction)
	if err != nil {
		t.Fatal(err)
	}
	if p.Allowed || len(p.Blocked) != 2 {
		t.Fatalf("改判应被 2 场下游阻塞，得到 allowed=%v blocked=%d", p.Allowed, len(p.Blocked))
	}
	if _, err := svc.SubmitEntry("t", correction); !errors.Is(err, bracket.ErrBlocked) {
		t.Fatalf("提交应返回 ErrBlocked，得到 %v", err)
	}

	// 逐场撤销后预览放行，提交成功；下半区半决赛不受影响。
	if _, err := svc.Revert("t", 3, 0); err != nil {
		t.Fatal(err)
	}
	if p, _ := svc.PreviewEntry("t", correction); p.Allowed || len(p.Blocked) != 1 {
		t.Fatalf("撤销一场后应剩 1 场阻塞，得到 %+v", p)
	}
	if _, err := svc.Revert("t", 2, 0); err != nil {
		t.Fatal(err)
	}
	if p, _ := svc.PreviewEntry("t", correction); !p.Allowed {
		t.Fatalf("依赖松开后预览应放行：%s", p.Reason)
	}
	if _, err := svc.SubmitEntry("t", correction); err != nil {
		t.Fatalf("改判提交失败: %v", err)
	}
	b, _ := svc.Get("t")
	if b.Rounds[0][1].Winner != 8 {
		t.Errorf("r1m1 胜者应为 8，得到 %d", b.Rounds[0][1].Winner)
	}
	if b.Rounds[2][1].Winner != 2 || b.Rounds[2][1].Status != bracket.StatusFinished {
		t.Error("另一半签表的确认成绩应保持原样")
	}
}

func TestNotFound(t *testing.T) {
	svc := New()
	if _, err := svc.Get("missing"); !errors.Is(err, ErrNotFound) {
		t.Errorf("应返回 ErrNotFound，得到 %v", err)
	}
}

func demoPlayers(n int) []bracket.Player {
	ps := make([]bracket.Player, n)
	for i := range ps {
		ps[i] = bracket.Player{Seed: i + 1, Name: "选手" + string(rune('A'+i))}
	}
	return ps
}
