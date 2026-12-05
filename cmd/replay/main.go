// Command replay 运行全部“可控消息回放”验证脚本，打印每条消息的
// 线性化结果与断言报告；任一断言失败时以非零状态码退出。
//
// 用法：
//
//	go run ./cmd/replay              # 人类可读报告
//	go run ./cmd/replay --json       # 输出 JSON 报告
//	go run ./cmd/replay race         # 只运行 ID 含 race 的主题
package main

import (
	"encoding/json"
	"flag"
	"fmt"
	"os"
	"strings"

	"stagecue/internal/replay"
)

func main() {
	jsonOut := flag.Bool("json", false, "以 JSON 输出完整报告")
	flag.Parse()
	filter := ""
	if args := flag.Args(); len(args) > 0 {
		filter = strings.ToLower(args[0])
	}

	reports := replay.RunAll()
	if filter != "" {
		filtered := reports[:0]
		for _, rp := range reports {
			if strings.Contains(strings.ToLower(rp.ID), filter) || strings.Contains(strings.ToLower(rp.Title), filter) {
				filtered = append(filtered, rp)
			}
		}
		reports = filtered
	}

	if *jsonOut {
		enc := json.NewEncoder(os.Stdout)
		enc.SetIndent("", "  ")
		if err := enc.Encode(reports); err != nil {
			fmt.Fprintln(os.Stderr, "JSON 输出失败:", err)
			os.Exit(2)
		}
	} else {
		printHuman(reports)
	}

	failed := 0
	for _, rp := range reports {
		if !rp.Pass {
			failed++
		}
		for _, sp := range rp.Scripts {
			if !sp.Pass {
				failed++
			}
		}
	}
	if failed > 0 {
		fmt.Printf("\n❌ 回放验证未通过：%d 个主题/脚本存在失败断言\n", failed)
		os.Exit(1)
	}
	if !*jsonOut {
		fmt.Println("\n✅ ALL_REPLAY_CHECKS_PASS：停演/开始同时到达、替换搭档、道具交接三类验证全部通过")
	}
}

func printHuman(reports []*replay.ScenarioReport) {
	for _, rp := range reports {
		fmt.Println("================================================================")
		status := "PASS"
		if !rp.Pass {
			status = "FAIL"
		}
		fmt.Printf("[%s] 主题 %s — %s\n", status, rp.ID, rp.Title)
		fmt.Println(rp.Description)
		for _, sp := range rp.Scripts {
			sStatus := "PASS"
			if !sp.Pass {
				sStatus = "FAIL"
			}
			fmt.Println("----------------------------------------------------------------")
			fmt.Printf("  脚本 [%s] %s（%d 条消息，%d 条断言）\n", sStatus, sp.Title, len(sp.Steps), len(sp.Checks))
			if sp.Description != "" {
				fmt.Printf("  说明：%s\n", sp.Description)
			}
			for _, st := range sp.Steps {
				fmt.Printf("  %2d. t=%-3d %-16s", st.Index+1, st.Msg.At, st.Msg.Type)
				if st.Msg.Batch != "" {
					fmt.Printf(" [%s]", st.Msg.Batch)
				}
				if st.Msg.Card != "" {
					fmt.Printf(" card=%s", st.Msg.Card)
				}
				if st.Msg.Generation != 0 {
					fmt.Printf(" gen=%d", st.Msg.Generation)
				}
				if st.Msg.Slot != "" {
					fmt.Printf(" slot=%s name=%q", st.Msg.Slot, st.Msg.Name)
				}
				if st.Msg.Prop != "" {
					fmt.Printf(" prop=%s %s→%s", st.Msg.Prop, st.Msg.From, st.Msg.To)
				}
				if st.Outcome.Accepted {
					fmt.Printf("  → ✓ 接受")
				} else {
					fmt.Printf("  → ✗ 拒绝(%s)", st.Outcome.Code)
				}
				fmt.Println()
				if !st.Outcome.Accepted && st.Outcome.Reason != "" {
					fmt.Printf("       原因：%s\n", st.Outcome.Reason)
				}
			}
			for _, ck := range sp.Checks {
				mark := "✓"
				if !ck.Pass {
					mark = "✗"
				}
				fmt.Printf("  %s 断言 %s：%s\n", mark, ck.ID, ck.Name)
				if ck.Detail != "" {
					fmt.Printf("      %s\n", ck.Detail)
				}
			}
		}
	}
}
