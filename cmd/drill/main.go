// drill runs the three scripted half-duplex scenarios and reports whether
// button feedback and transmission intervals match the rules.
package main

import (
	"encoding/json"
	"flag"
	"fmt"
	"os"

	"radiodrill/internal/scenario"
)

func main() {
	name := flag.String("script", "all", "all | contention | emergency | disconnect")
	asJSON := flag.Bool("json", false, "以 JSON 输出完整时间线")
	flag.Parse()

	scripts := scenario.All()
	if *name != "all" {
		sc, ok := scenario.ByName(*name)
		if !ok {
			fmt.Fprintf(os.Stderr, "未知脚本 %q（可选 contention/emergency/disconnect）\n", *name)
			os.Exit(2)
		}
		scripts = []scenario.Script{sc}
	}

	failed := false
	reports := make([]scenario.Report, 0, len(scripts))
	for _, sc := range scripts {
		rep := scenario.Run(sc)
		reports = append(reports, rep)
		if !rep.Pass {
			failed = true
		}
		if *asJSON {
			data, _ := json.MarshalIndent(rep, "", "  ")
			fmt.Println(string(data))
		} else {
			fmt.Print(scenario.Print(rep))
			fmt.Println()
		}
	}
	if failed {
		fmt.Fprintln(os.Stderr, "SCENARIO_FAIL")
		os.Exit(1)
	}
	if !*asJSON {
		fmt.Printf("全部 %d 组脚本通过\n", len(scripts))
	}
}
