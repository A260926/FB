package main

import (
	"fmt"
	"io"
	"log"
	"os"
	"path/filepath"

	"github.com/securego/gosec/v2"
	"github.com/securego/gosec/v2/analyzers"
)

func main() {
	scanner := gosec.NewAnalyzer(gosec.NewConfig(), false, false, false, 1, log.New(io.Discard, "", 0))
	scanner.LoadAnalyzers(analyzers.Generate(false, analyzers.NewAnalyzerFilter(false, "G115", "G123")).AnalyzersInfo())
	if err := scanner.Process(nil, "./task_support/fixture"); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	issues, metrics, scanErrors := scanner.Report()
	if len(issues) != 1 || len(scanErrors) != 0 || metrics.NumFound != 1 || issues[0].RuleID != "G115" ||
		filepath.Base(issues[0].File) != "sample.go" || issues[0].Line != "13" {
		fmt.Fprintf(os.Stderr, "unexpected analyzer output: issues=%v metrics=%+v errors=%v\n", issues, metrics, scanErrors)
		os.Exit(1)
	}
	fmt.Printf("BASELINE_GOSEC_SSA G115=%s:%s G123=0 parse_errors=0\n", filepath.Base(issues[0].File), issues[0].Line)
}
