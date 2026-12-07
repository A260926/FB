// Command optional demonstrates Amber's optional navigation syntax
// (value?.Name, value?[key], value?.Method(args)) rendering the same page
// both with and without a Profile.
//
// Run from the repository root:
//
//	go run -mod=readonly ./examples/optional
package main

import (
	"bytes"
	"fmt"
	"html/template"
	"os"

	"github.com/eknkc/amber"
)

// demoOwner is the nested profile owner.
type demoOwner struct {
	Name string
}

// demoProfile is the page's Profile object; it may be absent entirely.
type demoProfile struct {
	Name  string
	URL   string
	Owner *demoOwner
}

// demoRow is a list entry reached through optional indexing.
type demoRow struct {
	Title string
}

// demoStats counts how many times the navigation helper expressions ran.
// The same value is used as the index Counter and the method Presenter so
// the output shows evaluation order and skipped calls.
type demoStats struct {
	NextCalls  int
	ArgCalls   int
	LabelCalls int
}

// Next is used as the index expression rows?[Counter.Next()]. It returns the
// first row for the demonstration.
func (s *demoStats) Next() int {
	s.NextCalls++
	return 0
}

// Arg supplies the method argument.
func (s *demoStats) Arg() int {
	s.ArgCalls++
	return 7
}

// Label is the optional receiver method Presenter?.Label(Counter.Arg()).
func (s *demoStats) Label(v int) (string, error) {
	s.LabelCalls++
	return fmt.Sprintf("Presenter label=%d", v), nil
}

// pageTemplate is the single page rendered for both data sets. All navigation
// sites use the new optional syntax; ordinary text/attribute/URL escaping is
// still performed by html/template.
const pageTemplate = `mixin badge($text)
    span.badge #{$text}

!!! 5
html
    head
        title Optional Navigation Demo
    body
        h1 Profile: #{Profile?.Name}
        h2 Owner: #{Profile?.Owner?.Name}
        a[href=Profile?.URL] Profile link
        ul
            each $row in Rows
                li[title=$row.Title] #{$row.Title}
        p Lazy index title: #{Rows?[Counter.Next()].Title}
        p Method label: #{Presenter?.Label(Counter.Arg())}
        +badge(Profile?.Owner?.Name)
        p Literal punctuation stays text: #{"?. and ?[ and comma, and ]"}
`

func executePage(tpl *template.Template, data map[string]any) string {
	var buf bytes.Buffer
	if err := tpl.Execute(&buf, data); err != nil {
		fmt.Fprintf(os.Stderr, "execute: %v\n", err)
		os.Exit(1)
	}
	return buf.String()
}

func printReport(label, out string, stats *demoStats) {
	fmt.Printf("================ %s ================\n", label)
	fmt.Println(out)
	if stats != nil {
		fmt.Printf("call counts: Counter.Next=%d  Counter.Arg=%d  Presenter.Label=%d\n",
			stats.NextCalls, stats.ArgCalls, stats.LabelCalls)
	} else {
		fmt.Println("call counts: no counter wired")
	}
	fmt.Println()
}

func main() {
	// Compile the page once; the same html/template is executed repeatedly
	// with different data sets.
	tpl, err := amber.Compile(pageTemplate, amber.Options{PrettyPrint: false})
	if err != nil {
		fmt.Fprintf(os.Stderr, "compile: %v\n", err)
		os.Exit(1)
	}

	// 1) Page with a complete Profile and a non-empty rows slice.
	withStats := &demoStats{}
	withData := map[string]any{
		"Profile":   &demoProfile{Name: "Ada Lovelace", URL: "https://example.com/ada", Owner: &demoOwner{Name: "Alan Turing"}},
		"Rows":      []demoRow{{Title: "First row"}, {Title: "Second row"}},
		"Counter":   withStats,
		"Presenter": withStats,
	}
	printReport("WITH PROFILE", executePage(tpl, withData), withStats)

	// 2) The same page with no Profile, nil rows and a nil Presenter.
	//    Every optional step skips; index/argument expressions behind a
	//    skipped receiver are never evaluated.
	withoutStats := &demoStats{}
	withoutData := map[string]any{
		"Profile":   nil,
		"Rows":      nil,
		"Counter":   withoutStats,
		"Presenter": nil,
	}
	printReport("WITHOUT PROFILE", executePage(tpl, withoutData), withoutStats)
}
